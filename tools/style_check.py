"""Check new C++ files under sdk/ against the SDK style (docs/style.md).

Check new files since the merge base with --base, including untracked and uncommitted files.
Check new headers in full. For SDK 1 header splits, format the whole file and lint new code.
Use --fix to format in place. Explicit paths always request a full check.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tooling.platform_files import INCLUDES, cpp_stem  # noqa: E402
from tooling.language import PORTABLE_STD  # noqa: E402

CXX = ('.hpp', '.h', '.cpp', '.cc')
SCOPE = 'sdk'
PINNED = '22.1.8'   # clang-format and clang-tidy, from PyPI (pip install clang-format==22.1.8 clang-tidy==22.1.8)
TIDY_FLAGS = [PORTABLE_STD, '-ffreestanding', '-fno-exceptions', '-fno-rtti', '-nostdinc++',
              '-I', str(ROOT / 'sdk/include'), '-I', str(ROOT / 'sdk/platform/blackfin/freestanding')]


# The SDK 1 headers split across domains. The original headers remain as
# forwarding includes, so git cannot report these splits as renames.
SPLITS = {
    'audio_transport': 'testing/HostTelemetryBank ui/AudioTransport',
    'control_interaction': 'detail/abi/ControlInteraction ui/ControlEvent ui/ControlInteraction v1/control_interaction',
    'device_identity': 'detail/target/blackfin/DeviceIdentity detail/target/host/DeviceIdentity '
                       'system/DeviceIdentity v1/device_identity',
    'double_tap': 'extension/DoubleTap',
    'draw': 'detail/ui/Validate math/Trig ui/ExtendedFrame ui/Frame ui/NoteTracker ui/ScreenInput ui/Drawing',
    'effect': 'music/Division',
    'encoder_activity': 'ui/EncoderActivity',
    'extension': 'extension/Extension',
    'lease_pool': 'system/LeasePool',
    'live_input': 'extension/LiveInput',
    'native': 'system/Native',
    'output_levels': 'ui/OutputLevels',
    'page_header': 'text/Format ui/PageHeader',
    'player': 'player/Lifecycle player/Player time/Clock',
    'q15': 'detail/target/host/Q15',
    'q31': 'detail/target/host/Q31',
    'rom_float': 'math/RomFloat',
    'sample': 'sampling/SampleView',
    'sample_analysis': 'sampling/Analysis',
    'sample_engine': 'sample_engine/SampleEngine',
    'sample_kernel': 'detail/abi/SampleKernel sampling/Kernel',
    'sample_overview': 'detail/abi/SampleOverview',
    'sample_studio': 'extension/SampleStudio',
    'synth_shift': 'detail/abi/SynthShift synth/Synth',
    'telemetry': 'ui/AudioSnapshot',
    'tone': 'detail/target/blackfin/Tone detail/target/host/Tone detail/target/V1Tone drum/Drum music/Pitch',
    'track_control': 'detail/abi/TrackControl track_control/TrackControl',
    'transport': 'time/Transport',
    'usb_host': 'extension/UsbHost',
}
ORIGINS = {f'sdk/include/opxy/{dest}.hpp': f'sdk/include/opxy/{old}.hpp'
           for old, targets in SPLITS.items() for dest in targets.split()}
ORIGINS['sdk/platform/opxy-1.2.1/player/PlayerControls.hpp'] = 'sdk/platform/opxy-1.2.1/player_controls.hpp'


def new_ranges(before, after):
    """Which lines have code that the original header did not contain? Ignore wrapping and Doxygen."""
    def tokens(line):
        # Keep every callback token. A second word can be part of the type.
        result = re.findall(r'"(?:\\.|[^"\\])*"|//.*|\w+|\S', line)
        if result and result[-1].startswith('//'):
            result.pop()
        return result

    original = ' ' + ' '.join(word for line in before.splitlines() for word in tokens(line)) + ' '
    ranges = []
    for index, line in enumerate(after.splitlines(), 1):
        words = tokens(line)
        # clang-format adds braces on control statements and a comma on the last enumerator.
        if words and words[-1] in ('{', ','):
            words.pop()
        if not words or ' ' + ' '.join(words) + ' ' in original:
            continue
        if ranges and ranges[-1][1] == index - 1:
            ranges[-1][1] = index
        else:
            ranges.append([index, index])
    return ranges


def split_filter(path, since):
    """Limit tidy to new lines of a known split. Explicit file checks always check the whole file."""
    if not since or path not in ORIGINS:
        return []
    old = ORIGINS[path]
    if not git('diff', '--name-only', '--diff-filter=MD', since, '--', old).strip():
        return []
    before = git('show', since + ':' + old)
    lines = new_ranges(before, (ROOT / path).read_text(encoding='utf-8'))
    # An empty clang-tidy range list selects the entire file. Use the first comment or pragma.
    return ['--line-filter=' + json.dumps([dict(name=Path(path).name, lines=lines or [[1, 1]])])]


def moved_units(since):
    """Documentation can push the similarity of a platform move below Git's 50% threshold."""
    rows = git('diff', '-M20%', '--diff-filter=R', '--name-status', since, '--', 'sdk/platform')
    return {dest for _, src, dest in (line.split('\t') for line in rows.splitlines())
            if (Path(src).parent in (Path('sdk/platform'), Path('sdk/platform/opxy-1.2.1'))
                or src.casefold() == dest.casefold())
            and Path(dest).name in (Path(src).name, cpp_stem(Path(src).stem) + Path(src).suffix)}


def retired(path):
    """The removed v1 header must produce an error. Only the diagnostic stub is exempt."""
    if path != 'sdk/include/opxy/v1/segments.hpp':
        return False
    code = [line.strip() for line in (ROOT / path).read_text(encoding='utf-8').splitlines()
            if line.strip() and not line.lstrip().startswith('//')]
    return len(code) == 2 and code[0] == '#pragma once' and code[1].startswith('#error "opxy/segments.hpp was removed')


def git(*args):
    return subprocess.run(['git', *args], cwd=ROOT, capture_output=True, encoding='utf-8', check=True).stdout


def new_files(since):
    """The C++ files under sdk/ that exist now but not at the merge base with `base`."""
    moved = moved_units(since)
    added = git('diff', '--name-only', '--diff-filter=A', since, '--', SCOPE).splitlines()
    added += git('ls-files', '--others', '--exclude-standard', '--', SCOPE).splitlines()
    return sorted({path for path in added if path not in moved and path.endswith(CXX) and (ROOT / path).is_file()})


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
    since = None if args.files else git('merge-base', args.base, 'HEAD').strip()
    files = args.files or new_files(since)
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
            if retired(path):
                continue
            language = 'c++-header' if path.endswith(('.hpp', '.h')) else 'c++'
            # Platform sources resolve stock bindings through the native include search path.
            platform = [f"-I{p}" for p in INCLUDES] if Path(path).as_posix().startswith("sdk/platform/") else []
            command = [tidy, '--quiet', *split_filter(path, since), path, '--', '-x', language, *TIDY_FLAGS, *platform]
            if subprocess.run(command, cwd=ROOT).returncode:
                failed.append(f'{path}: clang-tidy')
    for line in failed:
        print('FAIL: ' + line)
    if failed:
        return 1
    print(f'PASS: {len(files)} new C++ file{"s" * (len(files) != 1)} follow docs/style.md')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
