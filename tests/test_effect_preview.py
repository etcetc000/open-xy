"""An effect's browser preview wrapper (tooling/adapters.generate_effect_preview): its generated
source, and its behavior compiled for the host."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tooling.adapters import generate_effect_preview
from tooling.machines import machine_at
from machine_fixtures import FOLDER, fixture
from test_sample_services import HOST_CXX
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}


def generate(m):
    with tempfile.TemporaryDirectory() as folder:
        return generate_effect_preview(folder, m).read_text()


class Generation(unittest.TestCase):
    def test_probefx_wrapper_exports_dry_parameter(self):
        text = generate(fixture('probefx'))
        self.assertIn('opxy_effect_dry_kind() { return 2; }', text)
        self.assertIn('opxy_effect_dry_value() { return 3; }', text)   # 'dry' is control 3
        self.assertIn('opxy_effect_parameter_count() { return 8; }', text)
        self.assertNotIn('send_bus::raise', text)

    def test_probefxpage_wrapper_declares_every_option(self):
        text = generate(fixture('probefxpage'))
        for needle in ('opxy_effect_parameter_count() { return 12; }', 'opxy_effect_buffer_words() { return 1024; }',
                       'send_bus::raise<9>', 'send_bus::lower<9>', 'opxy_effect_transport() { return 1; }',
                       'opxy_take_audio'):
            self.assertIn(needle, text)

    def test_an_effect_without_options_declares_none(self):
        text = generate(fixture('probefx'))
        for needle in ('opxy_effect_buffer_words() { return 0; }', 'opxy_effect_transport() { return 0; }',
                       'opxy_effect_bus_shift() { return 0; }'):
            self.assertIn(needle, text)
        self.assertNotIn('opxy_take_audio', text)


# Included, not linked, so the wrapper's state and buffer (internal to it) can be read directly.
# Each case returns 0 or the number of the check it failed.
MAIN = r"""#include "effect_preview.cpp"
#include <cstdlib>
#include <cstring>
#define CHECK(code, condition) do { if (!(condition)) return code; } while (0)
static opxy::u32 words = 1024;
static void fill(opxy::i32 left, opxy::i32 right) {
    for (unsigned i = 0; i < 64; ++i) { opxy_effect_left()[i] = left; opxy_effect_right()[i] = right; }
}
static int buffer() {
    CHECK(1, opxy_effect_buffer_words() == words);
    opxy_effect_load();
    opxy::i32 first[1024];
    for (unsigned i = 0; i < words; ++i) { CHECK(2, fx_buffer[i] != 0); first[i] = fx_buffer[i]; }
    // The pattern is the same at every load, and the effect's own writes do not outlast a reset.
    opxy_effect_load();
    CHECK(3, std::memcmp(first, fx_buffer, sizeof first) == 0);
    fill(1000, 1000);
    opxy_effect_process(1200);
    opxy::i32 after[1024];
    std::memcpy(after, fx_buffer, sizeof after);
    CHECK(4, std::memcmp(first, after, sizeof first) != 0);
    opxy_effect_reset();
    CHECK(5, std::memcmp(after, fx_buffer, sizeof after) == 0);
    CHECK(6, fx_state.written == 0 && fx_state.seen_bpm_x10 == 0);
    return 0;
}
static int saturation() {
    opxy_effect_load();
    for (unsigned i = 0; i < 64; ++i) {
        opxy_effect_left()[i] = i % 2 ? 0x7fffffff : -2147483647 - 1;
        opxy_effect_right()[i] = i % 2 ? -2147483647 - 1 : 0x7fffffff;
    }
    opxy_effect_process(0);
    for (unsigned i = 0; i < 64; ++i) {
        const opxy::i32 l = opxy_effect_left()[i], r = opxy_effect_right()[i];
        CHECK(1, i % 2 ? (l > 0 && r < 0) : (l < 0 && r > 0));
        CHECK(2, std::llabs(static_cast<long long>(l)) <= (1 << 22) && std::llabs(static_cast<long long>(r)) <= (1 << 22));
    }
    return 0;
}
static int passthrough() {
    opxy_effect_load();
    opxy::i32 wanted[64];
    for (unsigned i = 0; i < 64; ++i) {
        wanted[i] = i == 0 ? (1 << 22) - 1 : i == 1 ? -(1 << 22) + 1 : i == 2 ? 0 : static_cast<opxy::i32>(i * 65537) - (1 << 21);
        opxy_effect_left()[i] = wanted[i];
        opxy_effect_right()[i] = -wanted[i];
    }
    opxy_effect_process(0);
    for (unsigned i = 0; i < 64; ++i)
        CHECK(1, opxy_effect_left()[i] == wanted[i] && opxy_effect_right()[i] == -wanted[i]);
    return 0;
}
static int transport() {
    CHECK(1, opxy_effect_transport() == 1);
    opxy_effect_load();
    fill(0, 0);
    opxy_effect_process(1200);
    CHECK(2, fx_state.seen_bpm_x10 == 1200);
    for (unsigned i = 0; i < 3; ++i) opxy_effect_process(1200);
    CHECK(3, fx_ticks96 == 1);   // four blocks at 120 BPM: 29.5M of 26.46M units per tick
    opxy_effect_process(0);
    CHECK(4, fx_state.seen_bpm_x10 == 0);
    return 0;
}
static int audio() {
    opxy_effect_load();
    fill(1234, 0);
    opxy_effect_process(0);
    opxy::u32 out[16];
    CHECK(1, opxy_audio_words() == 1 && opxy_audio_capacity() == 16);
    CHECK(2, opxy_take_audio(14, out) == 1);
    CHECK(4, opxy_audio_sequence(14) == 1);
    // The effect publishes its first left sample as the bus carries it, raised by its bus shift.
    CHECK(3, out[0] == 1234u << 9);
    return 0;
}
int main(int, char** argv) {
    const char* name = argv[1];
    if (!std::strcmp(name, "buffer")) return buffer();
    if (!std::strcmp(name, "saturation")) return saturation();
    if (!std::strcmp(name, "passthrough")) return passthrough();
    if (!std::strcmp(name, "transport")) return transport();
    if (!std::strcmp(name, "audio")) return audio();
    return 99;
}
"""


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class HostWrapper(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = Path(tempfile.mkdtemp(prefix='effect-preview-'))
        shutil.copytree(FOLDER / 'probefxpage', cls.folder / 'machine')
        source = cls.folder / 'machine'
        generate_effect_preview(source, fixture('probefxpage'))
        (source / 'main.cpp').write_text(MAIN)
        cls.binary = cls.folder / ('test.exe' if os.name == 'nt' else 'test')
        built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                str(source / 'main.cpp'), '-o', str(cls.binary)], capture_output=True, text=True, **HIDDEN)
        if built.returncode:
            shutil.rmtree(cls.folder, ignore_errors=True)
            raise AssertionError(built.stderr)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.folder, ignore_errors=True)

    def check(self, name):
        done = subprocess.run([str(self.binary), name], capture_output=True, text=True, **HIDDEN)
        self.assertEqual(done.returncode, 0, f'{name} failed its check {done.returncode}')

    def test_buffer_is_nonzero_after_load_and_survives_reset(self):
        self.check('buffer')

    def test_bus_shift_saturates_without_sign_flips(self):
        self.check('saturation')

    def test_passthrough_round_trips_below_the_raise_limit(self):
        self.check('passthrough')

    def test_transport_reaches_process(self):
        self.check('transport')

    def test_audio_words_reach_the_host(self):
        self.check('audio')


WASM_CXX = os.environ.get('OPXY_TEST_PREVIEW_CXX', 'clang++')
skip_without_wasm = unittest.skipUnless(
    shutil.which(WASM_CXX) and shutil.which('node') and subprocess.run(
        [WASM_CXX, '--target=wasm32', '-x', 'c++', '-fsyntax-only', os.devnull],
        capture_output=True, **HIDDEN).returncode == 0,
    'Clang with wasm32 and Node required (set OPXY_TEST_PREVIEW_CXX)')


def copy_machine(name, folder):
    """A copy of a fixture machine, for a test that edits it."""
    target = Path(folder) / name
    shutil.copytree(FOLDER / name, target)
    return machine_at(target)


class Build(unittest.TestCase):
    def test_builder_site_still_refuses_effects(self):
        from tooling import preview
        self.assertFalse(preview.previewed(fixture('probefx')))
        self.assertTrue(preview.workbench_previewed(fixture('probefx')))
        self.assertTrue(preview.workbench_previewed(fixture('probesynth')))


@skip_without_wasm
class BuiltEffects(unittest.TestCase):
    """The two effect fixtures, each built once: probefx without a page, probefxpage with one."""
    @classmethod
    def setUpClass(cls):
        from tooling import preview
        cls.folder = tempfile.TemporaryDirectory()
        cls.out = {}
        for name in ('probefx', 'probefxpage'):
            cls.out[name] = Path(cls.folder.name) / name
            preview.build(WASM_CXX, fixture(name), cls.out[name])

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def test_an_effect_without_a_page_builds_and_authenticates(self):
        from tooling import preview
        out = self.out['probefx']
        files = preview.preview_bundle(out, prefix='/effect/')
        self.assertEqual(set(files), {'/effect/manifest.json', '/effect/engine.wasm'})
        manifest = json.loads(files['/effect/manifest.json'][1])
        self.assertEqual((manifest['kind'], manifest['graphics']), ('cpp-browser-preview', {}))
        self.assertEqual(set(preview.preview_bundle(out)), {'/preview/manifest.json', '/preview/engine.wasm'})

    def test_an_effect_with_a_page_exports_its_display_and_snapshots(self):
        from tooling import preview
        out = self.out['probefxpage']
        files = preview.preview_bundle(out, prefix='/effect/')
        self.assertIn('/effect/panel.svg', files)
        names = subprocess.run(
            ['node', '-e', 'const m = new WebAssembly.Module(require("fs").readFileSync(process.argv[1]));'
             'console.log(WebAssembly.Module.exports(m).map(e => e.name).join(" "))', str(out / 'engine.wasm')],
            capture_output=True, text=True, check=True, **HIDDEN).stdout.split()
        for name in ('opxy_display_render', 'opxy_take_audio', 'opxy_audio_capacity', 'opxy_display_extension',
                     'opxy_effect_process', '__heap_base'):
            self.assertIn(name, names)
        self.assertNotIn('opxy_effect_nonsense', names)

    def test_a_changed_effect_source_is_stale(self):
        from tooling import preview
        with tempfile.TemporaryDirectory() as folder:
            m = copy_machine('probefx', folder)
            out = Path(folder) / 'out'
            preview.build(WASM_CXX, m, out)
            (m.root / 'fx.cpp').write_text((m.root / 'fx.cpp').read_text() + '\n// edited\n')
            with self.assertRaisesRegex(ValueError, 'stale'):
                preview.preview_bundle(out)

    def test_a_tampered_effect_module_or_manifest_is_refused(self):
        from tooling import preview
        with tempfile.TemporaryDirectory() as folder:
            # A copy of the built preview, for the test to damage.
            out = Path(shutil.copytree(self.out['probefxpage'], Path(folder).resolve() / 'out'))
            wasm = (out / 'engine.wasm').read_bytes()
            (out / 'engine.wasm').write_bytes(wasm + b'\0')
            with self.assertRaisesRegex(ValueError, 'identity'):
                preview.preview_bundle(out)
            (out / 'engine.wasm').write_bytes(wasm)
            manifest = json.loads((out / 'manifest.json').read_text())
            (out / 'manifest.json').write_text(json.dumps(dict(manifest, extra=1)))
            with self.assertRaisesRegex(ValueError, 'Unexpected preview manifest fields'):
                preview.preview_bundle(out)
            (out / 'manifest.json').write_text(json.dumps(dict(manifest, graphics={})))
            with self.assertRaisesRegex(ValueError, 'graphics'):
                preview.preview_bundle(out)
            (out / 'manifest.json').write_text(json.dumps(manifest))
            (out / 'panel.svg').write_text('<svg/>')
            with self.assertRaisesRegex(ValueError, 'artwork identity'):
                preview.preview_bundle(out)

    def test_the_contract_check_refuses_a_module_missing_an_export(self):
        from tooling import preview
        check = ['node', str(ROOT / 'tools/check_effect_preview.mjs'), str(self.out['probefx'] / 'engine.wasm')]
        exports = set(preview.effect_exports(fixture('probefx').definition))
        self.assertEqual(subprocess.run([*check, json.dumps(sorted(exports))], capture_output=True, **HIDDEN).returncode, 0)
        self.assertNotEqual(subprocess.run([*check, json.dumps(sorted(exports | {'opxy_missing'}))], capture_output=True,
                                           **HIDDEN).returncode, 0)

    def test_a_real_effect_returns_its_input_delayed_by_one_block(self):
        result = subprocess.run(['node', str(ROOT / 'tests/fixtures/effect_engine_probe.mjs'), str(self.out['probefxpage'] / 'engine.wasm')],
                                capture_output=True, text=True, **HIDDEN)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), 'ok')

    def test_effect_screen_reads_project_tempo_and_its_own_send(self):
        from tooling import preview
        with tempfile.TemporaryDirectory() as folder:
            m = copy_machine('probefxpage', folder)
            source = m.root / 'display.cpp'
            source.write_text(source.read_text().replace(
                'path.key = state.serial;',
                'const auto levels = sendLevels(input.track); '
                'path.key = projectTempoX10() + (levels.available ? levels.input - levels.output : -1);'))
            out = Path(folder) / 'out'
            preview.build(WASM_CXX, machine_at(m.root), out)
            result = subprocess.run(['node', str(ROOT / 'tests/fixtures/effect_engine_probe.mjs'),
                                     str(out / 'engine.wasm'), 'readings'], capture_output=True, text=True, timeout=30, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')

    def test_wide_effect_snapshot_sequence_reaches_the_display_path(self):
        from tooling import preview
        with tempfile.TemporaryDirectory() as folder:
            m = copy_machine('probefxpage', folder)
            definition = m.definition
            definition['resources']['display']['audioWords'] = 32
            (m.root / 'definition.json').write_text(json.dumps(definition))
            source = m.root / 'display.cpp'
            source.write_text(source.read_text().replace('draw::AudioInput', 'draw::TelemetryInput')
                              .replace('path.key = state.serial;', 'path.key = input.audio_sequence;'))
            out = Path(folder) / 'out'
            preview.build(WASM_CXX, machine_at(m.root), out)
            result = subprocess.run(['node', str(ROOT / 'tests/fixtures/effect_engine_probe.mjs'),
                                     str(out / 'engine.wasm'), 'wide'], capture_output=True, text=True, timeout=30, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
