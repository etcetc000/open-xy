"""One native.in_folders job in a Python of its own: python -m tooling.link_job TASK ANSWER. TASK holds the caller's
import path, then native._folder_job's arguments; ANSWER gets its result."""
import pickle
import sys


def main(task, answer):
    with open(task, 'rb') as f:
        sys.path[:] = pickle.load(f)
        arguments = pickle.load(f)
    from tooling import native
    results, events = native._folder_job(*arguments)
    for index, value in list(results.items()):
        try:
            pickle.loads(pickle.dumps(value))
        except Exception as error:  # an answer that does not pickle is reported, not lost
            results[index] = RuntimeError(f'{type(value).__name__}: {value!r} ({error})')
    with open(answer + '.partial', 'wb') as f:
        pickle.dump((results, events), f)
    import os
    os.replace(answer + '.partial', answer)


if __name__ == '__main__':
    main(*sys.argv[1:3])
