"""Module reuse (tooling/check_cache.py): a module that passed is skipped only while every input it was seen to use is
unchanged; a failure, a module reaching the network and the package tests are never recorded."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

from tooling import check_cache, checks
from tooling.checks import PACKAGE_TESTS, parallel_suite

ROOT = Path(__file__).resolve().parents[1]

READS = ('import unittest\nfrom pathlib import Path\n'
         'class T(unittest.TestCase):\n'
         '    def test_a(self): self.assertTrue((Path(__file__).parent / "data/input.txt").read_text())\n')
STARTS = ('import subprocess, sys, unittest\n'
          'class T(unittest.TestCase):\n'
          '    def test_a(self): subprocess.run([sys.executable, "-c", "pass"], check=True)\n')
LISTS = ('import os, unittest\nfrom pathlib import Path\n'
         'class T(unittest.TestCase):\n'
         '    def test_a(self): self.assertTrue(os.listdir(Path(__file__).parent / "data"))\n')
FAILS = 'import unittest\nclass T(unittest.TestCase):\n    def test_a(self): self.fail("the failing check")\n'
NETWORK = ('import socket, unittest\n'
           'class T(unittest.TestCase):\n'
           '    def test_a(self):\n'
           '        try: socket.getaddrinfo("example.invalid", 80)\n'
           '        except OSError: pass\n')
# Changes a file of the checkout while the suite runs, as an edit in an editor would.
EDITS = ('import time, unittest\nfrom pathlib import Path\n'
         'class T(unittest.TestCase):\n'
         '    def test_a(self): (Path(__file__).parent / "data/other.txt").write_text(str(time.time_ns()))\n')

# Adds a setting to the git configuration every test's git reads, as another worktree of the repository making a
# branch does (SETTING names it).
SETS = ('import os, unittest\n'
        'class T(unittest.TestCase):\n'
        '    def test_a(self):\n'
        '        with open(os.environ["GIT_CONFIG_GLOBAL"], "a", encoding="utf-8") as config:\n'
        '            config.write(os.environ["SETTING"])\n')


class ReuseTests(unittest.TestCase):
    """Each test's folder stands for a checkout (outside the temporary folder, which a trace leaves out) and holds
    the test modules, so the context, the paths and the contents are its own."""

    def setUp(self):
        (ROOT / 'local').mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=ROOT / 'local', prefix='check-cache-test-')
        self.root = Path(self.temp.name)
        self.records = tempfile.TemporaryDirectory()
        (self.root / 'data').mkdir()
        (self.root / 'data/input.txt').write_text('first', encoding='utf-8')
        (self.root / 'data/other.txt').write_text('other', encoding='utf-8')
        (self.root / 'docs').mkdir()
        (self.root / 'docs/guide.md').write_text('a guide', encoding='utf-8')

    def tearDown(self):
        self.temp.cleanup()
        self.records.cleanup()

    def write(self, **modules):
        for name, text in modules.items():
            (self.root / f'{name}.py').write_text(text, encoding='utf-8')

    def suite(self, report=None, path=None):
        """Runs the folder's modules with reuse; returns (ok, the modules that ran, the modules reused)."""
        with patch.object(check_cache, 'CCES', str(self.root / 'no-simulator')):
            cache = check_cache.Cache('public', self.root, {'PATH': path or os.environ.get('PATH', '')},
                                      folder=self.records.name, root=self.root)
        report = report or Path(self.records.name) / 'report.json'
        with patch('builtins.print'):
            ok, _run, _skipped = parallel_suite(self.root, 2, cache=cache, report=report)
        data = json.loads(report.read_text(encoding='utf-8'))
        return ok, sorted(data['ran']), sorted(data['reused'])

    def test_an_unchanged_module_is_reused_and_a_changed_input_reruns_it(self):
        self.write(test_reads=READS)
        self.assertEqual(self.suite(), (True, ['test_reads.py'], []))
        self.assertEqual(self.suite(), (True, [], ['test_reads.py']))
        (self.root / 'data/other.txt').write_text('changed', encoding='utf-8')  # not read: still reused
        self.assertEqual(self.suite(), (True, [], ['test_reads.py']))
        (self.root / 'data/input.txt').write_text('second', encoding='utf-8')
        self.assertEqual(self.suite(), (True, ['test_reads.py'], []))

    def test_a_changed_test_folder_reruns_every_module(self):
        # Each module's process imports every test module first: their sources are every module's input.
        self.write(test_reads=READS, test_lists=LISTS)
        self.suite()
        self.write(test_other='import unittest\n')
        self.assertEqual(self.suite(), (True, ['test_lists.py', 'test_other.py', 'test_reads.py'], []))

    def test_a_new_or_removed_file_anywhere_reruns_it(self):
        # A test may only ask whether a file exists, which no trace sees.
        self.write(test_reads=READS)
        self.suite()
        (self.root / 'data/new.txt').write_text('', encoding='utf-8')
        self.assertEqual(self.suite()[1], ['test_reads.py'])

    def test_a_listed_folder_is_an_input(self):
        self.write(test_lists=LISTS)
        self.suite()
        self.assertEqual(self.suite()[2], ['test_lists.py'])
        (self.root / 'data/other.txt').write_text('changed', encoding='utf-8')
        self.assertEqual(self.suite()[2], ['test_lists.py'])  # only the names were listed

    def test_a_module_starting_a_program_depends_on_every_file_but_the_docs_text(self):
        self.write(test_starts=STARTS, test_reads=READS)
        self.suite()
        (self.root / 'data/other.txt').write_text('changed', encoding='utf-8')
        self.assertEqual(self.suite(), (True, ['test_starts.py'], ['test_reads.py']))
        (self.root / 'docs/guide.md').write_text('a changed guide', encoding='utf-8')
        self.assertEqual(self.suite(), (True, [], ['test_reads.py', 'test_starts.py']))
        (self.root / 'docs/guide.md').rename(self.root / 'docs/renamed.md')  # its name still counts
        self.assertEqual(self.suite()[1], ['test_reads.py', 'test_starts.py'])

    def test_a_docs_file_python_reads_is_an_input(self):
        self.write(test_docs='import unittest\nfrom pathlib import Path\nclass T(unittest.TestCase):\n'
                             '    def test_a(self): (Path(__file__).parent / "docs/guide.md").read_text()\n')
        self.suite()
        (self.root / 'docs/guide.md').write_text('a changed guide', encoding='utf-8')
        self.assertEqual(self.suite()[1], ['test_docs.py'])

    def test_an_edit_during_the_run_records_nothing(self):
        # Every pass is checked against the state the suite began in, which an edit after it began no longer is.
        self.write(test_reads=READS, test_starts=STARTS, test_edits=EDITS)
        report = Path(self.records.name) / 'report.json'
        self.assertEqual(self.suite(report), (True, ['test_edits.py', 'test_reads.py', 'test_starts.py'], []))
        why = json.loads(report.read_text(encoding='utf-8'))['not_recorded']
        self.assertEqual(sorted(why), ['test_edits.py', 'test_reads.py', 'test_starts.py'])
        self.assertTrue(all('changed during the run' in reason for reason in why.values()), why)
        self.assertEqual(list(Path(self.records.name).rglob('*.json')), [report])
        self.assertEqual(self.suite()[2], [])
        (self.root / 'test_edits.py').unlink()  # without the edit, the same passes are recorded
        self.suite()
        self.assertEqual(self.suite()[2], ['test_reads.py', 'test_starts.py'])

    def test_a_tool_changed_during_the_run_records_nothing(self):
        # The end of the run asks every compiler driver again: an assembler updated meanwhile is seen.
        with tempfile.TemporaryDirectory() as folder:
            tools = fake_driver(Path(folder))
            self.write(test_reads=READS, test_tool='import unittest\nfrom pathlib import Path\n'
                       'class T(unittest.TestCase):\n'
                       f'    def test_a(self): Path({str(tools / "as.exe")!r}).write_bytes(b"updated")\n')
            report = Path(self.records.name) / 'report.json'
            with patch.object(check_cache, 'query', fake_query(tools)):
                self.assertEqual(self.suite(report, path=folder), (True, ['test_reads.py', 'test_tool.py'], []))
                why = json.loads(report.read_text(encoding='utf-8'))['not_recorded']
                self.assertEqual(sorted(why), ['test_reads.py', 'test_tool.py'])
                self.assertTrue(all('changed during the run' in reason for reason in why.values()), why)
                (self.root / 'test_tool.py').unlink()  # the same tools, unchanged during the run: recorded
                self.suite(path=folder)
                self.assertEqual(self.suite(path=folder)[2], ['test_reads.py'])

    def test_a_branch_made_during_the_run_records_all_the_same(self):
        # Every worktree shares branch.<name>.* settings: another one making a branch says nothing of this checkout.
        # Any other setting changed during the run records nothing.
        with tempfile.TemporaryDirectory() as folder:
            config = Path(folder) / 'gitconfig'
            config.write_text('', encoding='utf-8')
            self.write(test_reads=READS, test_sets=SETS)
            report = Path(self.records.name) / 'report.json'
            for setting, recorded in (('[branch "made-meanwhile"]\n\tremote = origin\n', True),
                                      ('[core]\n\tautocrlf = input\n', False)):
                with self.subTest(setting=setting), \
                        patch.dict(os.environ, GIT_CONFIG_GLOBAL=str(config), SETTING=setting):
                    for records in Path(self.records.name).iterdir():  # each setting starts with no records
                        if records.is_dir():
                            shutil.rmtree(records)
                    self.assertEqual(self.suite(report), (True, ['test_reads.py', 'test_sets.py'], []))
                    why = json.loads(report.read_text(encoding='utf-8'))['not_recorded']
                    changed = 'the checkout, environment or tools changed during the run'
                    self.assertEqual(why, {} if recorded else {'test_reads.py': changed, 'test_sets.py': changed})

    def test_settings_of_other_branches_are_left_out(self):
        listed = '\0'.join(['core.autocrlf\ntrue', 'branch.autosetupmerge\nalways', 'branch.fix/a.b.remote\norigin',
                            'branch.Other.remote\norigin', 'branch.fix/a.b.merge\nrefs/heads/staging',
                            'branch.fix/a.remote\norigin', 'user.name\nx'])
        self.assertEqual(check_cache.checkout_settings(listed, 'refs/heads/fix/a.b').split('\0'),
                         ['core.autocrlf\ntrue', 'branch.autosetupmerge\nalways', 'branch.fix/a.b.remote\norigin',
                          'branch.fix/a.b.merge\nrefs/heads/staging', 'user.name\nx'])
        self.assertEqual(check_cache.checkout_settings(listed, '').split('\0'),  # a detached HEAD
                         ['core.autocrlf\ntrue', 'branch.autosetupmerge\nalways', 'user.name\nx'])

    def test_a_failure_is_never_recorded(self):
        self.write(test_fails=FAILS, test_reads=READS)
        report = Path(self.records.name) / 'report.json'
        self.assertEqual(self.suite(report), (False, ['test_fails.py', 'test_reads.py'], []))
        why = json.loads(report.read_text(encoding='utf-8'))['not_recorded']  # why a pass ran again, if it does
        self.assertEqual(self.suite(), (False, ['test_fails.py'], ['test_reads.py']), f'not recorded: {why}')

    def test_a_module_reaching_the_network_is_never_recorded(self):
        self.write(test_network=NETWORK)
        self.suite()
        self.assertEqual(self.suite()[1], ['test_network.py'])

    def test_the_package_tests_always_run(self):
        self.write(**{PACKAGE_TESTS[:-3]: READS})
        self.suite()
        self.assertEqual(self.suite()[1], [PACKAGE_TESTS])

    def test_another_environment_or_kind_of_run_reuses_nothing(self):
        self.write(test_reads=READS)
        self.suite()
        with patch.object(check_cache, 'CCES', str(self.root / 'no-simulator')):
            for kind, env in (('native', {'PATH': os.environ.get('PATH', '')}),
                              ('public', {'PATH': os.environ.get('PATH', ''), 'OPXY_TEST_HOST_CXX': 'other'})):
                with self.subTest(kind=kind, env=env):
                    cache = check_cache.Cache(kind, self.root, env, folder=self.records.name, root=self.root)
                    self.assertIsNone(cache.lookup('test_reads.py'))

    def test_a_fixture_counts_by_its_contents_not_its_path(self):
        first, second = self.root / 'data/input.txt', self.root / 'data/copy.txt'
        second.write_text(first.read_text(encoding='utf-8'), encoding='utf-8')
        facts = [check_cache.environment_facts({'OPXY_TEST_STOCK_OS': str(path)}) for path in (first, second)]
        self.assertEqual(facts[0], facts[1])
        second.write_text('other', encoding='utf-8')
        self.assertNotEqual(facts[0], check_cache.environment_facts({'OPXY_TEST_STOCK_OS': str(second)}))


def fake_driver(folder):
    """A g++ with an assembler, linker and runtime library beside it (fake_query answers for it)."""
    for name in ('g++', 'node'):
        program = folder / (name + '.exe' if os.name == 'nt' else name)
        program.write_bytes(name.encode())
        program.chmod(0o755)
    for name in ('as.exe', 'ld.exe', 'libgcc.a'):
        (folder / name).write_bytes(b'first')
        (folder / name).chmod(0o755)  # a bare tool name is found as PATH finds a program: an executable
    return folder


def fake_query(folder, version='gcc version 15.2.0', calls=None, answers=None):
    """check_cache.query for fake_driver: the driver's report, or answers[argument] = [code, output]."""
    def query(driver, arguments, path):
        if calls is not None:
            calls.append(driver)
        printed = {'-v': version, '-print-prog-name=as': str(folder / 'as.exe'),
                   '-print-prog-name=ld': 'ld.exe', '-print-libgcc-file-name': str(folder / 'libgcc.a')}
        return [(answers or {}).get(extra[-1]) or [0, printed[extra[-1]] + '\n'] for extra in arguments]
    return query


class DriverTests(unittest.TestCase):
    """A compiler driver is keyed by what it reports and resolves, not only by its own binary."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = fake_driver(Path(self.temp.name))
        self.answers = {}
        self.version = 'gcc version 15.2.0'
        self.calls = []
        check_cache.IDENTITIES.clear()

    def tearDown(self):
        check_cache.IDENTITIES.clear()
        self.temp.cleanup()

    def query(self, driver, arguments, path):
        return fake_query(self.folder, self.version, self.calls, self.answers)(driver, arguments, path)

    def facts(self, name='g++'):
        with patch.object(check_cache, 'query', self.query):
            return check_cache.program(name, str(self.folder))

    def test_the_tools_and_runtime_behind_a_driver_count(self):
        first = self.facts()
        self.assertEqual(os.path.normcase(first[2]['linker'][0]),  # a bare name, found as the driver would
                         os.path.normcase(str(self.folder / 'ld.exe')))
        self.assertEqual(self.facts(), first)
        self.assertEqual(len(self.calls), 1, 'a driver is asked once per run')
        for change in ('as.exe', 'ld.exe', 'libgcc.a', 'version'):
            with self.subTest(change=change):
                check_cache.IDENTITIES.clear()  # the next run
                if change == 'version':
                    self.version = 'gcc version 15.2.1'
                else:
                    (self.folder / change).write_bytes(b'updated')
                self.assertNotEqual(self.facts(), first)
                first = self.facts()

    def test_each_run_asks_again_and_other_programs_are_not_asked(self):
        self.facts()
        with patch.object(check_cache, 'checkout_facts', return_value=('p', 'c')), \
                patch.object(check_cache, 'git_facts', return_value={}), \
                patch.object(check_cache, 'context_facts', return_value={}):
            check_cache.Cache('public', self.folder, {}, folder=self.folder / 'records', root=self.folder)
        self.assertEqual(check_cache.IDENTITIES, {})
        self.assertEqual(len(self.facts('node')), 2)
        self.assertEqual(len(self.calls), 1)

    def test_an_unreadable_report_is_asked_once_per_run(self):
        # A kit export's trace asks of every compile it sees: a driver that cannot report is not asked again each time.
        self.answers = {'-print-prog-name=as': [0, 'no-such-assembler\n']}
        for _ in range(3):
            with self.assertRaises(check_cache.DriverUnreadable):
                self.facts()
        self.assertEqual(len(self.calls), 1)

    def test_a_report_that_cannot_be_read_in_full_records_nothing(self):
        # A constant stand-in (an error text, a missing tool) would hide a change to the tool: nothing is recorded.
        for argument, answer in (('-v', [None, 'timed out']), ('-print-prog-name=as', [1, 'error']),
                                 ('-print-prog-name=ld', [0, 'no-such-linker\n']),
                                 ('-print-libgcc-file-name', [0, 'missing-libgcc.a\n'])):
            with self.subTest(argument=argument):
                check_cache.IDENTITIES.clear()
                self.answers = {argument: answer}
                with self.assertRaises(check_cache.DriverUnreadable):
                    self.facts()
        error = check_cache.DriverUnreadable('g++ could not report its version')
        environment = {k: v for k, v in os.environ.items() if k != 'CI'}
        with patch.dict(os.environ, environment, clear=True), patch('tooling.check_cache.Cache', side_effect=error), \
                patch('builtins.print') as printed:
            self.assertIsNone(checks.suite_cache('public', True, 4))  # no reuse and no records this run
        self.assertIn('could not report its version', str(printed.call_args))

    def test_clang_builds_in_its_assembler_and_may_use_compiler_rt(self):
        runtime = self.folder / 'clang_rt.builtins.lib'
        runtime.write_bytes(b'first')
        self.version = 'clang version 22.1.4'
        self.answers = {'-print-prog-name=as': [0, 'no-such-as\n'],
                        '-print-libgcc-file-name': [0, 'missing-libgcc.a\n']}
        rt = [0, f'{runtime}\n']
        with patch.object(check_cache, 'query', lambda d, arguments, p: [rt] if arguments == (
                check_cache.COMPILER_RT_QUERY,) else self.query(d, arguments, p)):
            identity = check_cache.program('g++', str(self.folder))[2]
        self.assertEqual(identity['assembler'], 'built in')
        self.assertEqual(identity['runtime'], [str(runtime), check_cache.file_state(runtime)])

    @unittest.skipUnless(shutil.which('g++') or shutil.which('clang++'), 'no host compiler on PATH')
    def test_a_real_driver_reports_its_tools(self):
        name = 'g++' if shutil.which('g++') else 'clang++'
        identity = check_cache.program(name, os.environ.get('PATH'))[2]
        self.assertIn('version', identity['version'])
        for tool in ('assembler', 'linker', 'runtime'):
            self.assertIsInstance(identity[tool], list, identity)


class TraceTests(unittest.TestCase):
    def test_a_trace_names_reads_writes_and_programs(self):
        trace = check_cache.Trace()
        trace.hook('open', (str(ROOT / 'VERSION'), 'r', 0))
        trace.hook('open', (str(ROOT / 'local/written.txt'), 'w', 0))
        trace.hook('open', (str(ROOT / 'local/written.txt'), 'r', 0))  # an output it read back
        trace.hook('open', (os.path.join(tempfile.gettempdir(), 'x'), 'r', 0))
        trace.hook('subprocess.Popen', ('g++', ['g++'], None, None))
        trace.hook('socket.connect', (None, ('127.0.0.1', 80)))
        report = trace.report()
        self.assertIn(trace.place(ROOT / 'VERSION'), report['files'])
        self.assertNotIn(trace.place(ROOT / 'local/written.txt'), report['files'])
        self.assertIsNone(trace.place(os.path.join(tempfile.gettempdir(), 'x')))
        self.assertEqual(report['spawns'], ['subprocess.Popen'])
        self.assertEqual(report['refusals'], [])
        trace = check_cache.Trace()  # a report ends a trace
        trace.hook('socket.connect', (None, ('203.0.113.1', 80)))
        self.assertTrue(trace.report()['refusals'])

    def test_compiled_python_counts_as_its_source(self):
        trace = check_cache.Trace()
        compiled = ROOT / 'tooling/__pycache__/formats.cpython-314.pyc'
        self.assertEqual(trace.place(compiled), trace.place(ROOT / 'tooling/formats.py'))


class PruneTests(unittest.TestCase):
    def test_old_and_surplus_records_go(self):
        with tempfile.TemporaryDirectory() as folder:
            module = Path(folder) / 'context' / 'test_a.py'
            module.mkdir(parents=True)
            now = time.time()
            for index in range(check_cache.PER_MODULE + 2):
                path = module / f'{index}.json'
                path.write_text('{}', encoding='utf-8')
                os.utime(path, (now - index, now - index))
            old = Path(folder) / 'old' / 'test_b.py'
            old.mkdir(parents=True)
            (old / 'x.json').write_text('{}', encoding='utf-8')
            os.utime(old / 'x.json', (now - check_cache.MAX_AGE - 1,) * 2)
            check_cache.prune(folder)
            self.assertEqual(sorted(p.name for p in module.iterdir()),
                             sorted(f'{i}.json' for i in range(check_cache.PER_MODULE)))
            self.assertFalse((Path(folder) / 'old').exists())


class SwitchTests(unittest.TestCase):
    def test_ci_full_and_one_process_reuse_nothing(self):
        with patch('builtins.print'):
            self.assertIsNone(checks.suite_cache('public', False, 4))
            self.assertIsNone(checks.suite_cache('public', True, 1))
            with patch.dict(os.environ, CI='true'):
                self.assertIsNone(checks.suite_cache('public', True, 4))

    def test_full_passes_no_reuse_to_the_suite(self):
        with patch('tooling.checks.subprocess.run') as run, patch('builtins.print'), \
             patch.dict(os.environ, {}, clear=False):
            checks.main(['--full'])
            checks.main([])
        suites = [[str(a) for a in call.args[0]] for call in run.call_args_list if '_suite' in map(str, call.args[0])]
        self.assertNotIn('--reuse', suites[0])
        self.assertIn('--reuse', suites[1])


class LeftOutTests(unittest.TestCase):
    """Only the contents of docs/ and of the root's Markdown files are left out of a module that starts programs:
    no code but the tests names them as files to read, except where listed here, in-process only."""
    READERS = {
        'tooling/cpu.py': 'a link printed in advice',
        'vite.config.mjs': 'emits fresh Doxygen output at docs/api, never reads the Markdown guides',
        'tooling/role_tables.py': 'tests compare the generated guide in process and never start the generator',
        'tooling/migration_map.py': 'guide generation runs separately, tests check the guide in process',
        'tools/os_port.py': 'scans docs for stock addresses; tests import it, never start it',
        'tooling/check_cache.py': 'names them to leave them out',
        'tooling/knowledge.py': 'native builds check code only, tests check evidence and docs in process',
        'sdk.py': 'the docs command, which runs Doxygen on sdk/include and never reads docs/',
        'tools/catalog_audit.py': "skips machine repositories' own docs folders; tests import it, never start it",
    }

    def test_no_program_the_tests_start_reads_the_contents_left_out(self):
        listed = subprocess.run(['git', 'ls-files', '-z'], cwd=ROOT, capture_output=True, check=True).stdout
        names = [n for n in listed.decode('utf-8').split('\0') if n and not n.startswith(('tests/', 'docs/'))
                 and n.endswith(('.py', '.mjs', '.js', '.cjs', '.json', '.yml', '.sh', '.in', '.s', '.cpp', '.hpp'))]
        root_markdown = '|'.join(re.escape(p.name) for p in ROOT.glob('*.md'))
        pattern = re.compile(r'''['"`](\./)?docs(['"/`])|['"`/](%s)['"`]''' % root_markdown)
        found = set()
        for name in names:
            try:
                text = (ROOT / name).read_text(encoding='utf-8')
            except (OSError, UnicodeDecodeError):
                continue
            if any(pattern.search(line) for line in text.splitlines() if not line.lstrip().startswith('#')):
                found.add(name)
        found -= {n for n in found if n.startswith('sdk/templates/')}  # a new repository's own files
        found -= {'tooling/extensions.py'}  # an extension's README.md, in its own folder
        from tooling import knowledge
        # Profile evidence links are data. Native builds never follow them (test_knowledge).
        found -= {f'profiles/{knowledge.TARGET}/knowledge/{domain}.json' for domain in knowledge.DOMAINS}
        self.assertEqual(found, set(self.READERS))
        started = [p.name for p in (ROOT / 'tests').glob('*.py')
                   if p.name != Path(__file__).name and 'os_port.py' in p.read_text(encoding='utf-8')]
        self.assertEqual(started, [], 'a test starts os_port.py: docs/ is then an input of a program')

    def test_the_simulator_default_is_the_tests(self):
        source = (ROOT / 'tests/test_floor_hooks.py').read_text(encoding='utf-8')
        self.assertIn(f"r'{check_cache.CCES}'", source)


if __name__ == '__main__':
    unittest.main()
