"""The independent release checker honors selected extension services and settings."""
import json
import multiprocessing
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from types import SimpleNamespace
import tempfile
import unittest
import zipfile
from unittest.mock import patch

from tooling.pipeline import config
from tools import check_browser_firmware as release


def _divide(context, result):
    """A check for the pool test: fails on 0."""
    if result == 0:
        raise ValueError('check failed')


def _seed_worker():
    release._worker['context'] = 2


class BrowserFirmware(unittest.TestCase):
    def test_selection_checks_run_in_spawned_workers_and_stop_at_a_failure(self):
        # Spawn, as on Windows and macOS: the worker imports the check by name and gets its context from its own start.
        with ProcessPoolExecutor(2, mp_context=multiprocessing.get_context('spawn'), initializer=_seed_worker) as pool:
            release.each(pool, _divide, None, [1, 2, 4])
            with self.assertRaisesRegex(ValueError, 'check failed'):
                release.each(pool, _divide, None, [1, 0, *[1] * 50])
        release.each(None, _divide, 2, [1])
        with self.assertRaisesRegex(ValueError, 'check failed'):
            release.each(None, _divide, 2, [0])

    def test_drumline_services_apply_only_when_its_extension_is_selected(self):
        kit = {'profile': config(), 'machines': [{'id': 'synth', 'kind': 'synth'}],
               'extensions': [{'id': 'drumline_page', 'drumline_page': {'label': 'Drumline'}}]}
        result = {'selected': ['synth'], 'extensions': []}
        self.assertEqual(release.selection_services(kit, result), set())
        result['extensions'] = ['drumline_page']
        self.assertEqual(release.selection_services(kit, result),
                         {'extensions', 'control_keys', 'samples', 'drums', 'octaves', 'mixer', 'drum_sends', 'track_call', 'drum_locks',
                          'drumline'})
        self.assertEqual(release.selection_settings(kit, result), {})

    def test_a_sample_studio_extension_adds_its_services(self):
        # As the builder adds kind sampleStudio for a chosen Sample Studio extension (core.mjs linkKit).
        kit = {'profile': config(), 'machines': [{'id': 'sampler', 'kind': 'sample'}],
               'extensions': [{'id': 'studio', 'sample_studio': {'asset': 'sample_studio.svg'}}]}
        result = {'selected': ['sampler'], 'extensions': []}
        without = release.selection_services(kit, result)
        result['extensions'] = ['studio']
        services = release.selection_services(kit, result)
        self.assertNotIn('sample_studio', without)
        self.assertTrue({'sample_studio', 'extensions'} <= services)

    def test_a_sample_studio_extension_page_artwork_must_be_in_the_selection_zip(self):
        with tempfile.TemporaryDirectory() as temp:
            root, prefix = Path(temp, 'studio'), Path(temp, 'reference/selection')
            art = b'<svg xmlns="http://www.w3.org/2000/svg"/>'
            name = 'content/display/sample_studio.svg'
            (root).mkdir(parents=True)
            (root / 'sample_studio.svg').write_bytes(art)
            (prefix / 'content/display').mkdir(parents=True)
            (prefix / name).write_bytes(art)
            sources = {'studio': SimpleNamespace(root=root, master_filter=None, sample_studio={'label': 'Studio'})}
            self.assertEqual(release.extension_files(prefix, [], sources), {})
            files = release.extension_files(prefix, ['studio'], sources)
            self.assertEqual(files, {name: art})
            expected = {'os.ldr': b'ldr', **files}
            with zipfile.ZipFile(prefix.with_suffix('.zip'), 'w') as archive:
                archive.writestr('os.ldr', b'ldr')
            with self.assertRaisesRegex(Exception, r"missing \['content/display/sample_studio.svg'\]"):
                release.check_zip(prefix, expected)
            with zipfile.ZipFile(prefix.with_suffix('.zip'), 'a') as archive:
                archive.writestr(name, art)
            release.check_zip(prefix, expected)
            (prefix / name).write_bytes(art + b' ')
            with self.assertRaisesRegex(Exception, 'Sample Studio artwork differs'):
                release.extension_files(prefix, ['studio'], sources)

    def test_expanded_firmware_uses_selected_extension_settings_in_both_modes(self):
        kit = {'profile': config(), 'machines': [], 'extensions': [
            {'id': 'chosen', 'linked': False, 'settings': {'release_floor': {'value': 12}}},
            {'id': 'unused', 'linked': False, 'settings': {'release_floor': {'value': 24}}}]}
        result = {'name': 'selection', 'selected': [], 'extensions': ['chosen']}
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            reference = directory / 'reference'
            reference.mkdir()
            (reference / 'selections-expanded.json').write_text(json.dumps([result]))
            (reference / 'hot-code-refusals.json').write_text('[]')
            for suffix in ('.ldr', '.profiling-off.ldr'):
                (reference / ('selection' + suffix)).write_bytes(b'fixture')
            with patch.object(release, 'check_module', return_value=(b'module', {})), \
                    patch.object(release, 'check_numbers'), \
                    patch.object(release, 'source_selection_services', return_value=set()), \
                    patch.object(release, 'assembled', return_value=(b'fixture', {})) as assembled:
                self.assertEqual(release.check_expanded(directory, kit, b'stock', b'label', {}, {}), 1)
            self.assertEqual([(call.args[5], call.args[6]) for call in assembled.call_args_list],
                             [(True, {'release_floor': 12}), (False, {'release_floor': 12})])

    def test_a_hot_code_refusal_must_be_python_s_too(self):
        # A selection the builder's hot_code step refused (check_browser_firmware.mjs lists it) passes only when
        # Python's own step refuses it too; at hot_code 0 the step leaves the image as it is.
        kit = {'profile': config(), 'machines': [], 'hotCode': {'regions': []}, 'extensions': [
            {'id': 'cpu', 'linked': False, 'settings': {'hot_code': {'value': 1}}}]}
        result = {'name': 'selection', 'selected': [], 'extensions': ['cpu']}
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            reference = directory / 'reference'
            reference.mkdir()
            (reference / 'selections-expanded.json').write_text(json.dumps([result]))
            (reference / 'hot-code-refusals.json').write_text(json.dumps([{'name': 'selection', 'reason': 'test'}]))
            with patch.object(release, 'check_module', return_value=(b'module', {})), \
                    patch.object(release, 'check_numbers'), \
                    patch.object(release, 'source_selection_services', return_value=set()), \
                    patch.object(release, 'assembled', return_value=(b'image', {})):
                with patch.object(release.hot_code, 'run', side_effect=ValueError('hot_code: refused')):
                    self.assertEqual(release.check_expanded(directory, kit, b'stock', b'label', {}, {}), 1)
                with patch.object(release.hot_code, 'run', return_value=(b'stepped', {})):
                    with self.assertRaisesRegex(ValueError, 'refused hot_code here and Python did not'):
                        release.check_expanded(directory, kit, b'stock', b'label', {}, {})
        self.assertEqual(release.hot_stepped(kit, b'stock', b'image', Path('x'), config(), {}, set(),
                                             {'hot_code': 0}), b'image')

    def test_release_jobs_are_bounded_and_validated(self):
        self.assertTrue(1 <= release.release_jobs({}) <= 8)
        self.assertEqual(release.release_jobs({'OPXY_RELEASE_JOBS': '3'}), 3)
        self.assertEqual(release.release_jobs({'OPXY_RELEASE_JOBS': '64'}), 8)  # each worker holds the whole kit
        for jobs in ('0', 'two', '-1', '\u00b2', ''):
            with self.assertRaisesRegex(Exception, 'OPXY_RELEASE_JOBS'):
                release.release_jobs({'OPXY_RELEASE_JOBS': jobs})

    def test_a_shared_hook_enters_the_handler_of_its_active_service(self):
        """A hook several services share enters the handler the builder links for the active one
        (tooling.firmware.hook_symbol), not always its default `symbol`: the track call hook of a
        selection with a track stage but no drum sends links only the stage's handler."""
        hook = next(p for p in config()['patches'] if p['kind'] == 'hook' and p.get('service') == 'track_call')
        site = int(hook['address'], 16)
        handlers = {symbol: site + 0x100 * (i + 1) for i, symbol in enumerate(hook['symbols'].values())}
        for service, symbol in hook['symbols'].items():
            with patch.object(release, 'assemble', return_value=b'') as assemble:
                release.assembled(b'stock', b'module', {symbol: {'value': handlers[symbol]}},
                                  {'patches': [hook]}, {hook['service'], service}, True)
            self.assertEqual(assemble.call_args.args[2]['patches'][0]['after'],
                             release.hook_instruction(hook, handlers[symbol]).hex())
        with patch.object(release, 'assemble', return_value=b'') as assemble:
            release.assembled(b'stock', b'module', {s: {'value': v} for s, v in handlers.items()},
                              {'patches': [hook]}, {hook['service'], *hook['symbols']}, True)
        first = next(iter(hook['symbols'].values()))
        self.assertEqual(assemble.call_args.args[2]['patches'][0]['after'],
                         release.hook_instruction(hook, handlers[first]).hex())


if __name__ == '__main__':
    unittest.main()
