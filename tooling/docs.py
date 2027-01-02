"""Build the SDK reference with Doxygen (the root Doxyfile).

The public headers by default; --internal adds the platform sources and private members.
--strict fails on any warning, including in CI (docs/style.md).
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

from .formats import require
from .machines.versions import V2_VERSION
from .pipeline import ROOT

OUT = ROOT / 'local/docs'
INTERNAL_INPUT = ('sdk/include/opxy', 'sdk/platform')


def configuration(out, internal, strict):
    """The Doxyfile with this build's settings after it: later settings win."""
    settings = {
        'PROJECT_NUMBER': '.'.join(map(str, V2_VERSION)) + '-beta',
        'OUTPUT_DIRECTORY': f'"{out.as_posix()}"',
        'WARN_LOGFILE': f'"{out.as_posix()}/warnings.log"',
        'WARN_AS_ERROR': 'FAIL_ON_WARNINGS' if strict else 'NO',
    }
    if internal:
        settings.update({'EXCLUDE': '', 'EXCLUDE_SYMBOLS': '', 'INPUT': ' '.join(INTERNAL_INPUT),
                         'FILE_PATTERNS': '*.hpp *.h *.cpp',
                         'EXTRACT_PRIVATE': 'YES', 'EXTRACT_ANON_NSPACES': 'YES', 'PROJECT_BRIEF': '"SDK internals"'})
    else:
        # Top-level forwarding headers select the frozen compatibility contract.
        aliases = sorted(p.relative_to(ROOT).as_posix() for p in (ROOT / 'sdk/include/opxy').glob('*.hpp')
                         if (p.parent / 'v1' / p.name).is_file())
        settings['EXCLUDE'] = ' '.join(['sdk/include/opxy/detail', 'sdk/include/opxy/v1', *aliases])
    text = (ROOT / 'Doxyfile').read_text(encoding='utf-8')
    return text + ''.join(f'{key} = {value}\n' for key, value in settings.items())


def main(argv=None):
    parser = argparse.ArgumentParser(prog='sdk.py docs', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--internal', action='store_true', help='also document the platform sources and private members')
    parser.add_argument('--strict', action='store_true', help='fail on any Doxygen warning')
    parser.add_argument('--out', type=Path, help='output folder (default: local/docs/public or local/docs/internal)')
    parser.add_argument('--doxygen', default=os.getenv('DOXYGEN', 'doxygen'), help='Doxygen 1.18.0 (or set DOXYGEN)')
    args = parser.parse_args(argv)
    out = (args.out or OUT / ('internal' if args.internal else 'public')).resolve()
    try:
        doxygen = shutil.which(args.doxygen)
        require(doxygen is not None, f'No {args.doxygen}; install Doxygen 1.18.0 (https://www.doxygen.nl)')
        out.mkdir(parents=True, exist_ok=True)
        result = subprocess.run([doxygen, '-'], input=configuration(out, args.internal, args.strict), text=True,
                                cwd=ROOT, timeout=600, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        log = out / 'warnings.log'
        found = [line for line in log.read_text(encoding='utf-8').splitlines()
                 if ' warning: ' in line or ' error: ' in line] if log.is_file() else []
        warnings = len(found)
        if args.strict:
            print(*found[:40], sep='\n', end='\n' if found else '')
        require(result.returncode == 0 and (not args.strict or not warnings), f'Doxygen failed; {warnings} warnings in {log}')
        print(f'PASS: {out / "html/index.html"}; {warnings} warnings in {log}')
        return 0
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print('FAIL: ' + str(error))
        return 1
