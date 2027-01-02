"""The interface version a .xymod states: the lowest whose base has all that the file can use (tooling/loadable/interface.py)."""
import contextlib
import json
import re
import unittest
from unittest import mock

from tooling import loadable_abi, native
from tooling.loadable import container, eligible, interface, packing, reference_loader, xymod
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
            files = [packed(synthetic_file()), packed(gui_file()), *(whole(kind) for kind in xymod.KINDS if kind not in ('synth', 'sample', 'extension'))]
        for data in files:
            self.assertEqual(minor_of(data), 0)
            self.assertEqual([refusal(data, minor) for minor in range(NEXT + 1)], [0] * (NEXT + 1))

    def test_extension_hooks_keep_the_original_eight_words(self):
        new = whole('extension')
        self.assertEqual(minor_of(new), 14)
        self.assertEqual([refusal(new, m) for m in range(15)], [7] * 14 + [0])
        previous = TABLES.replace('{0, 32}, {14, sizeof(opxy::extensions::Hooks)}',
                                  '{0, sizeof(opxy::extensions::Hooks)}')
        with base(13, interface.MINORS[:14], previous):
            old = whole('extension')
        self.assertEqual(minor_of(old), 0)
        self.assertEqual([refusal(old, m) for m in range(NEXT + 1)], [0] * (NEXT + 1))

    def test_extension_callback_contract_and_existing_room_are_both_preserved(self):
        from dataclasses import replace
        from test_extensions import Folder
        from tooling import extensions
        with Folder() as f:
            # Even copying a context without mentioning any new field reads the whole record.
            (f.root / 'extension.cpp').write_text("""#include <opxy/extension/Extension.hpp>
namespace opxy { namespace extensions { namespace probe {
Context saved;
void changed(const Context& c) { saved = c; }
extern constexpr Hooks hooks = Hooks().with_context(changed);
}}}
""")
            extension = replace(extensions.extension_at(f.root), id='sift')
            self.assertEqual(eligible.unseen_services(extension), ['extensionControls'])
            lfo = replace(extension, capabilities=('multi_lfo',))
            self.assertEqual(eligible.unseen_services(lfo), ['multi_lfo', 'extensionControls'])
            self.assertEqual(eligible.unseen_services(replace(lfo, linked=False)), ['multi_lfo'])
            data = packing.pack_mach(extension, synthetic_part())
            self.assertEqual(minor_of(data), 14)
            self.assertEqual((refusal(data, 13), refusal(data, 14)), (7, 0))
            self.assertEqual(refusal(whole('extension'), 14), 0)
            master = replace(extension, master_processor={'artwork': 'test.svg'})
            self.assertIn('masterControls', eligible.unseen_services(master))
            data = packing.pack_mach(master, synthetic_part())
            self.assertEqual(minor_of(data), 14)
            self.assertEqual((refusal(data, 13), refusal(data, 14)), (7, 0))

    def test_sample_encoder_options_need_the_longer_record(self):
        sample = whole('sample')
        self.assertEqual(minor_of(sample), 5)
        self.assertEqual([refusal(sample, m) for m in range(6)], [7, 7, 7, 7, 7, 0])
        self.assertEqual(interface.tables_minor('sample'), 5)
        self.assertEqual(minor_of(whole('drum')), 0)

    def test_the_same_source_gives_the_same_bytes_in_the_next_version(self):
        now = [packed(synthetic_file()), whole('drum')]
        with next_version():
            self.assertEqual([packed(synthetic_file()), whole('drum')], now)

    def test_a_file_states_the_version_of_its_newest_export(self):
        for minor, entry in enumerate(interface.MINORS):
            with self.subTest(minor=minor):
                part = synthetic_part(imports=[0, entry['exports'] - 1], fixups=[])
                # An interface revision can add fields without adding exports.
                first = next(i for i, row in enumerate(interface.MINORS) if row['exports'] == entry['exports'])
                self.assertEqual(minor_of(packed(synthetic_file(part))), first)

    def test_player_clock_is_required_only_if_imported(self):
        ordinal = xymod.EXPORT_NAMES.index('sdk_player_ui_controls')
        data = whole('player', synthetic_part(imports=[ordinal], fixups=[]))
        self.assertEqual(minor_of(data), 13)
        self.assertEqual((refusal(data, 12), refusal(data, 13)), (7, 0))
        self.assertEqual(minor_of(whole('player')), 0)

    def test_companion_state_requires_a_base_with_the_mailbox(self):
        ordinal = xymod.EXPORT_NAMES.index('_opxy_companion_words')
        first = next(i for i, row in enumerate(interface.MINORS) if row['exports'] > ordinal)
        part = synthetic_part(imports=[ordinal], fixups=[])
        for kind in ('synth', 'extension'):
            data = whole(kind, part)
            required = max(first, 14) if kind == 'extension' else first
            self.assertEqual(minor_of(data), required)
            self.assertEqual(refusal(data, required - 1), 7)
            self.assertEqual(refusal(data, required), 0)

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
                    self.assertEqual((minor_of(data), refusal(data)), (NEXT, 7) if kind in kinds else
                                     ({'sample': 5, 'extension': 14}.get(kind, 0), 0), kind)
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
        read = {path for name in ('LoadManifest.hpp', 'LoadPackage.hpp')
                for path in self.paths((loadable_source.FOLDER / name).read_text(encoding='utf-8'))}
        self.assertLessEqual({'content.path', 'player.extra_bytes', 'imports.open-xy'}, read)
        self.assertLessEqual({f'field {path}' for path in read}, listed)
        self.assertFalse(read & interface.FOR_PEOPLE)

    def paths(self, source):
        """The whole path of every manifest field that a loader source reads, by the variable that holds what it is in."""
        at = {'0': ''}
        for variable, inside, name, item, items in re.findall(
                r'\bu32 (\w+) = [^;=]*?\bmember\(j, (\w+), ("\w+"|importName)\)|\bu32 (\w+) = (\w+) \+ 1; \4 < end;', source):
            if item:
                at[item] = at[items]
            else:
                at[variable] = at[inside] + (xymod.IMPORT if name == 'importName' else name.strip('"')) + '.'
                yield at[variable][:-1]
        self.assertEqual(source.count('member(j, '), len(re.findall(r'\bu32 \w+ = [^;=]*?\bmember\(j, \w+, ', source)))

    def test_every_table_with_sizes_is_a_whole_files(self):
        machine, extension = interface.table_lists('drum'), interface.table_lists('extension')
        self.assertEqual(sorted([*machine, *extension]), sorted(loadable_abi.SIZES.values()))
        self.assertEqual((interface.tables_minor('drum'), interface.tables_minor('extension')), (0, 14))


class Check(unittest.TestCase):
    """The interface check keeps the entry of each version (tooling/loadable_abi.py)."""

    THREE = dict(exports=('sdk_a', 'sdk_b', 'sdk_c'), abi=(1, 2))

    def verify(self, new, added=(), exports=('sdk_a', 'sdk_b'), abi=(1, 1), old=({'exports': 1}, {'exports': 2, 'detectable': True}), **lists):
        loadable_abi.verify_minors({'abi': abi, 'exports': exports}, [*old, *new], list(old), added, **lists)

    def test_the_entries_are_this_versions(self):
        loadable_abi.verify_minors(xymod.EXPORTS, interface.MINORS, interface.MINORS, users=native.LOADER_BASE_USERS,
                                   refused=eligible.PLAYER_REFUSED)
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
        three = self.THREE
        self.verify([{'exports': 3, 'detectable': True, 'served': ['sdk_b']}], **three)
        for name in ('sdk_c', 'sdk_typo'):
            with self.assertRaisesRegex(ValueError, f'exports of an earlier version, not {name}'):
                self.verify([{'exports': 3, 'detectable': True, 'served': [name]}], **three)

    def test_only_what_a_file_shows_is_detectable(self):
        three = self.THREE
        seen = ['export sdk_c', 'sdk_c', 'runtime/MachineRecord.hpp MachineRecord, longer']
        self.verify([{'exports': 3, 'detectable': True}], seen, **three)
        for hidden in ('ui/ScreenInput.hpp Input, longer', 'sdk/include/opxy/ui/Frame.hpp enum Paint, longer', 'GUI_ENTRIES, longer',
                       'display flag new', 'format NEW', 'player/Players.hpp More', 'sdk/x.hpp enum New'):
            with self.subTest(hidden):
                self.verify([{'exports': 3}], [*seen, hidden], **three)
                with self.assertRaisesRegex(ValueError, f'does not show whether it uses {hidden}: leave "detectable" out'):
                    self.verify([{'exports': 3, 'detectable': True}], [*seen, hidden], **three)
        # What may grow is a table with sizes, or something no file shows.
        for name in loadable_abi.GROWS:
            self.assertEqual(loadable_abi.shown(f'{name}, longer', ()), name in loadable_abi.SIZES)

    def test_an_entry_says_what_shows_an_addition_a_file_does_not(self):
        entry = lambda *by, **more: {'exports': 3, 'detectable': True, 'package': ['field new'], 'shown': {'x.hpp New': list(by)}, **more}
        for by in ('field new', 'sdk_c', 'sdk_b'):
            self.verify([entry(by, served=['sdk_b'])], ['x.hpp New'], **self.THREE)
        for by in ((), ('sdk_b',), ('field other',), ('sdk_c', 'field other')):
            with self.subTest(by), self.assertRaisesRegex(ValueError, r'"shown" must name what shows x\.hpp New'):
                self.verify([entry(*by)], ['x.hpp New'], **self.THREE)

    def test_two_versions_at_once_hide_nothing(self):
        # Nothing says which of the two an addition came with.
        four = dict(exports=('sdk_a', 'sdk_b', 'sdk_c', 'sdk_d'), abi=(1, 3))
        shows, hides = (lambda n: {'exports': n, 'detectable': True}), (lambda n: {'exports': n})
        self.verify([shows(3), shows(4)], ['sdk_c', 'sdk_d'], **four)
        self.verify([hides(3), hides(4)], ['x.hpp New'], **four)
        for new in ([hides(3), shows(4)], [shows(3), hides(4)], [shows(3), shows(4)]):
            with self.subTest(new), self.assertRaisesRegex(ValueError, 'does not show whether it uses x.hpp New'):
                self.verify(new, ['x.hpp New'], **four)

    def test_a_service_that_every_base_gains_is_a_versions(self):
        old = ({'exports': 1, 'links': ['player'], 'refuses': ['loop', 'state']}, {'exports': 2, 'detectable': True})
        check = lambda entry, users=('player', 'loop'), refused=('state',), old=old: self.verify(
            entry, old=old, users=users, refused=refused, **(self.THREE if entry else {}))
        check([], ('player',), ('state', 'loop'))
        opened = {'exports': 3, 'links': ['loop'], 'accepts': ['loop']}
        check([opened])
        check([{**opened, 'detectable': True, 'package': ['uses loop'], 'shown': {'loop': ['uses loop']}}])
        with self.assertRaisesRegex(ValueError, 'does not show whether it uses loop: leave "detectable" out'):
            check([{**opened, 'detectable': True}])
        for message, changes in (('"links" .*loop', {'users': ('player', 'loop')}), ('"accepts" .*loop', {'refused': ('state',)}),
                                 ('player went .*major', {'users': ()}), ('"refuses" .*new', {'refused': ('loop', 'state', 'new')})):
            with self.subTest(message), self.assertRaisesRegex(ValueError, message):
                check([], **{'users': ('player',), 'refused': ('loop', 'state'), **changes})
        # An option that is new and refused changes no base; one refused before is only ever accepted.
        for refuses, message in ((['loop', 'state', 'new'], None), (['state'], 'keep the entries of the versions before')):
            now = [{**old[0], 'refuses': refuses}, old[1]]
            with self.subTest(refuses), contextlib.nullcontext() if message is None else self.assertRaisesRegex(ValueError, message):
                loadable_abi.verify_minors({'abi': (1, 1), 'exports': ('a', 'b')}, now, list(old), users=('player',), refused=refuses)

    def test_each_version_so_far_passes_as_a_change_to_the_one_before(self):
        added = {1: ['export _opxy_device_identity', '_opxy_device_identity'],
                 2: ['export sdk_player_state_track', 'sdk_player_state_track', 'player/Players.hpp PlayerSavedMore']}
        for minor, names in added.items():
            minors = interface.MINORS[:minor + 1]
            document = {'abi': (1, minor), 'exports': xymod.EXPORT_NAMES[:minors[-1]['exports']]}
            loadable_abi.verify_minors(document, minors, minors[:-1], names)
        with self.assertRaisesRegex(ValueError, 'PlayerSavedMore'):
            shown = {name: by for name, by in minors[-1]['shown'].items() if name != names[-1]}
            loadable_abi.verify_minors(document, [*minors[:-1], {**minors[-1], 'shown': shown}], minors[:-1], names)


if __name__ == '__main__':
    unittest.main()
