"""Open-XY native / jobs."""
import concurrent.futures
import os
import pickle
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from ..formats import require
from ..pipeline import NO_WINDOW, ROOT


def build_jobs():
    """How many compiler jobs run side by side: OPXY_BUILD_JOBS, else the processor count (at most 8)."""
    value = os.environ.get('OPXY_BUILD_JOBS')
    if value is not None:
        require(value.isdigit() and int(value) >= 1, 'OPXY_BUILD_JOBS is a whole number of jobs, 1 or more')
        return int(value)
    return max(1, min(8, os.cpu_count() or 1))


def link_jobs():
    """How many module links with their on-chip loader analysis run side by side (OPXY_LINK_JOBS, else at most 4 of
    build_jobs): each holds a whole module's disassembly and plan, far more memory than a compile."""
    value = os.environ.get('OPXY_LINK_JOBS')
    if value is not None:
        require(value.isascii() and value.isdigit() and 1 <= int(value) <= 16,
                'OPXY_LINK_JOBS is a whole number of jobs, 1 to 16')
        return int(value)
    return min(4, build_jobs())


# The events a job process reports to its parent's kit trace (kit_reuse.Trace), which replays them as its own.
def job_events():
    from ..check_cache import SPAWNING
    return frozenset(SPAWNING) | {'open', 'os.listdir', 'os.scandir', 'shutil.copyfile', 'os.rename', 'os.replace',
                                  'os.link', 'os.symlink', 'os.remove', 'os.truncate', 'socket.getaddrinfo',
                                  'socket.gethostbyname', 'socket.gethostbyname_ex', 'socket.connect', 'socket.sendto',
                                  'urllib.Request'}


def _job_value(value):
    if isinstance(value, (str, int, float, bool, type(None))):
        return value
    if isinstance(value, (bytes, os.PathLike)):
        return os.fsdecode(value)
    if isinstance(value, (list, tuple)):
        return type(value)(_job_value(v) for v in value)
    if isinstance(value, dict):
        return {str(k): _job_value(v) for k, v in value.items()}
    return str(value)


def _folder_job(directory, worker, jobs, items, work, traced, stop=None):
    """One in_folders job, in its own process: its items in order in its own copy of `directory`, up to its first
    failure. Returns ({index: result or exception}, the traced events it saw, when `traced`)."""
    events, forwarded = [], job_events()
    if traced:
        def hook(event, args):
            if event in forwarded or event.startswith(('os.exec', 'os.spawn')):
                args = list(args)
                if event == 'subprocess.Popen' and len(args) > 3 and isinstance(args[3], dict):
                    args[3] = {k: v for k, v in args[3].items() if k.upper() == 'PATH'}  # all a spawn reads of it
                events.append((event, _job_value(args)))
        sys.addaudithook(hook)
    results = {}
    folder = Path(directory).parent / f'{Path(directory).name}-job{worker}'
    try:
        shutil.rmtree(folder, ignore_errors=True)
        shutil.copytree(directory, folder)
        for index in range(worker, len(items), jobs):
            if stop is not None and any(int(f.name) < index for f in stop.iterdir()):
                break  # an earlier item failed in another job: it is the one raised, so this one need not run
            try:
                results[index] = work(folder, index, items[index])
            except Exception as error:
                results[index] = error
                if stop is not None:
                    (stop / str(index)).touch()
                break
    except Exception as error:  # the copy failed (a full disk): the failure of this job's first item
        results.setdefault(worker, error)
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    return results, events


def stop_tree(process):
    """Stops `process` and every process it started."""
    if os.name == 'nt':
        try:
            subprocess.run(['taskkill', '/T', '/F', '/PID', str(process.pid)], capture_output=True, timeout=60,
                           creationflags=NO_WINDOW)
        except (OSError, subprocess.TimeoutExpired):
            pass
    process.kill()
    try:
        process.wait(timeout=60)
    except subprocess.TimeoutExpired:
        pass


def in_folders(directory, items, work, jobs=None):
    """work(folder, index, item) for each item, side by side in up to `jobs` (link_jobs) processes, each in its own
    copy of `directory` taking every jobs-th item in order, so links that write the same file names (records,
    scripts) never meet, and the loader's analysis, which is Python, runs on as many cores. `work` and the items are
    pickled (a module-level function, or a functools.partial of one). Returns the results in item order; the first
    failure in item order is raised once all have run, so a kit's contents and messages are the same at any job
    count. A kit export's trace (kit_reuse) sees what each job read and ran as its own. Each job is a Python process
    with its own memory; a test's mocks do not reach it."""
    items = list(items)
    jobs = max(1, min(link_jobs() if jobs is None else jobs, len(items)))
    if jobs == 1:
        return [work(Path(directory), index, item) for index, item in enumerate(items)]
    from .. import kit_reuse
    traced = kit_reuse.tracing()
    shared = Path(tempfile.mkdtemp(prefix='opxy-link-jobs-'))
    stop = shared / 'failed'  # a file per failed item, named by its index
    stop.mkdir()
    cancel, running = threading.Event(), []

    def run(worker):
        try:
            return job(worker)
        except Exception as error:  # its task unwritable (a full disk): this job's failure, in item order
            return {worker: error}, []

    def job(worker):
        # A Python of its own (python -m tooling.link_job), not multiprocessing: that would import the caller's main
        # script again in each job. Not traced (each thread's own): what it read and ran comes back as events.
        task, answer, log = (shared / f'{worker}.{name}' for name in ('task', 'answer', 'log'))
        with open(task, 'wb') as f:
            pickle.dump(list(sys.path), f)
            pickle.dump((Path(directory), worker, jobs, items, work, traced, stop), f)
        with kit_reuse.untraced(), open(log, 'wb') as output:
            if cancel.is_set():
                return {worker: RuntimeError('link jobs cancelled')}, []
            process = subprocess.Popen([sys.executable, '-m', 'tooling.link_job', str(task), str(answer)], cwd=ROOT,
                                       stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
                                       creationflags=NO_WINDOW)
            running.append(process)
            started = time.monotonic()
            while process.poll() is None:  # in short waits, so the caller's interruption is heard
                if cancel.is_set() or time.monotonic() - started > 4 * 3600:
                    stop_tree(process)
                    return {worker: RuntimeError(f'link job {worker} cancelled or out of time')}, []
                try:
                    process.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    pass
        try:
            if process.returncode != 0 or not answer.is_file():
                text = log.read_text(encoding='utf-8', errors='replace')
                return {worker: RuntimeError(f'link job {worker} failed:\n{text[-4000:]}')}, []
            with open(answer, 'rb') as f:
                return pickle.load(f)
        except Exception as error:  # its answer unreadable: this job's failure, in item order like any other
            return {worker: error}, []

    pool = ThreadPoolExecutor(max_workers=jobs)
    try:
        futures = [pool.submit(run, worker) for worker in range(jobs)]
        while not all(f.done() for f in futures):
            concurrent.futures.wait(futures, timeout=1)  # in short waits, so an interruption is heard
        done = [future.result() for future in futures]
    except BaseException:  # interrupted (only this thread hears it): every job and its programs go too
        cancel.set()
        for process in list(running):
            stop_tree(process)
        raise
    finally:
        pool.shutdown(wait=True)
        shutil.rmtree(shared, ignore_errors=True)
    results = {}
    for found, events in done:
        results.update(found)
        kit_reuse.replay(events)
    failed = sorted(i for i, r in results.items() if isinstance(r, Exception))
    if failed:
        raise results[failed[0]]
    require(len(results) == len(items), 'A link job ended without all of its items')
    return [results[index] for index in range(len(items))]


def in_parallel(groups, work, jobs=None):
    """Run `work` on each item of each group: a group's items in order, the groups side by side (build_jobs). Every
    group runs to its end or its first failure; then the first failure in group order is raised, so a build fails
    with the same message whatever the timing."""
    groups = [g for g in groups if g]
    jobs = build_jobs() if jobs is None else jobs

    def run(group):
        for item in group:
            work(item)

    if jobs == 1 or len(groups) < 2:
        for group in groups:
            run(group)
        return
    from contextvars import copy_context
    with ThreadPoolExecutor(max_workers=min(jobs, len(groups))) as pool:
        futures = [pool.submit(copy_context().run, run, group) for group in groups]
    for future in futures:
        future.result()
