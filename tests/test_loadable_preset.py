"""A chosen preset keeps the old sound until its machine is loaded (docs/loadable.md "Loading"), in stock's three preset jobs
(fixtures/loadable_preset.cpp)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.loadable import xymod
import loadable_source
from test_sample_services import HOST_CXX


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class PresetHoldTests(unittest.TestCase):
    def test_a_preset_waits_for_its_machine_and_an_old_choice_for_nothing(self):
        root = xymod.ROOT
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'preset.inc').write_text(''.join(
                loadable_source.piece(name) for name in ('slot lookup', 'load wait', 'preset hold')),
                encoding='utf-8')
            program = Path(folder) / ('preset.exe' if os.name == 'nt' else 'preset')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', '-fno-strict-aliasing', '-I' + folder,
                            '-I' + str(root / 'sdk/include'), *platform_files.FLAGS,
                            str(root / 'tests/fixtures/loadable_preset.cpp'), '-o', str(program)], check=True, timeout=120)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.stdout, 'ok\n')


    def test_a_save_finds_a_mod_by_its_id_and_number(self):
        """A slot's ID is padded with zeros, and behind a project file's is the next text. The number tells a synth from an
        effect with the same ID."""
        source = """#include <cstdio>
#include <cstring>
#include <initializer_list>
typedef unsigned u32;
struct Slot { char id[20], name[16], version[24]; bool active, away, ran; u32 pool; };
Slot slots[6] = {{"karplus", "Karplus", "1.2.0", true, false}, {"keeper", "Keeper", "", true, false},
                 {"off", "Off", "1.0.0", true, true}, {"past", "Past", "3.0.0", false, false, true},
                 {"twin", "Twin Synth", "0.1", true}, {"twin", "Twin FX", "0.2", true}};
const u32 slot_count = 6, planned_count = 4;
namespace opxy { namespace platform { const u32 kFirstModNumber = 0x10000; }}
""" + loadable_source.piece('slot names') + loadable_source.piece('mod name') + """
int main() {
    const char ids[] = "karplus\\0Text of another mod\\0keeper\\0More text than an ID has\\0off\\0past\\0More\\0kar";
    for (const char* id = ids; id < ids + sizeof ids; id += std::strlen(id) + 1) {
        const char *name = "", *version = "";
        const u32 found = sdkLoaderMod(0, id, &name, &version);
        std::printf("%u:%s:%s ", found, name, version ? version : "none");
    }
    for (const u32 number : {0x10003u, 0x10004u, 0x10005u, 0x10006u, 7u, 0u}) {
        const char *name = "", *version = "";
        const u32 found = sdkLoaderMod(number, "twin", &name, &version);
        std::printf("%u:%.4s%s:%s ", found, name, *name ? name + 5 : "", version);
    }
}
"""
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            program = root / ('mod_name.exe' if os.name == 'nt' else 'mod_name')
            (root / 'mod_name.cpp').write_text(source, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-Wno-unused-function', '-o', str(program), str(root / 'mod_name.cpp')], check=True, timeout=60)
            said = subprocess.run([str(program)], capture_output=True, text=True, timeout=10, check=True).stdout
        self.assertEqual(said.split(), ['1:Karplus:1.2.0', '0::', '1:Keeper:none', '0::', '0::', '2:Past:3.0.0', '0::', '0::',
                                       '0::', '1:TwinSynth:0.1', '1:TwinFX:0.2', '0::', '0::', '1:TwinSynth:0.1'])


if __name__ == '__main__':
    unittest.main()
