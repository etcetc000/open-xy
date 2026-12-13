"""One native.in_folders job in a Python of its own: python -m tooling.link_job TASK ANSWER. TASK holds the caller's
import path, then native._folder_job's arguments; ANSWER gets its result."""
import pickle
import sys


def main(task, answer):
    with open(task, 'rb') as f:
        sys.path[:] = pickle.load(f)
        arguments = pickle.load(f)
    from tooling import native
    result = native._folder_job(*arguments)
    with open(answer + '.partial', 'wb') as f:
        pickle.dump(result, f)
    import os
    os.replace(answer + '.partial', answer)


if __name__ == '__main__':
    main(*sys.argv[1:3])
