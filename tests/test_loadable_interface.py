"""The interface version a .xymod states: the lowest whose base has all that the file can use (tooling/loadable/interface.py)."""
import contextlib
import json
import re
import unittest
from unittest import mock

from tooling import loadable_abi
from tooling.loadable import container, interface, packing, reference_loader, xymod
import loadable_source
import test_loadable
from test_loadable import EXPORTS, gui_file, gui_part, synthetic_file, synthetic_part

NOW = xymod.ABI_MINOR
NEXT, NEW_EXPORT = NOW + 1, len(xymod.EXPORT_NAMES)  # the version after this one, and its first new export
TABLES = interface.tables_source()


@contextlib.contextmanager
def base(minor, minors=None, tables=TABLES):
    """This SDK at another minor version of the interface: its packer and its base."""
    with mock.patch.object(xymod, 'ABI_MINOR', minor), mock.patch.object(interface, 'MINORS', minors or interface.MINORS), \
            mock.patch.object(interface, 'tables_source', lambda: tables):
        yield


def next_version(tables=TABLES, detectable=True, **entry):
    """The packer of the next minor version, which adds an export and `entry`."""
    added = {'exports': NEW_EXPORT + 1, **({'detectable': True} if detectable else {}), **entry}
    return base(NEXT, [*interface.MINORS, added], tables)


def longer(name):
    """The loader's source with the table of this list longer in the next version."""
    text, count = re.subn(rf'(\b{name}\[\] = \{{)[^;]*(sizeof\([\w:]+\)\}}\}};)', rf'\g<1>{{0, 4}}, {{{NEXT}, \2', TABLES)
    assert count == 1
    return text


def whole(kind, part=None):
    """A whole file (MACH) as the packer makes it."""
    sections = [(b'MACH', container.encode_part(part or synthetic_part()))]
    return container.pack(interface.stated(container.manifest('sift', 'Sift', kind), sections), sections)


def packed(data):
    return packing.with_content(data, {})


def minor_of(data):
    major, minor = map(int, container.unpack(data)['manifest']['imports'][xymod.IMPORT].split('.'))
    assert major == xymod.ABI_MAJOR
    return minor


def refusal(data, minor=NOW):
    """Why the base of this minor version refuses the file, or 0. Its manifest is read before anything else of it."""
    with base(minor):
        try:
            reference_loader.checked(data, 0x8d110000, 0x8d200000, 'sift', copy_room=False)
        except xymod.Refused as error:
            return error.reason
    return 0


class LowestVersion(unittest.TestCase):
    def assert_needs_next(self, data):
        self.assertEqual((minor_of(data), refusal(data)), (NEXT, 7))

    def test_a_file_with_nothing_new_loads_on_every_older_base(self):
        with next_version():
            files = [packed(synthetic_file()), packed(gui_file()), *(whole(kind) for kind in xymod.KINDS if kind != 'synth')]
        for data in files:
            self.assertEqual(minor_of(data), 0)
            self.assertEqual([refusal(data, minor) for minor in range(NEXT + 1)], [0] * (NEXT + 1))

    def test_the_same_source_gives_the_same_bytes_in_the_next_version(self):
        now = [packed(synthetic_file()), whole('drum')]
        with next_version():
            self.assertEqual([packed(synthetic_file()), whole('drum')], now)

    def test_a_file_states_the_version_of_its_newest_export(self):
        for minor, entry in enumerate(interface.MINORS):
            with self.subTest(minor=minor):
                part = synthetic_part(imports=[0, entry['exports'] - 1], fixups=[])
                self.assertEqual(minor_of(packed(synthetic_file(part))), minor)

    def test_a_new_export_needs_the_version_that_added_it_in_every_part(self):
        new = synthetic_part(imports=[0, NEW_EXPORT], fixups=[])
        veneer = [*EXPORTS, 0x8d0e0000]
        blob = test_loadable.L2Part  # not by name: this module would run its tests too
        l2 = container.encode_l2pl(blob().blob([veneer[0], veneer[NEW_EXPORT], blob.LINKED + 0x800]), blob.LINKED, blob.IMAGE,
                                   exports=veneer)
        self.assertEqual(container.l2pl_exports(l2), (0, 0, NEW_EXPORT, NEW_EXPORT))
        with next_version():
            for data in (packed(synthetic_file(new)), whole('player', new),
                         packed(gui_file(gui_part(imports=[NEW_EXPORT], fixups=[]))),
                         packed(synthetic_file(extra=[(b'L2PL', l2)]))):
                self.assert_needs_next(data)

    def test_a_new_section_or_a_newer_one_needs_the_version_that_added_it(self):
        with next_version(package=['section DESC 1.6', 'section XTRA 1.0']):
            self.assert_needs_next(packed(synthetic_file(extra=[(b'XTRA', b'1234', 0x100)])))
            desc = container.section_bytes(synthetic_file())[b'DESC']
            newer = xymod.CRITICAL | xymod.FOR_AUDIO | xymod.FOR_GUI | 0x106
            self.assert_needs_next(packed(synthetic_file(drop=(b'DESC',), extra=[(b'DESC', desc, newer)])))
            # A file without either still needs nothing new.
            self.assertEqual(minor_of(packed(synthetic_file())), 0)

    def test_a_new_manifest_field_needs_the_version_that_added_it(self):
        with next_version(package=['field tail', 'field os.name']):
            self.assert_needs_next(packed(synthetic_file(tail=1)))
            self.assert_needs_next(packed(synthetic_file(os=[{'name': xymod.OS}])))
            # A base reads none of the fields for people.
            people = dict(title='A long name', memory={'audio': {'code': 1, 'data': 0, 'working': 0}})
            self.assertEqual(minor_of(packed(synthetic_file(**people))), 0)

    def test_a_longer_table_needs_its_version_in_the_files_that_have_it(self):
        machines = {'drum', 'sample', 'effect', 'player'}
        for table, kinds in (('kMachineSizes', machines), ('kPlayerShiftSizes', machines), ('kHooksSizes', {'extension'})):
            with self.subTest(table=table), next_version(longer(table)):
                for kind in xymod.KINDS.keys() - {'synth'}:
                    data = whole(kind)
                    self.assertEqual((minor_of(data), refusal(data)), (NEXT, 7) if kind in kinds else (0, 0), kind)
                self.assertEqual(minor_of(packed(gui_file())), 0)  # a synth in parts has none of these tables

    def test_what_a_file_does_not_show_raises_every_file(self):
        with next_version(detectable=False):
            for data in (packed(synthetic_file()), packed(gui_file()), whole('drum'), whole('extension')):
                self.assert_needs_next(data)
        # As does the version after it, to that one and no further.
        minors = [*interface.MINORS, {'exports': NEW_EXPORT}, {'exports': NEW_EXPORT + 1, 'detectable': True}]
        with base(NEXT + 1, minors):
            self.assertEqual(minor_of(packed(synthetic_file())), NEXT)

    def test_what_no_version_lists_states_the_packers_own(self):
        with next_version():
            self.assert_needs_next(packed(synthetic_file(extra=[(b'XTRA', b'1234', 0x100)])))
            self.assert_needs_next(packed(synthetic_file(tail=1)))
        # Even a listed section, until the packer reads which exports it uses.
        with next_version(package=['section XTRA 1.0']):
            self.assertNotIn(b'XTRA', interface.IMPORTS)
            self.assert_needs_next(packed(synthetic_file(extra=[(b'XTRA', b'1234', 0x100)])))

    def test_the_players_services_need_the_version_that_serves_them(self):
        def player(imported='_memset', **fields):
            part = synthetic_part(imports=[xymod.EXPORT_NAMES.index(imported)], fixups=[])
            sections = [(b'MACH', container.encode_part(part))]
            return container.pack(interface.stated(container.manifest('sift', 'Sift', 'player', **fields), sections), sections)
        # Older exports that a base before 1.2 has, but binds to kit_missing.
        served = [name for minor in interface.MINORS for name in minor.get('served', ())]
        self.assertEqual({xymod.EXPORTS['services'][name] for name in served}, {'player_source', 'tone_pitch'})
        self.assertTrue(all(xymod.EXPORT_NAMES.index(name) < interface.MINORS[0]['exports'] for name in served))
        new = [player(name) for name in (*served, 'sdk_player_state_track')]
        new += [player(player=dict(project_bytes=4096, extra_bytes=0)), player(uses=['patternLoop']), player(uses=['shiftButtons'])]
        for data in new:
            self.assertEqual((minor_of(data), [refusal(data, minor) for minor in (0, 1, 2)]), (2, [7, 7, 0]))
        # A kit's reading of an offset is not among them: a base without a player giving any answers 0.
        for data in (player(), player('sdk_tone_voice_offset')):
            self.assertEqual((minor_of(data), [refusal(data, minor) for minor in (0, 1, 2)]), (0, [0, 0, 0]))
        with next_version():  # what `uses` names and no version lists
            self.assert_needs_next(player(uses=['other']))

    def test_a_base_refuses_a_kind_or_a_need_it_lacks_whatever_the_version(self):
        self.assertEqual(refusal(packed(synthetic_file(need=('memory.new',)))), 21)
        with mock.patch.dict(xymod.KINDS, new=xymod.Kind(6, 'effect')):
            data = whole('new')
        self.assertEqual((minor_of(data), refusal(data)), (0, 10))


class Lists(unittest.TestCase):
    """What the version is computed from is all there."""

    def test_every_section_and_every_field_a_base_reads_is_listed(self):
        listed = {name for minor in interface.MINORS for name in minor.get('package', ())}
        self.assertEqual({name for name in listed if name.startswith('section ')},
                         {f'section {tag.decode()} {major}.{minor}' for tag, (major, minor, *_) in xymod.KNOWN.items()})
        self.assertEqual(interface.IMPORTS.keys(), xymod.KNOWN.keys() - {b'SUMS'})
        source = ''.join((loadable_source.FOLDER / name).read_text(encoding='utf-8') for name in ('LoadManifest.hpp', 'LoadPackage.hpp'))
        read = set(re.findall(r'\bmember\(j, \w+, "(\w+)"\)', source))
        self.assertEqual(source.count('member(j, '), len(re.findall(r'\bmember\(j, \w+, "\w+"\)', source)) + 1)  # importName
        self.assertLessEqual(read, {name.rpartition('.')[2] for name in re.findall(r'field (\S+)', '\n'.join(listed))})
        self.assertFalse(read & interface.FOR_PEOPLE)

    def test_every_table_with_sizes_is_a_whole_files(self):
        machine, extension = interface.table_lists('drum'), interface.table_lists('extension')
        self.assertEqual(sorted([*machine, *extension]), sorted(loadable_abi.SIZES.values()))
        self.assertEqual({interface.tables_minor(kind) for kind in ('drum', 'extension')}, {0})


class Check(unittest.TestCase):
    """The interface check keeps the entry of each version (tooling/loadable_abi.py)."""

    def verify(self, new, added=(), exports=('sdk_a', 'sdk_b'), abi=(1, 1), old=({'exports': 1}, {'exports': 2, 'detectable': True})):
        loadable_abi.verify_minors({'abi': abi, 'exports': exports}, [*old, *new], list(old), added)

    def test_the_entries_are_this_versions(self):
        loadable_abi.verify_minors(xymod.EXPORTS, interface.MINORS, interface.MINORS)
        self.verify([])
        with self.assertRaisesRegex(ValueError, r'minors\.json needs an entry .* from 1\.0 to 1\.2, the last with "exports": 3'):
            self.verify([], exports='abc', abi=(1, 2))
        with self.assertRaisesRegex(ValueError, 'the last with "exports": 3'):
            self.verify([{'exports': 2}], exports='abc', abi=(1, 2))
        with self.assertRaisesRegex(ValueError, 'went down'):
            loadable_abi.verify_minors({'abi': (1, 1), 'exports': 'a'}, [{'exports': 2}, {'exports': 1}])
        with self.assertRaisesRegex(ValueError, 'keep the entries of the versions before'):
            loadable_abi.verify_minors({'abi': (1, 0), 'exports': 'a'}, [{'exports': 1, 'package': ['field x']}], [{'exports': 1}])

    def test_served_names_exports_of_an_earlier_version(self):
        three = dict(exports=('sdk_a', 'sdk_b', 'sdk_c'), abi=(1, 2))
        self.verify([{'exports': 3, 'detectable': True, 'served': ['sdk_b']}], **three)
        for name in ('sdk_c', 'sdk_typo'):
            with self.assertRaisesRegex(ValueError, f'exports of an earlier version, not {name}'):
                self.verify([{'exports': 3, 'detectable': True, 'served': [name]}], **three)

    def test_only_what_a_file_shows_is_detectable(self):
        three = dict(exports=('sdk_a', 'sdk_b', 'sdk_c'), abi=(1, 2))
        seen = ['export sdk_c', 'sdk_c', 'sdk/x.hpp New', 'runtime/MachineRecord.hpp MachineRecord, longer']
        self.verify([{'exports': 3, 'detectable': True}], seen, **three)
        for hidden in ('ui/ScreenInput.hpp Input, longer', 'sdk/include/opxy/ui/Frame.hpp enum Paint, longer', 'GUI_ENTRIES, longer',
                       'display flag new', 'format NEW'):
            with self.subTest(hidden):
                self.verify([{'exports': 3}], [*seen, hidden], **three)
                with self.assertRaisesRegex(ValueError, f'does not show whether it uses {hidden}: leave "detectable" out'):
                    self.verify([{'exports': 3, 'detectable': True}], [*seen, hidden], **three)
        # What may grow is a table with sizes, or something no file shows.
        for name in loadable_abi.GROWS:
            self.assertEqual(loadable_abi.shown(f'{name}, longer', ()), name in loadable_abi.SIZES)


if __name__ == '__main__':
    unittest.main()
