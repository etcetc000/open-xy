"""Sharing machine code must neither merge unrelated inputs nor share mutable state."""
from dataclasses import replace
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from test_cpp_modules import COMPILER, HOST

from tooling import machine_modules as modules


class Modules(unittest.TestCase):
    def setUp(self):
        scratch = TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name).resolve()
        self.declaration = dict(name='pulse', repository='example/synth', license='MIT',
                                upstream='example/osc', sources=['osc.cpp'], headers=['osc.hpp'])

    def machine(self, name, value=1, **changes):
        folder = self.root / name / 'modules/pulse'
        folder.mkdir(parents=True)
        (folder / 'osc.cpp').write_text('#include "osc.hpp"\nOPXY_MODULE_NAMESPACE_BEGIN(pulse)\n'
                                         'int level() { return kLevel; }\nOPXY_MODULE_NAMESPACE_END\n')
        (folder / 'osc.hpp').write_text('#include <opxy/core/Module.hpp>\n#include "level.hpp"\n'
                                         'OPXY_MODULE_NAMESPACE_BEGIN(pulse)\nint level();\nOPXY_MODULE_NAMESPACE_END\n')
        (folder / 'level.hpp').write_text(f'constexpr int kLevel = {value};\n')
        return SimpleNamespace(id=name, modules=modules.read(self.root / name, [self.declaration | changes], ()))

    def test_drawn_player_links_its_module(self):
        from tooling.machine_test import drawn_player
        from v2_fixtures import port
        player = port(self.root, 'probeplayer')
        player = replace(player, modules=self.machine(player.id).modules)
        display = player.root / 'display.cpp'
        source = display.read_text(encoding='utf-8')
        self.assertIn('++display.frames;', source)
        display.write_text('#include "modules/pulse/osc.hpp"\n' +
                           source.replace('++display.frames;', 'display.frames += pulse::level();'),
                           encoding='utf-8')
        self.assertEqual(drawn_player(player, HOST[0], self.root), 720)

    def test_sharing_is_independent_of_first_user(self):
        a, b = self.machine('a'), self.machine('b')
        self.assertEqual(modules.flags(a), modules.flags(b))
        self.assertEqual(len(modules.sources(b)), 1)
        shared = modules.selection([a, b])
        self.assertEqual(len(shared), 1)
        self.assertEqual(next(iter(shared.values()))[2], ['a', 'b'])
        self.assertEqual(list(shared), list(modules.selection([b])))
        self.assertEqual(modules.selection([SimpleNamespace(id='legacy')]), {})

    def pitch_module(self):
        from tooling.machines import machine_at
        from v2_fixtures import port
        kit = port(self.root, 'probekit25')
        source = self.machine(kit.id).modules[0].directory / 'osc.cpp'
        source.write_text('#include <opxy/drum/Drum.hpp>\n' +
                          source.read_text().replace('return kLevel;', 'return opxy::tone_offset(1);'))
        engine = kit.root / 'engine.cpp'
        engine.write_text('#include "modules/pulse/osc.hpp"\n' + engine.read_text().replace(
            'voice.phase += pitch[i];', 'voice.phase += pitch[i] + static_cast<opxy::u32>(pulse::level());'))
        manifest = kit.root / 'machine.json'
        manifest.write_text(json.dumps(dict(json.loads(manifest.read_bytes()), modules=[self.declaration])))
        return machine_at(kit.root)

    def grant_pitch(self, kit):
        from tooling.machines import machine_at
        path = kit.root / 'definition.json'
        value = json.loads(path.read_bytes())
        value['resources']['tonePitch'] = 1
        path.write_text(json.dumps(value))
        return machine_at(kit.root)

    def test_module_sharing_requires_the_same_sdk_permissions(self):
        from tooling.machines import machine_at
        kit = self.pitch_module()
        granted = self.grant_pitch(kit)
        same = machine_at(kit.root)
        self.assertEqual(len(modules.selection([granted, same])), 1)
        self.assertEqual(len(modules.selection([kit, granted])), 2)
        self.assertEqual(list(modules.selection([kit, granted])), list(modules.selection([granted, kit])))
        self.assertNotIn('-DOPXY_KIT_TONE_PITCH=1', kit.modules[0].flags)
        self.assertIn('-DOPXY_KIT_TONE_PITCH=1', granted.modules[0].flags)

    @unittest.skipUnless((COMPILER / 'bin').is_dir(), 'Blackfin compiler required')
    def test_native_module_cannot_borrow_pitch_from_a_player(self):
        from test_service_links import run
        from v2_fixtures import FOLDER
        kit = self.pitch_module()
        for enabled in (False, True):
            if enabled:
                kit = self.grant_pitch(kit)
            result = run([sys.executable, 'sdk.py', 'compile', '--compiler', COMPILER,
                          '--toolchain', COMPILER / 'bin', '--machine', kit.root,
                          '--machine', FOLDER / 'probetones', '--out', self.root / f'pitch-{enabled}'])
            self.assertEqual(result.returncode == 0, enabled, result.stderr[-2000:])
            if not enabled:
                self.assertIn('resources.tonePitch', result.stdout + result.stderr)

    def test_transitive_inputs_repository_and_flags_separate_versions(self):
        a = self.machine('a')
        b = self.machine('b', value=2)
        c = self.machine('c', repository='example/fork')
        with patch('tooling.native.settings.CXX_FLAGS', ['-Os']):
            d = self.machine('d')
        self.assertEqual(len(modules.selection([a, b, c, d])), 4)
        collision = replace(a.modules[0], digest=a.modules[0].digest[:8] + 'f' * 56)
        with self.assertRaisesRegex(ValueError, 'collision'):
            modules.selection([a, SimpleNamespace(id='collision', modules=(collision,))])

    def test_shared_memory_is_a_subset_of_sdk_bytes(self):
        from tooling.memory import library_bytes
        owners = dict.fromkeys(modules.selection([self.machine('a'), self.machine('b')]))
        owners.update({'sdk/runtime/_opxy_sine_q31.o': None, 'sdk/runtime/_muldi3.o': None, 'a/voice.o': 'a'})
        usage = library_bytes(owners, lambda name: 1028 if 'sine' in name else 8)
        self.assertEqual(usage, dict(sdk_tables=1028, machine_modules=8))

    def test_declarations(self):
        self.machine('a')
        for changes in (dict(name='../x'), dict(sources=['../osc.cpp']), dict(headers=['missing.hpp']),
                        dict(license=''), dict(sources=['osc.cpp'] * 2), dict(upstream=None)):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                modules.read(self.root / 'a', [self.declaration | changes], ())
        with self.assertRaisesRegex(ValueError, 'separately'):
            modules.read(self.root / 'a', [self.declaration], ('modules/pulse/osc.cpp',))
        for include in ('"../outside.hpp"', 'MACRO'):
            (self.root / 'a/modules/pulse/level.hpp').write_text('#include ' + include)
            with self.assertRaisesRegex(ValueError, 'module includes'):
                modules.read(self.root / 'a', [self.declaration], ())

    @unittest.skipUnless((COMPILER / 'bin').is_dir(), 'Blackfin compiler required')
    def test_compiled_module_cannot_export_global_state_or_escape_namespace(self):
        from tooling.native import compile_cxx, compiler_paths
        cxx = compiler_paths(COMPILER)['cxx']
        assembler = cxx.with_name('bfin-elf-as' + cxx.suffix)
        for name, code, error in [
                ('good', 'int level() { return kLevel; }', None),
                ('mutable', 'int level() { static int n; return ++n; }', 'mutable module'),
                ('foreign', 'extern "C" int shared() { return 1; }', 'outside module namespace')]:
            with self.subTest(name=name):
                module = self.machine(name).modules[0]
                source = module.directory / 'osc.cpp'
                source.write_text(source.read_text().replace('int level() { return kLevel; }', code))
                module, = modules.read(self.root / name, [self.declaration], ())
                obj = self.root / (name + '.o')
                compile_cxx(cxx, assembler, source, obj, ['sdk/include'], [module.define])
                if error:
                    with self.assertRaisesRegex(ValueError, error):
                        modules.check_object(obj.read_bytes(), module.namespace)
                else:
                    modules.check_object(obj.read_bytes(), module.namespace)

    def test_writable_storage_rejected_including_zero_initialized_state(self):
        for kind in (1, 8):
            with patch.object(modules, 'elf_sections', return_value=[(0, (0, kind, 3, 0, 0, 4, 0, 0, 4, 0))]):
                with self.assertRaisesRegex(ValueError, 'mutable module'):
                    modules.check_object(b'', 'pulse')
