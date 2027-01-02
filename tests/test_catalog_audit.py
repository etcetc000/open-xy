"""tools/catalog_audit.py: what machines declare and use, read from their folders."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest

from tooling.pipeline import ROOT

sys.path.insert(0, str(ROOT / 'tools'))
import catalog_audit  # noqa: E402

FIXTURES = ROOT / 'tests/fixtures/machines'


class CatalogAudit(unittest.TestCase):
    def test_fixture_machines_report_what_they_declare_and_use(self):
        records = {r['id']: r for r in catalog_audit.audit({'fixtures': FIXTURES})}
        self.assertIn('resources.busShift', records['probefxpage']['features'])
        self.assertIn('resources.modelEdit', records['probekit25']['features'])
        self.assertIn('callback.edit_model_parameter', records['probekit25']['features'])
        self.assertIn('resources.romFloat', records['probefloat']['features'])
        self.assertNotIn('resources.romFloat', records['probesynth']['features'])
        self.assertTrue(all(not r['errors'] for r in records.values()))

    def test_controller_reports_aux_services_without_inheriting_instrument_features(self):
        from v2_fixtures import port
        with tempfile.TemporaryDirectory() as folder:
            controller = port(Path(folder).resolve(), 'probeaux')
            record = catalog_audit.machine_record(controller.root, 'fixtures')
            self.assertEqual(record['kind'], 'controller')
            self.assertIn('trackControl.writes', record['features'])
            self.assertNotIn('resources.display', record['features'])

    def test_a_collection_file_names_its_machines_relative_to_itself(self):
        with tempfile.TemporaryDirectory(prefix='audit-') as folder:
            collection = Path(folder) / 'collection.json'
            collection.write_text(json.dumps({'schema': 1, 'machines': [
                {'path': str(FIXTURES / 'probesynth')}, {'path': str(FIXTURES / 'probefx')}]}), encoding='utf-8')
            out = Path(folder) / 'out'
            with contextlib.redirect_stdout(io.StringIO()):
                catalog_audit.main(['--population', f'public={collection}', '--out', str(out)])
            records = json.loads((out / 'audit.json').read_text(encoding='utf-8'))
            self.assertEqual(sorted(r['id'] for r in records), ['probefx', 'probesynth'])
            self.assertIn('| `machine.dryParameter` | 1 (probefx) | 1 |', (out / 'features.md').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
