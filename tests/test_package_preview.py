"""Browser preview files beside loadable packages (tooling/package_preview.py)."""
import dataclasses
import json
import os
import shutil
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tooling import browser_kit, package_preview
from tooling.formats import sha
from tooling.loadable import container, verifier
from tooling.machines import machine_at
from tooling.pipeline import ROOT, config, resolve_toolchain
from test_divide import blackfin_compiler

FIXTURES = ROOT / 'tests/fixtures/machines'


class PackagePreviewFile(unittest.TestCase):
    @unittest.skipUnless(shutil.which('clang++'), 'Clang++ with wasm32/wasm-ld required')
    def test_the_preview_file_holds_what_the_kit_gives_a_linked_machine(self):
        # A synth, one with a Shift row and a drum kit: each file's preview, artwork and layout are the kit entry's.
        for name in ('probesynth', 'probeshift', 'probekit23'):
            with self.subTest(machine=name), tempfile.TemporaryDirectory() as folder:
                m = machine_at(FIXTURES / name)
                entry = browser_kit.machine_entry(m, config(), {}, Path(folder) / 'kit', 'clang++')
                data = package_preview.document(m, Path(folder) / 'file', 'clang++')
                # Packaging marks its machines as kept in files (native.package_machines): the same preview.
                filed = dataclasses.replace(m, loadable=1)
                self.assertEqual(package_preview.document(filed, Path(folder) / 'loaded', 'clang++'), data)
                record = json.loads(data)
                self.assertEqual((record['schema'], record['schema_version'], record['id']),
                                 (package_preview.SCHEMA, 1, m.id))
                self.assertEqual(record['preview'], entry['preview'])
                self.assertTrue(record['preview']['wasm'])
                for key in ('artwork', 'positions', 'pages'):
                    self.assertEqual(record[key], entry[key], key)
                self.assertEqual(record.get('fullCanvas'), entry.get('fullCanvas'))
                self.assertEqual(record.get('grayscaleArtwork'), None if m.grayscale_include else entry.get('grayscaleArtwork'))
                self.assertEqual(record.get('grayscaleCode'), entry.get('grayscaleCode'))
                fields = package_preview.row_fields(m, data)
                self.assertEqual(fields['controls'], entry['controls'])
                self.assertEqual(fields['preview'], dict(file=m.id + '.preview.json', bytes=len(data), sha256=sha(data)))
                self.assertEqual(fields.get('icon'), entry.get('icon'))

    def test_preview_uses_the_directory_returned_by_the_build(self):
        # Simulate a build below the macOS temporary folder alias without
        # requiring permission to create symlinks on Windows.
        m = machine_at(FIXTURES / 'probesynth')
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            (root / 'engine.wasm').write_bytes(b'wasm')
            with mock.patch.object(browser_kit.preview, 'build', return_value=root), \
                    mock.patch.object(browser_kit.preview, 'preview_bundle') as authenticate:
                built = browser_kit.machine_preview(m, root / 'alias', 'clang++')
            authenticate.assert_called_once_with(root, require_reference=True)
            self.assertEqual(built['sha256'], sha(b'wasm'))

    def test_a_grayscale_design_the_file_leaves_out_is_not_named_by_its_sha256(self):
        built = dict(wasm='AA==', sha256='1' * 64, graphics=dict(asset_sha256='2' * 64, grayscale_sha256='3' * 64))
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(browser_kit, 'machine_preview', return_value=built):
            record = json.loads(package_preview.document(machine_at(FIXTURES / 'probesynth'), folder, 'clang++'))
        self.assertNotIn('grayscaleArtwork', record)
        self.assertEqual(record['preview']['graphics'], dict(asset_sha256='2' * 64))
        self.assertIn('grayscale_sha256', built['graphics'])

    def test_a_machine_on_a_stock_page_has_none(self):
        m = machine_at(FIXTURES / 'probefx')
        self.assertEqual(m.display, 'stock')
        with tempfile.TemporaryDirectory() as folder:
            self.assertIsNone(package_preview.document(m, folder, 'no-such-compiler'))
            # Its controls are still listed.
            self.assertEqual(package_preview.row_fields(m, None),
                             dict(controls=[p['label'] for p in m.definition['parameters']]))
        self.assertEqual(package_preview.why_none(m), 'on a stock page')


def failing_compiler(folder):
    """A preview compiler that fails as a subprocess (its `--version` exits 1): preview.build raises CalledProcessError."""
    path = Path(folder) / ('fail.cmd' if os.name == 'nt' else 'fail')
    path.write_text('@exit /b 1\r\n' if os.name == 'nt' else '#!/bin/sh\nexit 1\n', encoding='utf-8')
    path.chmod(path.stat().st_mode | stat.S_IEXEC)
    return str(path)


class FailedPreviewBuild(unittest.TestCase):
    def test_a_compiler_failing_as_a_subprocess_raises_what_packaging_catches(self):
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaises(subprocess.SubprocessError):
                package_preview.document(machine_at(FIXTURES / 'probesynth'), Path(folder) / 'work', failing_compiler(folder))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_packaging_lists_a_machine_whose_preview_fails_to_build_without_one(self):
        from tooling import native
        m = machine_at(FIXTURES / 'probesynth')
        with tempfile.TemporaryDirectory() as folder:
            no_preview = {}
            index = native.package_machines(Path(folder) / 'out', *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]),
                                            [m], preview_cxx=failing_compiler(folder), no_preview=no_preview)
            row, = index['packages']
            self.assertNotIn('preview', row)
            self.assertEqual(row['controls'], [p['label'] for p in m.definition['parameters']])
            self.assertEqual(list(no_preview), ['probesynth'])
            self.assertEqual(sorted(p.name for p in (Path(folder) / 'out').iterdir()), ['index.json', 'probesynth.xymod'])


class GrayscaleFile(unittest.TestCase):
    @unittest.skipUnless(blackfin_compiler() and shutil.which('clang++'), 'Needs the Blackfin compiler and Clang++ with wasm32')
    def test_a_design_with_its_own_display_code_gets_a_file_and_a_preview_of_its_own(self):
        from test_grayscale_headers import scaffold
        from tooling import native
        tools = resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1])
        with tempfile.TemporaryDirectory() as temp:
            temp = Path(temp).resolve()
            scaffold(temp / 'design')
            scaffold(temp / 'art/machine', include=False)
            out = temp / 'out'
            row, = native.package_machines(out, *tools, [machine_at(temp / 'design')], preview_cxx='clang++', places=True)['packages']
            grey = row['grayscale']
            self.assertEqual((grey['file'], grey['preview']['file']), ('grayprobe.grayscale.xymod', 'grayprobe.grayscale.preview.json'))
            self.assertEqual(sorted(p.name for p in out.iterdir()), sorted(
                ['index.json', 'grayprobe.places.json', 'grayprobe.grayscale.places.json', *package_preview.listed_files(row)]))
            own, design = ((out / name).read_bytes() for name in (row['file'], grey['file']))
            self.assertIn(b'#ff0000', own)
            self.assertNotIn(b'#ff0000', design)
            self.assertIn(b'#bbbbbb', design)
            # Its display code is the design's: another row, so other code or data in its GUI part.
            parts = [dict(container.section_bytes(data)) for data in (own, design)]
            self.assertNotEqual(parts[0][b'GUIP'], parts[1][b'GUIP'])
            self.assertEqual(parts[0][b'AUDP'], parts[1][b'AUDP'])
            # Its preview file is the design's, plain: that artwork and the module of that code.
            shown, record = (json.loads((out / listing['file']).read_bytes()) for listing in (row['preview'], grey['preview']))
            self.assertTrue(shown['grayscaleCode'])
            self.assertIn('#bbbbbb', record['artwork'])
            self.assertNotIn('grayscaleCode', record)
            self.assertNotEqual(shown['preview']['sha256'], record['preview']['sha256'])
            verifier.verify_package_index(out)
            # Previews added to a copy carry both files.
            index, left = package_preview.add_previews(out, temp / 'again', {'grayprobe': machine_at(temp / 'design')}, 'clang++')
            self.assertEqual((left, index['packages'][0]['grayscale']['preview']), ({}, grey['preview']))
            # One preview failing lists neither, in both ways to make them: the page never shows another screen than it installs.
            failing = mock.patch.object(package_preview, 'write_grayscale', side_effect=ValueError('no module'))
            with failing:
                index, left = package_preview.add_previews(out, temp / 'half', {'grayprobe': machine_at(temp / 'design')}, 'clang++')
                missing = {}
                packed = native.package_machines(temp / 'packed', *tools, [machine_at(temp / 'design')], preview_cxx='clang++',
                                                 no_preview=missing)
            self.assertEqual((left, missing), ({'grayprobe': 'no module'},) * 2)
            for made, folder in ((index, temp / 'half'), (packed, temp / 'packed')):
                self.assertNotIn('preview', made['packages'][0])
                self.assertNotIn('preview', made['packages'][0]['grayscale'])
                self.assertEqual(list(folder.glob('*.preview.json')), [])
            # A design of artwork alone needs no file: the page makes it from the machine's own.
            row, = native.package_machines(temp / 'plain', *tools, [machine_at(temp / 'art/machine')])['packages']
            self.assertNotIn('grayscale', row)


def write_index(folder, rows):
    (folder / 'index.json').write_text(json.dumps(dict(packages=rows)), encoding='utf-8')


class PreviewListing(unittest.TestCase):
    def test_the_index_check_holds_each_listed_preview_to_its_file(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            data = json.dumps(dict(schema=package_preview.SCHEMA, schema_version=1, id='gem', artwork='<g/>')).encode()
            (folder / 'gem.preview.json').write_bytes(data)
            row = dict(id='gem', controls=['A'], preview=dict(file='gem.preview.json', bytes=len(data), sha256=sha(data)))
            verifier.verify_preview(folder, row)
            verifier.verify_preview(folder, dict(id='gem'))  # an index without previews, as before
            for broken, message in ((dict(row, preview=dict(row['preview'], bytes=len(data) + 1)), 'does not match'),
                                    (dict(row, preview=dict(row['preview'], file='other.preview.json')), 'invalid preview'),
                                    (dict(row, id='other', preview=dict(row['preview'], file='other.preview.json')),
                                     'Missing preview file'),
                                    (dict(row, controls=[1]), 'invalid controls')):
                with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                    verifier.verify_preview(folder, broken)

    def test_previews_are_added_to_a_copy_and_a_failed_one_leaves_its_package_listed_without(self):
        synth, kit, fx = (machine_at(FIXTURES / name) for name in ('probesynth', 'probekit23', 'probefx'))
        rows = [dict(id=m.id, kind=m.kind, file=m.id + '.xymod') for m in (synth, kit, fx)] + \
            [dict(id='lost', kind='synth', file='lost.xymod'), dict(id='ext', kind='extension', file='ext.xymod')]

        def document(m, work, cxx):
            if m.id == 'probekit23':
                raise ValueError('Clang++ with wasm32/wasm-ld is required')
            if m.display == 'stock':
                return None
            return json.dumps(dict(schema=package_preview.SCHEMA, schema_version=1, id=m.id, artwork='<g/>')).encode()

        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / 'packages', Path(temp) / 'out'
            source.mkdir()
            for row in rows:
                (source / row['file']).write_bytes(b'x')
            write_index(source, rows)
            verify = lambda folder: (json.loads((Path(folder) / 'index.json').read_text(encoding='utf-8')), [])
            with mock.patch.object(verifier, 'verify_package_index', side_effect=verify), \
                    mock.patch.object(package_preview, 'document', side_effect=document):
                index, left = package_preview.add_previews(source, out, {m.id: m for m in (synth, kit, fx)}, 'clang++')
            listed = {row['id']: row for row in index['packages']}
            self.assertEqual(listed['probesynth']['preview']['file'], 'probesynth.preview.json')
            self.assertTrue((out / 'probesynth.preview.json').is_file())
            self.assertEqual(listed['probesynth']['controls'], [p['label'] for p in synth.definition['parameters']])
            self.assertNotIn('preview', listed['probekit23'])
            self.assertEqual(listed['probekit23']['controls'], [p['label'] for p in kit.definition['parameters']])
            self.assertEqual(left, {'probekit23': 'Clang++ with wasm32/wasm-ld is required', 'probefx': 'on a stock page',
                                    'lost': 'its release is not at hand', 'ext': 'an extension'})
            self.assertEqual(sorted(p.name for p in out.glob('*.xymod')), sorted(row['file'] for row in rows))
            self.assertEqual(json.loads((out / 'index.json').read_text(encoding='utf-8')), index)
            # The source folder is left as it was.
            self.assertEqual(json.loads((source / 'index.json').read_text(encoding='utf-8'))['packages'], rows)


if __name__ == '__main__':
    unittest.main()
