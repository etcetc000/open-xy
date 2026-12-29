"""open-xy.send-chain: further send effects kept with a project (ProjectCompanion.cpp)."""
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

import test_sample_services as services
from test_projects import host_writer

SECTION = 'open-xy.send-chain'
KEPT = '0,1,2,3,4,5,0,2147483647'  # the fixture's settings: a negative one is saved as 0
EMPTY = '0,0,0,0,0,0,0,0,0,0'


@unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
class SendChain(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory(prefix='send-chain-')
        cls.addClassCleanup(cls.built.cleanup)
        cls.writer = host_writer(Path(cls.built.name))
        cls.reader = host_writer(Path(cls.built.name), 'project_load.cpp')

    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='send-chain-song-')
        self.addCleanup(temp.cleanup)
        self.song = Path(temp.name) / 'song.xy'

    def save(self, chain=None):
        env = {k: v for k, v in os.environ.items() if k != 'CHAIN'} | ({} if chain is None else {'CHAIN': chain})
        result = subprocess.run([str(self.writer), str(self.song), '1'], capture_output=True, text=True, timeout=30, env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        return json.loads(self.song.with_suffix('.oxy').read_bytes())

    def load(self, document=None, result='1'):
        if document is not None:
            self.song.with_suffix('.oxy').write_text(json.dumps(document), encoding='utf-8')
        done = subprocess.run([str(self.reader), str(self.song), result], capture_output=True, text=True, timeout=30,
                              env=os.environ | {'CHAIN': '1'})
        self.assertEqual(done.returncode, 0, done.stderr)
        lines = done.stdout.split()
        return lines[0] == 'chain:1', lines[1:]

    def test_only_an_extension_with_effects_writes_it(self):
        self.assertNotIn(SECTION, self.save()['sections'])
        self.assertNotIn(SECTION, self.save('')['sections'])
        self.assertEqual(self.load(), (False, [EMPTY] * 4))

    def test_a_machine_keeps_its_id_and_stock_its_number(self):
        document = self.save('0,0,40;1,1,0')  # Ping Pong is 40 where it is saved; 0 is stock's delay
        values = dict(zip('01234567', map(int, KEPT.split(','))))
        self.assertEqual(document['sections'][SECTION], {
            'sends': {'14': {'2': {'machine': 'pingpong', 'values': values}},
                      '15': {'3': {'stock': 0, 'values': values}}}, 'version': 1})
        self.assertEqual(self.load(), (True, [f'1,40,{KEPT}', EMPTY, EMPTY, f'1,0,{KEPT}']))
        # The reader numbers ringmod 36: the ID decides, whatever number the section's build used.
        document['sections'][SECTION]['sends']['14']['2']['machine'] = 'ringmod'
        self.assertEqual(self.load(document)[1][0], f'1,36,{KEPT}')

    def test_every_position_fits_the_fixed_budget(self):
        document = self.save('0,0,40;0,1,40;1,0,40;1,1,40')
        self.assertEqual(self.load(), (True, [f'1,40,{KEPT}'] * 4))
        for send in document['sections'][SECTION]['sends'].values():
            for slot in send.values():
                slot.update(machine='m' * 15, values=dict.fromkeys('01234567', 0x7fffffff))
        self.assertLess(len(json.dumps(document['sections'][SECTION], indent=2)), 2048)
        self.assertLess(len(json.dumps(document['sections'][SECTION])), 1024)

    def test_an_effect_missing_here_leaves_its_position_empty(self):
        for change in ({'machine': 'absent'}, {'machine': 'karplus'}, {'machine': None, 'stock': 36},
                       {'machine': None, 'stock': 63}):
            with self.subTest(change):
                document = self.save('0,0,40;1,0,2')
                slot = document['sections'][SECTION]['sends']['14']['2']
                slot.update(change)
                if slot['machine'] is None:
                    del slot['machine']
                self.assertEqual(self.load(document), (True, [EMPTY, EMPTY, f'1,2,{KEPT}', EMPTY]))

    def test_invalid_foreign_or_unbound_sections_stage_nothing(self):
        good = self.save('0,0,40')
        slot = lambda d: d['sections'][SECTION]['sends']['14']['2']
        changes = {
            'newer': lambda d: d['sections'][SECTION].update(version=2),
            'value': lambda d: slot(d)['values'].update({'0': -1}),
            'large': lambda d: slot(d)['values'].update({'0': 1 << 31}),
            'both': lambda d: slot(d).update(stock=1),
            'neither': lambda d: slot(d).pop('machine'),
            'no values': lambda d: slot(d).pop('values'),
            'array': lambda d: d['sections'][SECTION]['sends'].update({'14': []}),
            'send': lambda d: d['sections'][SECTION]['sends'].update({'3': {}}),
            'position': lambda d: d['sections'][SECTION]['sends']['14'].update({'4': slot(d)}),
            'other project': lambda d: d['project'].update(crc32='00000000'),
            'section': lambda d: d['sections'].update({SECTION: []}),
        }
        for name, change in changes.items():
            with self.subTest(name):
                document = json.loads(json.dumps(good))
                change(document)
                self.assertFalse(self.load(document)[0])
        self.assertTrue(self.load(good)[0])
        self.assertFalse(self.load(good, '0')[0])  # stock refused the project


if __name__ == '__main__':
    unittest.main()
