"""The dev_tools build capability (docs/dev-tools.md): a developer's requests over USB MIDI. Off unless an extension
names it, in no published kit, its one hook site, and its answers on the host with stock doubles."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest

from tooling import browser_kit, extensions, native
from tooling.extensions import extension_at
from tooling.firmware import active_services, branch_instruction, decode_branch, patch_active
from tooling.pipeline import ROOT, config, document
from test_extension_runtime import PLATFORM, build_and_run, map_stock
from test_sample_services import HOST_CXX

NAME = 'dev_tools'
SITE, DISPATCHER = 0x8d577530, 0x8d5aeb58


class Machines(list):
    def __init__(self, *extensions_):
        super().__init__()
        self.extensions = extensions_


def edits(profile):
    return [p for p in profile['patches'] if NAME in (p.get('service'), p.get('symbol'), *p.get('symbols', {}))]


class OffUnlessAsked(unittest.TestCase):
    def test_it_has_a_service_unit_and_site_of_its_own(self):
        profile = config()
        self.assertEqual(document(ROOT / 'profiles/extensions.json')['capabilities'][NAME],
                         {'build': True, 'development': True})
        self.assertEqual([s for s, users in profile['services'].items() if NAME in users], [NAME])
        self.assertEqual(profile['services'][NAME], [NAME])
        self.assertEqual([u for u, s in native.UNIT_SERVICES.items() if s == NAME], [NAME])
        patch, = edits(profile)
        self.assertEqual((patch['kind'], int(patch['address'], 16), patch['length'], patch['call'], patch['service']),
                         ('hook', SITE, 4, True, NAME))
        # Stock's CALL of the common dispatcher, which the hook repeats for every other type.
        self.assertEqual(decode_branch(SITE, bytes.fromhex(patch['before'])), (DISPATCHER, True))
        self.assertEqual(branch_instruction(SITE, DISPATCHER, True).hex(), patch['before'])

    def test_no_other_build_links_it_or_changes_its_site(self):
        profile = config()
        patch, = edits(profile)
        probe = extension_at(ROOT / 'tests/fixtures/extension_probe')
        for selection in (Machines(), Machines(probe), Machines(extension_at(ROOT / 'extensions/cpu')),
                          Machines(probe, extension_at(ROOT / 'extensions/cpu'))):
            with self.subTest(extensions=[e.id for e in selection.extensions]):
                services = active_services(profile, native.service_users(selection))
                self.assertNotIn(NAME, services)
                self.assertFalse(any(patch_active(patch, services, profiling) for profiling in (False, True)))
                self.assertNotIn(NAME, [step for _n, _m, step in native.plan(selection)])

    def test_the_extension_adds_its_unit_and_nothing_else(self):
        profile = config()
        dev, probe = extension_at(ROOT / 'extensions/dev'), extension_at(ROOT / 'tests/fixtures/extension_probe')
        self.assertEqual((dev.capabilities, dev.linked), ((NAME,), False))
        for others in ((), (probe,)):
            without, with_it = Machines(*others), Machines(*others, dev)
            services = active_services(profile, native.service_users(with_it))
            self.assertEqual(services - active_services(profile, native.service_users(without)), {NAME})
            self.assertTrue(all(patch_active(p, services) for p in edits(profile)))
            steps = [step for _n, _m, step in native.plan(with_it)]
            self.assertEqual(steps.count(NAME), 1)
            self.assertEqual([s for s in steps if s != NAME], [step for _n, _m, step in native.plan(without)])

    def test_no_published_kit_holds_it(self):
        self.assertEqual(extensions.development_capabilities(), (NAME, 'multi_lfo'))
        with tempfile.TemporaryDirectory() as folder:
            data = document(ROOT / 'extensions/dev/extension.json')
            (Path(folder) / 'extension.json').write_text(json.dumps(dict(data, id='mine')), encoding='utf-8')
            for e in (extension_at(ROOT / 'extensions/dev'), extension_at(folder)):
                with self.assertRaisesRegex(ValueError, 'no developer capability.*: dev_tools'):
                    browser_kit.extension_origins([e], personal=False)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class Requests(unittest.TestCase):
    def test_every_request_and_what_stock_still_gets(self):
        with tempfile.TemporaryDirectory(prefix='dev-tools-') as name:
            folder, runtime = Path(name) / 'extension', Path(name) / 'runtime'
            folder.mkdir()
            runtime.mkdir()
            map_stock(runtime)
            shutil.copy(PLATFORM / 'extension/DevTools.cpp', folder)
            build_and_run(self, ROOT / 'tests/fixtures/dev_tools.cpp', folder)


if __name__ == '__main__':
    unittest.main()
