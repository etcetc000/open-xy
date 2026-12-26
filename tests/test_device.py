"""Device transfer: backups, readback, rollback and refusals, on an in-memory device."""
import contextlib
import io
import json
from pathlib import Path, PurePosixPath
import shutil
import tempfile
import unittest
from unittest import mock

from tooling import contract, device as transfer
from tooling.wpd import Entry


class FakeDevice:
    """A tree of folders and files with WPD-like ids; fail_on and corrupt break one write of that name."""

    def __init__(self, files=(), folders=()):
        self.nodes = {'root': ('DEVICE', 'OP-XY', None)}  # id: (parent, name, bytes or None for a folder)
        self.next = 0
        self.fail_on = None
        self.failures = 1
        self.corrupt = None
        self.writes = []
        self.freed = None  # Set reuse_ids to hand a deleted object's id to the next new one, as MTP may.
        self.reuse_ids = False
        self.likes = {}
        self.interrupt = None
        for path in folders:
            self.folder(path)
        for path, data in dict(files).items():
            self.put(path, data)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        pass

    def _id(self):
        self.next += 1
        return f'o{self.next}'

    def folder(self, path):
        parent = 'root'
        for name in PurePosixPath(path).parts[1:]:
            found = [i for i, n in self.nodes.items() if n and n[0] == parent and n[1] == name]
            if found:
                parent = found[0]
            else:
                new = self._id()
                self.nodes[new] = (parent, name, None)
                parent = new
        return parent

    def put(self, path, data):
        path = PurePosixPath(path)
        parent = self.folder(path.parent)
        parts = path.parts
        self.nodes[self._id()] = (parent, parts[-1], bytes(data))

    def get(self, path):
        path = PurePosixPath(path)
        parent = self.folder(path.parent)
        parts = path.parts
        found = [n[2] for n in self.nodes.values() if n and n[0] == parent and n[1] == parts[-1]]
        return found[0] if found else None

    def root(self):
        return 'root'

    def list(self, parent):
        return [Entry(i, n[1], 0 if n[2] is None else len(n[2]), n[2] is None)
                for i, n in self.nodes.items() if n and n[0] == parent]

    def read(self, entry):
        return self.nodes[entry.id][2]

    def delete(self, entry):
        if entry.folder:
            raise ValueError('folders are never deleted')
        del self.nodes[entry.id]
        self.freed = entry.id

    def create_file(self, parent, name, data, like=None):
        self.writes.append(name)
        self.likes[name] = like
        if name == self.interrupt:
            self.interrupt = None
            raise KeyboardInterrupt
        if name == self.fail_on:
            self.failures -= 1
            if self.failures <= 0:
                self.fail_on = None  # By default fails once; the rollback's rewrite succeeds.
            raise OSError('write failed')
        corrupt, self.corrupt = name == self.corrupt, None if name == self.corrupt else self.corrupt
        new = self.freed if self.reuse_ids and self.freed else self._id()
        self.nodes[new] = (parent, name, bytes(data[:-1] if corrupt else data))

    def create_folder(self, parent, name):
        self.nodes[self._id()] = (parent, name, None)


def candidate(folder, files):
    for path, data in files.items():
        target = Path(folder, path)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    return Path(folder)


class DeviceTransferTests(unittest.TestCase):
    def setUp(self):
        self.temp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.temp, ignore_errors=True)
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))  # push reports each copied file
        self.source = candidate(self.temp / 'candidate', {'os.ldr': b'new os', 'content/op1_factory.json': b'{}',
                                                          'content/display/mine.svg': b'<svg/>'})

    def files(self):
        return transfer.source_files(self.source)[0]

    def record(self):
        return json.loads((self.temp / 'record/transfer.json').read_text(encoding='utf-8'))

    def test_push_replaces_backs_up_creates_folders_and_verifies(self):
        device = FakeDevice({'/os.ldr': b'old os', '/content/op1_factory.json': b'{}', '/content/keep.txt': b'k'})
        report = transfer.push(device, self.files(), self.temp / 'record')
        self.assertTrue(report['complete'])
        self.assertEqual(device.get('/os.ldr'), b'new os')
        self.assertEqual(device.get('/content/display/mine.svg'), b'<svg/>')
        self.assertEqual(device.get('/content/keep.txt'), b'k')
        self.assertEqual(report['created_folders'], ['/content/display'])
        self.assertEqual((self.temp / 'record/before/os.ldr').read_bytes(), b'old os')
        self.assertNotIn('op1_factory.json', device.writes, 'An unchanged file is not rewritten')
        self.assertTrue(all(x['verified'] for x in self.record()['files']))

    def test_explicit_unchecked_cli_never_reads_or_backs_up(self):
        device = FakeDevice({'/OS.LDR': b'old os', '/content/keep.txt': b'keep'})
        device.read = mock.Mock(side_effect=AssertionError('No device reads allowed'))
        transfer.main(['push', str(self.source), '--record', str(self.temp / 'record'),
                       '--no-backup', '--no-verify'], connect=lambda: device)
        device.read.assert_not_called()
        self.assertEqual(device.get('/OS.LDR'), b'new os')
        self.assertEqual(device.get('/content/display/mine.svg'), b'<svg/>')
        self.assertEqual(device.get('/content/keep.txt'), b'keep')
        self.assertFalse((self.temp / 'record/before').exists())
        report = self.record()
        self.assertTrue(report['complete'])
        self.assertTrue(all(x['written'] and not x['verified'] for x in report['files']))

    def test_unchecked_failure_records_partial_transfer_without_rollback(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.read = mock.Mock(side_effect=AssertionError('No device reads allowed'))
        device.fail_on = 'os.ldr'
        with self.assertRaises(OSError) as caught:
            transfer.push_unchecked(device, self.files(), self.temp / 'record')
        self.assertIn('no backups or rollback', caught.exception.device_state)
        self.assertFalse(self.record()['complete'])
        self.assertTrue(self.record()['files'][-1]['started'])
        self.assertFalse(self.record()['files'][-1]['written'])
        self.assertEqual(device.get('/content/display/mine.svg'), b'<svg/>')
        self.assertIsNone(device.get('/os.ldr'))
        device.read.assert_not_called()

    def test_unchecked_flags_must_be_paired_before_connecting(self):
        connect = mock.Mock(side_effect=AssertionError('Must not connect'))
        for flag in ('--no-backup', '--no-verify'):
            with self.subTest(flag=flag), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                transfer.main(['push', str(self.source), flag], connect=connect)
        connect.assert_not_called()

    def test_unchecked_preflight_refuses_pending_update_and_path_conflicts(self):
        for index, device in enumerate((FakeDevice({'/update.tfw': b'x'}),
                                        FakeDevice(folders=['/os.ldr']),
                                        FakeDevice({'/content': b'file'}))):
            with self.subTest(index=index), self.assertRaises(ValueError) as caught:
                transfer.push_unchecked(device, self.files(), self.temp / f'record{index}')
            self.assertEqual(caught.exception.device_state, 'nothing was written to the device')
            self.assertEqual(device.writes, [])

    def test_unchecked_interrupt_reports_partial_device_state(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.interrupt = 'os.ldr'
        err = io.StringIO()
        with contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record'),
                           '--no-backup', '--no-verify'], connect=lambda: device)
        self.assertIn('FAIL: interrupted; transfer incomplete', err.getvalue())
        self.assertFalse(self.record()['complete'])
        self.assertFalse(self.record()['files'][-1]['written'])

    def test_failed_write_restores_replaced_files(self):
        device = FakeDevice({'/os.ldr': b'old os', '/content/op1_factory.json': b'old'})
        device.fail_on = 'os.ldr'  # Written last, after the other two succeeded.
        with self.assertRaisesRegex(ValueError, r'write failed; every file is as it was before this push \(new empty folders may remain: /content/display\)'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'old os')
        self.assertEqual(device.get('/content/op1_factory.json'), b'old')
        self.assertIsNone(device.get('/content/display/mine.svg'))
        record = self.record()
        self.assertFalse(record['complete'])
        written = [x['path'] for x in record['files'] if x.get('written')]
        self.assertEqual(written, ['/content/display/mine.svg', '/content/op1_factory.json', '/os.ldr'])
        self.assertTrue(all(x.get('rolled_back') for x in record['files'] if x.get('written')))

    def test_readback_mismatch_fails_and_rolls_back(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.corrupt = 'os.ldr'
        with self.assertRaisesRegex(ValueError, 'Readback of os.ldr'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'old os')

    def test_refuses_pending_firmware_update_before_writing(self):
        device = FakeDevice({'/update.tfw': b'x', '/os.ldr': b'old os'})
        with self.assertRaisesRegex(ValueError, 'firmware update'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.writes, [])

    def test_refuses_folder_in_place_of_file_and_file_in_place_of_folder(self):
        with self.assertRaisesRegex(ValueError, 'is a folder'):
            transfer.push(FakeDevice(folders=['/os.ldr']), self.files(), self.temp / 'record')
        with self.assertRaisesRegex(ValueError, 'where a folder is needed'):
            transfer.push(FakeDevice({'/content': b'file'}), self.files(), self.temp / 'record2')

    def test_record_folder_must_be_new(self):
        (self.temp / 'record').mkdir()
        with self.assertRaisesRegex(ValueError, 'already exists'):
            transfer.push(FakeDevice(), self.files(), self.temp / 'record')

    def test_interrupt_mid_write_restores_and_records(self):
        device = FakeDevice({'/os.ldr': b'old os', '/content/op1_factory.json': b'old'})
        device.interrupt = 'os.ldr'
        with self.assertRaises(KeyboardInterrupt):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'old os')
        self.assertEqual(device.get('/content/op1_factory.json'), b'old')
        self.assertEqual(self.record()['error'], 'KeyboardInterrupt')

    def test_record_must_be_outside_every_checkout(self):
        checkout = self.temp / 'checkout'
        (checkout / '.git').mkdir(parents=True)
        device = FakeDevice({'/os.ldr': b'old os'})
        with self.assertRaisesRegex(ValueError, 'outside every checkout'):
            transfer.push(device, self.files(), checkout / 'local/record')
        self.assertFalse((checkout / 'local').exists())
        self.assertEqual(device.writes, [])

    def test_source_skips_junk_and_refuses_a_whole_build_folder(self):
        candidate(self.source, {'Thumbs.db': b'x', 'content/._mine.svg': b'x', 'content/desktop.ini': b'x'})
        files, skipped = transfer.source_files(self.source)
        self.assertEqual(sorted(files), [('content', 'display', 'mine.svg'), ('content', 'op1_factory.json'), ('os.ldr',)])
        self.assertEqual(sorted(skipped), ['Thumbs.db', 'content/._mine.svg', 'content/desktop.ini'])
        with self.assertRaisesRegex(ValueError, 'push its candidate folder'):
            transfer.source_files(self.temp)

    def test_names_match_without_case_and_new_files_take_no_sibling_type(self):
        device = FakeDevice({'/CONTENT/op1_factory.json': b'old', '/CONTENT/sample.wav': b'w'})
        transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/CONTENT/op1_factory.json'), b'{}')
        tops = [n[1] for n in device.nodes.values() if n[0] == 'root']
        self.assertEqual(tops, ['CONTENT', 'os.ldr'], 'The existing folder is reused, not a second "content"')
        self.assertIsNotNone(device.likes['op1_factory.json'], 'A replaced file keeps its own type')
        self.assertIsNone(device.likes['mine.svg'], 'A new file never borrows a sibling type')

    def test_failed_restore_is_reported_with_the_backups(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.fail_on, device.failures = 'os.ldr', 2
        with self.assertRaisesRegex(ValueError, r'restore also failed.*copy /os.ldr back from .*before'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertIsNone(device.get('/os.ldr'))
        self.assertEqual((self.temp / 'record/before/os.ldr').read_bytes(), b'old os')
        self.assertIn('rollback_error', self.record()['files'][-1])

    def test_failed_restore_of_a_new_file_says_to_delete_it(self):
        device = FakeDevice({'/content/display/other.svg': b'o'})
        real_delete = device.delete

        def stuck(entry):
            if entry.name == 'mine.svg':
                raise OSError('delete failed')
            real_delete(entry)
        device.delete = stuck
        device.corrupt = 'op1_factory.json'  # The second file fails its readback after mine.svg was written.
        with self.assertRaisesRegex(ValueError, r'delete /content/display/mine.svg, which are new'):
            transfer.push(device, self.files(), self.temp / 'record')

    def test_interrupt_ends_with_a_fail_line(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.interrupt = 'os.ldr'
        with contextlib.redirect_stderr(io.StringIO()) as err, self.assertRaises(SystemExit):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=lambda: device)
        self.assertIn('FAIL: interrupted; every file is as it was before this push', err.getvalue())
        self.assertEqual(device.get('/os.ldr'), b'old os')

    def test_existing_record_is_refused_before_connecting(self):
        (self.temp / 'record').mkdir()
        (self.temp / 'record/transfer.json').write_text('{}')

        def connect():
            raise AssertionError('connected')
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()) as err, \
                self.assertRaises(SystemExit):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=connect)
        self.assertIn('already exists', err.getvalue())
        self.assertNotIn('Transfer record', out.getvalue())

    def test_failed_delete_leaves_the_original_untouched(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.delete = lambda entry: None  # The driver reports success but keeps the file.
        with self.assertRaisesRegex(ValueError, 'not confirmed'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'old os')
        self.assertNotIn('os.ldr', device.writes, 'The untouched original is never rewritten')

    def test_a_reused_object_id_does_not_skip_the_restore(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.reuse_ids, device.corrupt = True, 'os.ldr'
        with self.assertRaisesRegex(ValueError, 'Readback of os.ldr'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'old os')

    def test_a_delete_that_takes_effect_then_errors_is_still_restored(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        real_delete = device.delete

        def delete_then_fail(entry):
            real_delete(entry)
            raise OSError('driver error after deleting')
        device.delete = delete_then_fail
        with self.assertRaisesRegex(ValueError, 'driver error after deleting'):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'old os')

    def test_push_takes_machine_files_and_leaves_an_unchanged_os(self):
        # A loadable synth rebuilt: only its machine file changed, so only it is written.
        candidate(self.source, {'open-xy/modules/mine.xymod': b'new part',
                                'open-xy/settings.json': contract.merge_settings(None, ['mine'])})
        settings = b'{"schema":"open-xy.settings","schema_version":1,"modules":{"mine":{"enabled":true}}}'
        device = FakeDevice({'/os.ldr': b'new os', '/content/op1_factory.json': b'{}',
                             '/content/display/mine.svg': b'<svg/>', '/open-xy/modules/mine.xymod': b'old part',
                             '/open-xy/settings.json': settings})
        with contextlib.redirect_stdout(io.StringIO()):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=lambda: device)
        self.assertTrue(self.record()['complete'])
        self.assertEqual(device.get('/open-xy/modules/mine.xymod'), b'new part')
        self.assertEqual(device.get('/open-xy/settings.json'), settings)
        self.assertEqual([w for w in device.writes], ['mine.xymod'])

    def test_push_enables_its_modules_and_preserves_device_numbers_and_options(self):
        candidate(self.source, {'open-xy/modules/mine.xymod': b'new part',
                                'open-xy/settings.json': contract.merge_settings(None, ['mine']),
                                'open-xy/state.json': contract.write_state({'mine': (95, 95), 'seed': (94, 94)}, {})})
        original_settings = (b'{"schema":"open-xy.settings","schema_version":1,"modules":'
                             b'{"old":{"enabled":false},"mine":{"enabled":false,"key":7}},"options":{"keep":1}}')
        original_state = contract.write_state({'mine': (93, 93), 'old': (95, 95)}, {'old': (1, 'crashed')})
        device = FakeDevice({'/open-xy/settings.json': original_settings, '/open-xy/state.json': original_state})
        with contextlib.redirect_stdout(io.StringIO()):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=lambda: device)
        installed = json.loads(device.get('/open-xy/settings.json'))
        self.assertEqual(installed['modules'], {'old': {'enabled': False}, 'mine': {'enabled': True, 'key': 7}})
        self.assertEqual(installed['options'], {'keep': 1})
        self.assertEqual(contract.state(device.get('/open-xy/state.json')),
                         ({id: contract.Numbers(n, n) for id, n in (('mine', 93), ('old', 95), ('seed', 94))},
                          {'old': (1, 'crashed')}, contract.OK))

    def test_a_state_set_aside_as_damaged_holds_off_numbers_and_an_interrupted_sends_copy_is_restored(self):
        self.assertEqual(contract.STATE, 'state.json')
        held = contract.write_state({'mine': (40, 72)}, {})
        parts, supplied = (contract.FOLDER, contract.STATE), contract.write_state({'seed': (40, 90)}, {})
        merge = lambda files: transfer.merge_contract(FakeDevice(files), {parts: supplied})
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertNotIn(parts, merge({'/open-xy/state.damaged.json': b'torn', '/open-xy/state.previous.json': held}))
            self.assertEqual(merge({'/open-xy/state.previous.json': held})[parts], held)  # 40 is the device's own
            self.assertEqual(merge({})[parts], supplied)
            cut = {'/open-xy/state.json': held[:60]}
            self.assertNotIn(parts, merge(cut))
            self.assertEqual(merge({**cut, '/open-xy/state.previous.json': held})[parts], held)
            settings, build = contract.merge_settings(None, ['mine']), contract.merge_settings(None, ['seed'])
            merged = transfer.merge_contract(FakeDevice({'/open-xy/settings.json': settings[:40],
                                                         '/open-xy/settings.previous.json': settings}),
                                             {(contract.FOLDER, contract.SETTINGS): build})
        self.assertEqual(set(json.loads(merged[contract.FOLDER, contract.SETTINGS])['modules']), {'mine', 'seed'})

    def test_source_must_be_laid_out_like_the_device(self):
        candidate(self.source, {'manifest.json': b'{}'})
        with self.assertRaisesRegex(ValueError, 'only os.ldr, content/ and open-xy/ at the top\\): manifest.json'):
            transfer.source_files(self.source)

    def test_only_symlinks_and_junctions_count_as_links(self):
        path = self.source / 'os.ldr'
        for tag, expected in ((0xA0000003, True), (0x9000001A, False), (0, False)):  # junction, OneDrive file, plain
            stat = type('Stat', (), {'st_reparse_tag': tag, 'st_mode': 0o100644})()
            with self.subTest(tag=hex(tag)), mock.patch.object(transfer.os, 'lstat', return_value=stat):
                self.assertEqual(transfer.link(path), expected)

    def test_a_planning_failure_says_nothing_was_written(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.read = lambda entry: (_ for _ in ()).throw(OSError('read failed'))
        with self.assertRaisesRegex(OSError, 'read failed') as caught:
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(caught.exception.device_state, 'nothing was written to the device')
        self.assertEqual(device.writes, [])
        self.assertEqual(self.record()['error'], 'read failed')

    def test_source_names_differing_only_in_case_are_refused(self):
        transfer.distinct_without_case([('content', 'a.json'), ('content', 'b.json')])
        with self.assertRaisesRegex(ValueError, 'content/A.json and content/a.json are the same name'):
            transfer.distinct_without_case([('content', 'A.json'), ('content', 'a.json')])
        with self.assertRaisesRegex(ValueError, 'content/FOO and content/foo are the same name'):
            transfer.distinct_without_case([('content', 'FOO', 'bar.svg'), ('content', 'foo')])

    def test_planning_failure_tells_the_user_nothing_was_written(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.read = lambda entry: (_ for _ in ()).throw(OSError('read failed'))
        with contextlib.redirect_stderr(io.StringIO()) as err, self.assertRaises(SystemExit):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=lambda: device)
        self.assertIn('FAIL: read failed; nothing was written to the device', err.getvalue())

    def test_a_record_that_cannot_be_saved_does_not_undo_a_verified_push(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        real_write = transfer.Path.write_text
        calls = []

        def write_text(path, *args, **kwargs):
            calls.append(path)
            if path.name == 'transfer.json' and '"complete": true' in args[0]:
                raise OSError('disk full')
            return real_write(path, *args, **kwargs)
        with mock.patch.object(transfer.Path, 'write_text', write_text), \
                self.assertRaisesRegex(OSError, 'disk full') as caught:
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/os.ldr'), b'new os')
        self.assertIn('copied and verified', caught.exception.device_state)

    def test_device_paths_accept_backslashes(self):
        device = FakeDevice({'/content/display/x.svg': b'x'})
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            transfer.main(['list', 'content\\display'], connect=lambda: device)
        self.assertIn('x.svg', out.getvalue())

    def test_replacing_keeps_the_device_name_case(self):
        device = FakeDevice({'/OS.LDR': b'old os'})
        transfer.push(device, self.files(), self.temp / 'record')
        self.assertEqual(device.get('/OS.LDR'), b'new os')

    def test_restore_keeps_the_replaced_file_type(self):
        device = FakeDevice({'/os.ldr': b'old os'})
        device.fail_on = 'os.ldr'
        with self.assertRaises(ValueError):
            transfer.push(device, self.files(), self.temp / 'record')
        self.assertIsNotNone(device.likes['os.ldr'], 'The restored file takes the original entry type')

    def test_unchanged_files_are_neither_backed_up_nor_rewritten(self):
        device = FakeDevice({'/os.ldr': b'new os'})
        transfer.push(device, self.files(), self.temp / 'record')
        self.assertNotIn('os.ldr', device.writes)
        self.assertFalse((self.temp / 'record/before/os.ldr').exists())

    def test_junk_folders_are_skipped_with_their_contents(self):
        candidate(self.source, {'content/._resources/a.svg': b'x', 'content/._resources/b.svg': b'x'})
        files, skipped = transfer.source_files(self.source)
        self.assertNotIn(('content', '._resources', 'a.svg'), files)
        self.assertEqual(skipped, ['content/._resources'])

    def test_git_bash_rewritten_paths_are_refused(self):
        with contextlib.redirect_stderr(io.StringIO()) as err, self.assertRaises(SystemExit):
            transfer.main(['list', 'C:/Program Files/Git/content'], connect=lambda: FakeDevice())
        self.assertIn('without the leading /', err.getvalue())

    def test_no_record_line_when_the_record_was_not_created(self):
        (self.temp / 'record').mkdir()
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=lambda: FakeDevice())
        self.assertNotIn('Transfer record', out.getvalue())

    def test_cli_push_list_and_pull(self):
        device = FakeDevice({'/content/op1_factory.json': b'{"a":1}'})
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            transfer.main(['push', str(self.source), '--record', str(self.temp / 'record')], connect=lambda: device)
            transfer.main(['list', 'content'], connect=lambda: device)
            transfer.main(['pull', 'os.ldr', '--out', str(self.temp / 'os.ldr')], connect=lambda: device)
        self.assertIn('PASS: 3 files', out.getvalue())
        self.assertIn('display/', out.getvalue())
        self.assertEqual((self.temp / 'os.ldr').read_bytes(), b'new os')

    def test_cli_rejects_bad_source_without_connecting(self):
        def connect():
            raise AssertionError('connected')
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as stop:
            transfer.main(['push', str(self.temp / 'missing')], connect=connect)
        self.assertEqual(stop.exception.code, 1)


if __name__ == '__main__':
    unittest.main()
