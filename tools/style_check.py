"""Check new C++ files under sdk/ against the SDK style (docs/style.md).

Files this branch adds (since its merge base with --base, including uncommitted and untracked
ones) are checked whole with clang-format and clang-tidy; existing files are left as they are
until they are rewritten. --fix formats them in place instead of failing.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tooling.language import PORTABLE_STD  # noqa: E402

CXX = ('.hpp', '.h', '.cpp', '.cc')
SCOPE = 'sdk'
PINNED = '22.1.8'   # clang-format and clang-tidy, from PyPI (pip install clang-format==22.1.8 clang-tidy==22.1.8)
TIDY_FLAGS = [PORTABLE_STD, '-ffreestanding', '-fno-exceptions', '-fno-rtti', '-nostdinc++',
              '-I', str(ROOT / 'sdk/include')]


def git(*args):
    return subprocess.run(['git', *args], cwd=ROOT, capture_output=True, text=True, check=True).stdout


def new_files(base):
    """The C++ files under sdk/ that exist now but not at the merge base with `base`."""
    since = git('merge-base', base, 'HEAD').strip()
    added = git('diff', '--name-only', '--diff-filter=A', since, '--', SCOPE).split()
    added += git('ls-files', '--others', '--exclude-standard', '--', SCOPE).split()
    return sorted({path for path in added if path.endswith(CXX) and (ROOT / path).is_file()})


def tool(name, given):
    found = given or shutil.which(name, path=str(Path(sys.executable).parent)) or shutil.which(name)
    if not found:
        raise SystemExit(f'FAIL: no {name}; pip install {name}=={PINNED}')
    version = subprocess.run([found, '--version'], capture_output=True, text=True).stdout
    if PINNED not in version:
        print(f'NOTE: {name} is not {PINNED}; results may differ from CI: {version.strip().splitlines()[-1]}')
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--base', default='origin/staging', help='the branch new files are counted from')
    parser.add_argument('--fix', action='store_true', help='format new files in place')
    parser.add_argument('--no-tidy', action='store_true', help='check formatting only')
    parser.add_argument('--clang-format', help='clang-format to run (default: on PATH)')
    parser.add_argument('--clang-tidy', help='clang-tidy to run (default: on PATH)')
    parser.add_argument('files', nargs='*', help='check these files instead of the new ones')
    args = parser.parse_args(argv)
    files = args.files or new_files(args.base)
    if not files:
        print(f'PASS: no new C++ files under {SCOPE}/')
        return 0
    failed = []
    formatter = tool('clang-format', args.clang_format)
    for path in files:
        command = [formatter, '-i'] if args.fix else [formatter, '--dry-run', '-Werror']
        if subprocess.run([*command, path], cwd=ROOT).returncode:
            failed.append(f'{path}: not formatted (python tools/style_check.py --fix)')
    if not args.no_tidy:
        tidy = tool('clang-tidy', args.clang_tidy)
        for path in files:
            language = 'c++-header' if path.endswith(('.hpp', '.h')) else 'c++'
            if subprocess.run([tidy, '--quiet', path, '--', '-x', language, *TIDY_FLAGS], cwd=ROOT).returncode:
                failed.append(f'{path}: clang-tidy')
    for line in failed:
        print('FAIL: ' + line)
    if failed:
        return 1
    print(f'PASS: {len(files)} new C++ file{"s" * (len(files) != 1)} follow docs/style.md')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
