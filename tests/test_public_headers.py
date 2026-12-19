"""The supported SDK paths work in isolation and alongside legacy includes."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from tooling.pipeline import ROOT, NO_WINDOW

INCLUDE = ROOT / 'sdk/include'
API = INCLUDE / 'opxy'


def compile_host(*args):
    result = subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Werror', '-I', str(INCLUDE),
                             *map(str, args)], capture_output=True, text=True, timeout=240, creationflags=NO_WINDOW)
    if result.returncode:
        raise AssertionError(result.stderr[:4000])


class PublicHeaders(unittest.TestCase):
    def test_public_headers_are_self_contained(self):
        with tempfile.TemporaryDirectory() as tmp:
            files = []
            for h in sorted(API.rglob('*.hpp')):
                if h.name == 'segments.hpp':
                    continue
                relative = h.relative_to(INCLUDE).as_posix()
                unit = Path(tmp) / (relative.replace('/', '_') + '.cpp')
                unit.write_text(f'#include <{relative}>\n', encoding='utf-8')
                files.append(unit)
            compile_host('-fsyntax-only', *files)

    def test_target_code_stays_behind_the_interface(self):
        for h in API.rglob('*.hpp'):
            if h.relative_to(API).parts[0] == 'detail':
                continue
            source = re.sub(r'//.*', '', h.read_text(encoding='utf-8'))
            self.assertNotRegex(source, r'__bfin__|__wasm__|__asm__|\basm\s*\(|extern\s+"C"', str(h))

    def test_legacy_and_current_paths_can_mix(self):
        headers = sorted(h.name for h in (API / 'v1').glob('*.hpp') if h.name != 'segments.hpp')
        current = {h.name for h in API.glob('*.hpp') if h.name != 'segments.hpp'}
        self.assertEqual(current, set(headers) | {'module.hpp'})
        self.assertEqual(len(headers), 35)
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'mix.cpp'
            src.write_text(''.join(f'#include <opxy/{prefix}{name}>\n' for name in headers
                                   for prefix in ('', 'v1/')) + '#include <opxy/module.hpp>\n#include <opxy/core/Module.hpp>\n',
                           encoding='utf-8')
            compile_host('-fsyntax-only', src)

    def test_display_and_audio_doubles(self):
        code = r"""
#include <opxy/testing/Doubles.hpp>
#include <opxy/tone.hpp>
#include <opxy/device_identity.hpp>
using namespace opxy;
int main() {
    u8 bytes[device_identity_bytes] = {17}, out[device_identity_bytes] = {};
    if (!testing::setDeviceIdentity(bytes) || !device_identity(out, sizeof out) || out[0] != 17) return 1;
    testing::setToneOffsetSource([](u32 owner) -> i32 { return owner + 3; });
    if (tone_offset(2) != 5) return 2;
    testing::setControlInteractionSource(true);
    if (!testing::submitControlInteraction(0, 1, 2, 3) || control_interaction::latest(0).serial != 1) return 3;
    draw::SampleOverview overview{};
    overview.gain = 13;
    testing::setSampleOverview(overview);
    if (opxy_sample_overview()->gain != 13) return 4;
    testing::setTrackControlDisplay(4, 7);
    testing::setTrackCopies(0, 3);
    if (control::copies(0) != 3 || control::from_control(4) != 7) return 5;
    draw::ShiftRow row{};
    row.values[0] = 14;
    testing::setSynthShiftRow(2, row);
    if (opxy_synth_shift(2)->values[0] != 14 || opxy_synth_shift(1)->values[0] != 0) return 6;
    return 0;
}
"""
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'test.cpp'
            src.write_text(code, encoding='utf-8')
            binary = Path(tmp) / ('test.exe' if os.name == 'nt' else 'test')
            compile_host(src, ROOT / 'sdk/host/display_doubles.cpp', '-o', binary)
            subprocess.run([str(binary)], check=True, timeout=20, creationflags=NO_WINDOW)
