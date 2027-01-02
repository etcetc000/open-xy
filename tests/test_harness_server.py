import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

from tooling.formats import sha
from machine_fixtures import fixture
from tooling import preview
from tooling.preview import preview_bundle
FM = fixture('probesynth')
SOURCE = FM.root
source_hashes = lambda: preview.source_hashes(FM)
graphics_metadata = lambda: preview.graphics_metadata(FM)

spec = importlib.util.spec_from_file_location('serve_harness', Path(__file__).resolve().parents[1] / 'tools/serve_harness.py')
server = importlib.util.module_from_spec(spec)
spec.loader.exec_module(server)

class HarnessServerTests(unittest.TestCase):
    def preview_fixture(self, directory):
        module = b'\0asm\x01\0\0\0'
        definition = json.loads((SOURCE / 'definition.json').read_text(encoding='utf-8'))
        manifest = dict(schema=1, kind='cpp-browser-preview', engine=FM.id, root=str(SOURCE),
                        description=FM.description, definition=definition, sample_rate=44100,
                        wasm_sha256=sha(module), sources=source_hashes(), compiler={}, graphics=graphics_metadata())
        (directory / 'engine.wasm').write_bytes(module)
        (directory / 'panel.svg').write_bytes((SOURCE / 'panel.svg.fragment').read_bytes())
        (directory / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
        return manifest

    def test_allowlist_is_available(self):
        for url in server.ALLOWED:
            with self.subTest(url=url):
                self.assertIsNotNone(server.resolve_public_path(url))

    def test_private_and_traversal_paths_are_not_served(self):
        for url in ['/local/inputs/os.ldr', '/.git/config', '/harness/../local/inputs/os.ldr',
                    '/harness/%2e%2e/local/inputs/os.ldr', '/harness/%252e%252e/local/',
                    '/sdk/include/../../profiles/opxy-1.2.1.json',
                    '/harness/..%5clocal%5cinputs%5cos.ldr', '/README.md', '/tools/serve_harness.py']:
            with self.subTest(url=url):
                self.assertIsNone(server.resolve_public_path(url))

    def test_preview_rejects_stale_source_tampering_and_added_paths(self):
        with tempfile.TemporaryDirectory() as temporary:
            # Hosted Windows TEMP can use an 8.3 alias. Supply the canonical
            # fixture path without weakening the server's redirect rejection.
            directory = Path(temporary).resolve()
            manifest = self.preview_fixture(directory)
            self.assertEqual(set(preview_bundle(directory)), {'/preview/manifest.json', '/preview/engine.wasm', '/preview/panel.svg'})
            manifest['sources']['external/probesynth/engine.cpp'] = '0' * 64
            (directory / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'stale'): preview_bundle(directory)
            manifest = self.preview_fixture(directory)
            (directory / 'engine.wasm').write_bytes(b'\0asm\x01\0\0\0changed')
            with self.assertRaisesRegex(ValueError, 'identity'): preview_bundle(directory)
            manifest = self.preview_fixture(directory)
            (directory / 'panel.svg').write_bytes(b'<script/>')
            with self.assertRaisesRegex(ValueError, 'artwork identity'): preview_bundle(directory)
            manifest = self.preview_fixture(directory)
            manifest['files'] = {'/private': '../private.ldr'}
            (directory / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'fields'): preview_bundle(directory)
            # Every machine is a folder of its own: a preview names it by its absolute path.
            for root in (None, 'probesynth'):
                manifest = self.preview_fixture(directory)
                manifest['root'] = root
                (directory / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
                with self.subTest(root=root), self.assertRaisesRegex(ValueError, 'machine folder'):
                    preview_bundle(directory)

    def test_server_exposes_only_verified_snapshot_with_wasm_mime_and_csp(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary).resolve()
            self.preview_fixture(directory)
            bundle = preview_bundle(directory)
            # Snapshot prevents post-start replacement from being exposed.
            (directory / 'engine.wasm').write_bytes(b'changed')
            http = server.PreviewServer(('127.0.0.1', 0), server.Handler)
            http.preview = bundle
            thread = threading.Thread(target=http.serve_forever, daemon=True); thread.start()
            try:
                base = 'http://127.0.0.1:' + str(http.server_port)
                with urlopen(base + '/preview/engine.wasm') as result:
                    self.assertEqual(result.read(), b'\0asm\x01\0\0\0')
                    self.assertEqual(result.headers['Content-Type'], 'application/wasm')
                    self.assertIn("'wasm-unsafe-eval'", result.headers['Content-Security-Policy'])
                    # An affine display draws as a data: SVG image (display.mjs SvgDisplay.svg).
                    self.assertIn("img-src 'self' data:", result.headers['Content-Security-Policy'])
                    self.assertNotIn("'unsafe-eval'", result.headers['Content-Security-Policy'])
                with urlopen(Request(base + '/preview/engine.wasm', method='HEAD')) as result:
                    self.assertEqual(result.read(), b''); self.assertEqual(result.headers['Content-Length'], '8')
                for name in ('/preview/../engine.wasm', '/preview/vectors.json', '/local/inputs/os.ldr'):
                    with self.assertRaises(HTTPError) as error: urlopen(base + name)
                    self.assertEqual(error.exception.code, 404)
                    error.exception.close()
            finally:
                http.shutdown(); http.server_close(); thread.join(timeout=5)

    def test_stale_preview_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary).resolve()
            manifest = self.preview_fixture(directory)
            self.assertEqual(len(preview_bundle(directory, require_reference=True)), 3)
            manifest['sources']['external/probesynth/engine.cpp'] = '0' * 64
            (directory / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'stale'):
                preview_bundle(directory)

    def effect_fixture(self, directory, name='probefx'):
        machine = fixture(name)
        module = b'\0asm\x01\0\0\0'
        drawn = 'display' in machine.definition['resources']
        manifest = dict(schema=1, kind='cpp-browser-preview', engine=machine.id, root=str(machine.root),
                        description=machine.description, definition=machine.definition, sample_rate=44100,
                        wasm_sha256=sha(module), sources=preview.source_hashes(machine), compiler={},
                        graphics=preview.graphics_metadata(machine) if drawn else {})
        (directory / 'engine.wasm').write_bytes(module)
        if drawn:
            (directory / 'panel.svg').write_bytes((machine.root / 'panel.svg.fragment').read_bytes())
        (directory / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
        return manifest

    def bundles(self, effect=True, synth=True):
        """Build a synth and an effect preview in fresh folders and return what load_bundles serves."""
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary).resolve()
            (base / 's').mkdir()
            (base / 'e').mkdir()
            self.preview_fixture(base / 's')
            self.effect_fixture(base / 'e')
            return server.load_bundles(base / 's' if synth else None, base / 'e' if effect else None)

    def test_effect_bundle_is_served_under_effect(self):
        loaded = self.bundles()
        self.assertIn('/effect/manifest.json', loaded)
        self.assertIn('/effect/engine.wasm', loaded)
        self.assertIn('/preview/manifest.json', loaded)

    def test_without_effect_nothing_under_effect(self):
        loaded = self.bundles(effect=False)
        self.assertTrue(loaded)
        self.assertFalse([key for key in loaded if key.startswith('/effect/')])
        self.assertEqual(server.load_bundles(None, None), {})

    def test_effect_flag_refuses_a_synth_bundle(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary).resolve()
            self.preview_fixture(directory)
            with self.assertRaisesRegex(ValueError, '--effect'):
                server.load_bundles(None, directory)

    def test_preview_flag_refuses_an_effect_bundle(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary).resolve()
            self.effect_fixture(directory)
            with self.assertRaisesRegex(ValueError, '--preview'):
                server.load_bundles(directory, None)

    def test_effect_with_a_page_is_served_with_its_panel(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary).resolve()
            self.effect_fixture(directory, 'probefxpage')
            self.assertIn('/effect/panel.svg', server.load_bundles(None, directory))

    def serve(self, bundle):
        """Serve a bundle on a free port; returns its base URL and a function that stops it."""
        http = server.PreviewServer(('127.0.0.1', 0), server.Handler)
        http.preview = bundle
        thread = threading.Thread(target=http.serve_forever, daemon=True); thread.start()
        def stop():
            http.shutdown(); http.server_close(); thread.join(timeout=5)
        return 'http://127.0.0.1:' + str(http.server_port), stop

    def test_without_effect_the_effect_manifest_is_no_content(self):
        # The page asks for /effect/manifest.json; without --effect, 204 says there is none,
        # rather than an error the browser logs.
        base, stop = self.serve(self.bundles(effect=False))
        try:
            with urlopen(base + '/effect/manifest.json') as result:
                self.assertEqual(result.status, 204)
                self.assertEqual(result.read(), b'')
            with self.assertRaises(HTTPError) as error: urlopen(base + '/effect/engine.wasm')
            self.assertEqual(error.exception.code, 404)
            error.exception.close()
        finally:
            stop()
        base, stop = self.serve(self.bundles())
        try:
            with urlopen(base + '/effect/manifest.json') as result:
                self.assertEqual(result.status, 200)
                self.assertEqual(json.loads(result.read())['engine'], 'probefx')
        finally:
            stop()

    def test_effect_flag_needs_preview_flag(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = subprocess.run([sys.executable, str(Path(server.__file__)), '--effect', temporary],
                                    capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 2)
        self.assertIn('--effect needs --preview', result.stderr)

    def test_build_hint_names_the_effect_flag_for_an_effect(self):
        self.assertIn('--preview <synth preview> --effect "out"', preview.run_hint(fixture('probefx'), 'out'))
        self.assertEqual(preview.run_hint(fixture('probesynth'), 'out'), 'Run: python tools/serve_harness.py --preview "out"')

if __name__ == '__main__':
    unittest.main()
