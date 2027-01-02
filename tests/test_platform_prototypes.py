"""Local prototypes compile as DEV firmware and never grant control over verification."""
import difflib
import json
from pathlib import Path
import sys
import tempfile
import unittest

from test_service_links import TOOLS, run
from tooling import extensions, hook_points, local_platform as local, native, startup_label
from tooling.formats import header, sha
from tooling.machines import machine_at
from tooling.machines.versions import V2_VERSION
from tooling.pipeline import ROOT
from v2_fixtures import port


def save(path, data):
    path.write_text(json.dumps(data), encoding='utf-8')


class Prototypes(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name).resolve()
        self.root = port(self.folder, 'probefloat').root
        self.entries = [{'path': str(self.root)}]
        manifest = self.root / 'machine.json'
        save(manifest, dict(json.loads(manifest.read_bytes()), platformExtensions=['platform/demo']))
        self.demo = self.root / 'platform/demo'
        headers = self.demo / 'include/opxy/experimental/demo'
        headers.mkdir(parents=True)
        (headers / 'api.hpp').write_text('#pragma once\nconstexpr int demo = 3;\n')
        display = self.root / 'display.cpp'
        display.write_text('#include <opxy/experimental/demo/api.hpp>\nstatic_assert(demo == 3);\n' +
                           display.read_text(encoding='utf-8'), encoding='utf-8')
        (self.demo / 'events.cpp').write_text(
            '#include <opxy/extension.hpp>\n'
            'void on_note(const opxy::extensions::Context&, const opxy::extensions::LiveNote&) {}\n')
        (self.demo / 'service.cpp').write_text('#include <opxy/experimental/demo/api.hpp>\nstatic_assert(demo == 3);\n')
        self.record = dict(schema=1, status='prototype', id='demo', profile='opxy-1.2.1',
                           sdk=dict(version='.'.join(map(str, V2_VERSION))),
                           headers='include', units=[dict(source='service.cpp', role='audio'),
                                                    dict(source='events.cpp', role='hook')],
                           hooks=[dict(site='player.note_on', to='on_note')])
        self.file = self.demo / 'platform-extension.json'
        save(self.file, self.record)

    def patch(self, name, prefix='// staged\n'):
        data = (ROOT / name).read_bytes()
        lines = data.decode().splitlines(True)
        diff = difflib.unified_diff(lines, [prefix, *lines], 'a/' + name, 'b/' + name)
        (self.demo / 'test.diff').write_bytes(''.join(diff).encode())
        self.record['patches'] = [dict(file='test.diff', baseline={name: sha(data)})]
        save(self.file, self.record)
        return data

    def test_default_refusal_and_cleanup(self):
        with self.assertRaisesRegex(ValueError, local.FLAG):
            machine_at(self.root)
        with self.assertRaisesRegex(ValueError, local.FLAG):
            native.configuration(self.entries)
        with local.session(self.entries, True) as stage:
            self.assertEqual(machine_at(self.root).sdk, V2_VERSION[:2])
            self.assertEqual(startup_label.label('1.2.3'), b'DEV 1.2.3-1.2.1\0')
            self.assertEqual(local.headers(self.folder), [])
            self.assertEqual(local.headers(self.root), [self.demo / 'include'])
            self.assertEqual(local.evidence()['platformExtensions'][0]['files']['events.cpp'],
                             sha((self.demo / 'events.cpp').read_bytes()))
        self.assertFalse(stage.root.exists())
        self.assertTrue(startup_label.label('1.2.3').startswith(b'OPEN '))
        with self.assertRaisesRegex(ValueError, local.FLAG):
            machine_at(self.root)

    def test_machine_adapter_reads_staged_headers(self):
        name = 'sdk/platform/opxy-1.2.1/display/ScreenDrawing.hpp'
        original = self.patch(name)
        with local.session(self.entries, True) as stage:
            m = machine_at(self.root)
            native.adapter_source(self.folder, m, 'display', False, ())
            source = native.adapter_source(self.folder, m, 'screen', False, ())
            include, = [line.split('"')[1] for line in source.read_text(encoding='utf-8').splitlines()
                        if line.startswith('#include "') and line.endswith('/ScreenDrawing.hpp"')]
            self.assertEqual((source.parent / include).resolve(), stage.root / name)
            if TOOLS.is_dir():
                gcc = native.compiler_paths(TOOLS.parent)
                inputs = {Path(p) for p in native.machine_unit_reads(gcc, m, str(source), False)}
                self.assertIn(stage.root / name, inputs)
                self.assertNotIn(ROOT / name, inputs)
        self.assertEqual((ROOT / name).read_bytes(), original)

    def test_distribution_paths_refuse_even_a_prebuilt_prototype(self):
        from tooling import browser_kit, site_bundle
        marker = {'platformExtensions': ['platform/demo']}
        save(self.folder / 'manifest.json', marker)
        with self.assertRaisesRegex(ValueError, 'browser builder'):
            browser_kit.export(self.folder, None, None, stock_catalog=b'')
        for combined in (dict(machines=[], **marker), dict(machines=[marker]), dict(machines=[], extensions=[marker])):
            with self.assertRaisesRegex(ValueError, 'site bundle'):
                site_bundle.carve(dict(machines=[]), combined)

    def test_protected_and_stale(self):
        name = 'tooling/firmware.py'
        original = self.patch(name, 'raise RuntimeError()\n')
        with self.assertRaisesRegex(ValueError, 'Protected SDK input'):
            with local.session(self.entries, True):
                self.fail()
        self.assertEqual((ROOT / name).read_bytes(), original)
        for name in ['sdk/protected.json', 'profiles/opxy-1.2.1.json', 'sdk/platform/opxy-1.2.1/runtime/startup.cpp',
                     'sdk/platform/opxy-1.2.1/../runtime/startup.cpp',
                     'sdk/platform/opxy-1.2.1/display/Registration.cpp',
                     'sdk/platform/opxy-1.2.1/display/registration.hpp',
                     'sdk/platform/opxy-1.2.1/runtime/Registration.hpp']:
            with self.assertRaises(ValueError):
                local.validate_target(name)
        name = 'sdk/platform/opxy-1.2.1/extension/ExtensionStock.cpp'
        data = self.patch(name)
        with local.session(self.entries, True) as stage:
            self.assertEqual((stage.root / name).read_bytes(), b'// staged\n' + data)
            self.assertEqual((ROOT / name).read_bytes(), data)
            (stage.root / name).write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'Staged SDK'):
                stage.verify()
        self.record['patches'][0]['baseline'][name] = '0' * 64
        save(self.file, self.record)
        with self.assertRaisesRegex(ValueError, 'rebase'):
            with local.session(self.entries, True):
                self.fail()

    def test_untrusted_manifest(self):
        for extra in [dict(stock_sha256='0' * 64), dict(requires=['missing']), dict(requires=['demo']),
                      dict(headers='../'), dict(hooks=[dict(site='unknown', to='callback')]),
                      dict(units=[dict(source='../events.cpp', role='audio')]), dict(sdk=dict(version='1.0.0'))]:
            save(self.file, {**self.record, **extra})
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                with local.session(self.entries, True):
                    self.fail()

    def test_synthetic_hook_validation(self):
        # Synthetic loader records only. No device firmware needed for the negative cases.
        stock = header(0x5004, 0, 0, 36) + header(4, 0x4000, 4, 0) + b'test' + header(0x8004, 0, 0, 0)
        profile = dict(stock_sha256=sha(stock), stock_bytes=len(stock), module_base=0x8000, reserved_bytes=1024)
        hook = dict(at='0x00004000', kind='call', to='demo', expect=b'test'.hex(), reason='fixture')
        checked = local.raw_hook(hook, stock, profile)
        self.assertEqual(checked['before'], hook['expect'])
        for change in [dict(expect='00000000'), dict(at=f'0x{local.PROTECTED[0][0]:08x}'),
                       dict(at='0x00008000'), dict(at='0x00000000'), dict(after='00000000')]:
            with self.assertRaises(ValueError):
                local.raw_hook({**hook, **change}, stock, profile)
        with self.assertRaisesRegex(ValueError, 'authenticated'):
            local.raw_hook(hook, stock + b'changed', profile)
        with local.session(self.entries, True) as stage:
            stage.stock = stock
            stage.items[0].redirects.append(hook)
            with self.assertRaisesRegex(ValueError, 'Overlapping'):
                stage.profile(dict(profile, patches=[checked]))

    def test_named_extension(self):
        self.named_extension()

    def named_extension(self):
        root = self.folder / 'named'
        root.mkdir()
        pair = dict(site='player.note_off', to='released')
        save(root / 'extension.json', dict(id='observer', name='Observer', description='Fixture', claims=[], actions=[],
                                           hooks=[pair]))
        (root / 'extension.cpp').write_text('#include <opxy/extension.hpp>\nnamespace opxy::extensions::observer {\n'
            'constexpr Hooks hooks{};\nvoid released(const Context&, const NoteOff&) {}\n}\n')
        e = extensions.extension_at(root)
        src = extensions.generate_extension(self.folder, e).read_text()
        self.assertIn('with_selected_note_off', src)
        self.assertIn('OnSelectedNoteOff', src)
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            hook_points.subscriptions([pair, pair])
        self.assertEqual(len(hook_points.sites()['player.note_on']['dispatchers']), 2)
        return root

    @unittest.skipUnless(TOOLS.is_dir(), 'Blackfin toolchain required')
    def test_compile(self):
        self.patch('sdk/platform/opxy-1.2.1/extension/ExtensionStock.cpp')
        out = self.folder / 'out'
        result = run([sys.executable, 'sdk.py', 'compile', '--toolchain', TOOLS, '--compiler', TOOLS.parent,
                      '--machine', self.root, '--extension', self.named_extension(), local.FLAG,
                      '--profiling', 'off', '--out', out])
        self.assertEqual(result.returncode, 0, result.stderr[-2400:])
        report = json.loads((out / 'compile-report.json').read_bytes())
        self.assertEqual(report['platformExtensions'][0]['id'], 'demo')
        self.assertIn('sdk/prototype_demo_0.o', report['objects'])
        self.assertIn(b'DEV ', (out / 'module.elf').read_bytes())
