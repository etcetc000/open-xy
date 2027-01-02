"""End-to-end opt-in fixtures for the native SDK and the host callback checks."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from tooling import native, extensions
from tooling.performance import platform_defines

CLIENTS = {
    'router': (['performancePanel', 'performanceRecord', 'finalNotes'],
               'bool route(const Frame&,const Gate*,const opxy::performance::Output&){return false;}'),
    'listener': (['performancePanel', 'performanceRecord', 'physicalMic'],
                 'const Microphone& microphone(){static constexpr Microphone api{}; return api;}'),
    'recorder': (['performancePanel', 'performanceRecord', 'observeOutput', 'patternCopies'],
                 'void observe(const Frame&,const Gate*){}\nvoid editor(const Frame&,const Copies&){}'),
    'bar_edit': (['barEditing'], ''),
}


def fixture(root, name, model=None):
    permissions, code = CLIENTS[model or name]
    dest = Path(root) / name
    dest.mkdir()
    data = dict(id=name, name=name.title().replace('_', ' '), description='Resident service fixture.',
                sdk='^2.1', claims=[], actions=[], experimental=permissions)
    (dest/'extension.json').write_text(json.dumps(data))
    if 'barEditing' in permissions:
        code = ('void offer(const Context&,const Control&,const Actions&){}\n'
                'extern constexpr Hooks hooks = Hooks().with_queued_control(offer);')
    else:
        code += '\nconst Project& projectRecord(){static constexpr Project record{};return record;}'
        code += ('\nopxy::performance::Claim panel(const opxy::performance::Input&){return opxy::performance::Claim::Pass;}\n'
                 'extern constexpr Hooks hooks{};')
    (dest/'extension.cpp').write_text(
        '#include <opxy/extension/Extension.hpp>\n#include <opxy/extension/Performance.hpp>\n'
        'namespace opxy::extensions::' + name + ' {\nusing namespace opxy::performance;\n' + code + '\n}\n')
    return {'extension': str(dest)}


def selection(entries):
    return native.configuration(entries, memory='full', loader_base=True)


class Performance(unittest.TestCase):
    def test_planner(self):
        with TemporaryDirectory() as root:
            entries = [fixture(root, name) for name in CLIENTS]
            for mask in range(16):
                with self.subTest(mask=mask):
                    profile, machines, _ = selection([e for i, e in enumerate(entries) if mask & 1 << i])
                    flags = platform_defines(machines.extensions)
                    self.assertEqual('-DOPXY_PERFORMANCE=1' in flags, bool(mask & 7))
                    self.assertEqual('-DOPXY_BAR_EDITING=1' in flags, bool(mask & 8))
                    for bit, name in enumerate(('ROUTE', 'MICROPHONE', 'EDITOR')):
                        self.assertEqual(f'-DOPXY_{name}=1' in flags, bool(mask & (1 << bit)))
                    for name in ('PANEL', 'PROJECTRECORD'):
                        self.assertEqual(flags.count(f'-DOPXY_{name}=1'), int(bool(mask & 7)))
                    symbols = [p.get('symbol', '') for p in profile['patches']]
                    self.assertEqual(symbols.count('sdk_perf_attack'), int(bool(mask & 7)))
                    self.assertEqual(symbols.count('sdk_perf_render'), int(bool(mask & 1)))
                    self.assertEqual(symbols.count('sdk_perf_mic'), int(bool(mask & 2)))
                    self.assertEqual(symbols.count('sdk_bar_finish_frame'), int(bool(mask & 8)))

    def test_exclusive(self):
        with TemporaryDirectory() as root:
            for name in CLIENTS:
                entries = [fixture(root, name), fixture(root, 'test_' + name, name)]
                with self.assertRaisesRegex(Exception, 'multiple owners'):
                    extensions.check_collection([extensions.extension_at(e['extension']) for e in entries])

    def test_physical_turn_priority(self):
        from test_extension_runtime import build_and_run, map_stock
        with TemporaryDirectory() as root:
            folder = Path(root)
            map_stock(folder)
            fixture = Path(__file__).parent / 'fixtures'
            source = folder / 'panel_turn.cpp'
            source.write_text(r"""
#define OPXY_PANEL 1
#define main ordinary_turns
#include "multi_lfo_control.cpp"
#undef main
static unsigned accepted;
static bool claim;
bool opxy::platform::performance::instrumentTurn(u32 index, const i32* delta) {
    if (!claim || (index != 1 && index != 4) || delta[1] != 2) return false;
    ++accepted;
    return true;
}
int main() {
    if (ordinary_turns()) return 1;
    passed=0;
    top=0x8400dff8;
    selected=3;
    page=3;
    shift=1;
    multi_lfo::testOn = true;
    claim = true;
    popup=0;
    i32 event[]{0,2};
    sdkPageTurn(&top,1,event);
    sdkPageTurn(&top,4,event);
    CHECK(accepted==2 && !passed && !popup);
    sdkPageAuxTurn(&top,1,event);
    CHECK(accepted==2 && passed==1);
    claim = false;
    sdkPageTurn(&top,1,event);
    CHECK(accepted==2 && passed==2);
    return 0;
}
""")
            build_and_run(self, source, folder, (fixture,))

    def test_delivery(self):
        from test_extension_runtime import build_and_run, map_stock, PLATFORM
        with TemporaryDirectory() as root:
            folder = Path(root)
            map_stock(folder)
            kit = PLATFORM / 'extension'
            build_and_run(self, Path(__file__).parent / 'fixtures' / 'performance_delivery.cpp', folder, (kit,))

    def test_records(self):
        import os
        import subprocess
        from test_projects import host_writer
        with TemporaryDirectory() as root:
            folder = Path(root)
            host = host_writer(folder, 'performance_records.cpp', ('-DOPXY_PROJECTRECORD',))
            project = folder/'workspace.xy'
            companion = project.with_suffix('.oxy')

            def read(action='read', **kwargs):
                return subprocess.check_output([host, project, action], text=True, **kwargs).strip()

            subprocess.run([host, project], check=True)
            self.assertEqual(read(), '17 29')
            self.assertEqual(read('overwrite', env=dict(os.environ, ONE_OWNER='1')), '17 0')
            self.assertEqual(read(), '51 29')
            saved = companion.read_bytes()
            self.assertEqual(subprocess.run([host, project, 'bad', 'owner']).returncode, 5)
            self.assertEqual(companion.read_bytes(), saved)
            companion.write_bytes(saved.replace(b'"Mw=="', b'"!"'))
            self.assertEqual(read(), '0 0')
            companion.write_bytes(saved)
            project.write_bytes(b'wrong binding')
            self.assertEqual(read(), '0 0')
