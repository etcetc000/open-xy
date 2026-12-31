"""Which machines a native module links when the collection doesn't fit at once."""
from pathlib import Path
from types import SimpleNamespace
import shlex
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from tooling import native
from tooling.native.link import run_linker

FM, MACRO, BIG, SMALL = (SimpleNamespace(id=i) for i in ('fm2op', 'macroosc', 'big', 'small'))
PAGE, MASTER = (SimpleNamespace(id=i, sample_studio=False, capabilities=()) for i in ('page', 'master'))


class LinkerArguments(unittest.TestCase):
    def test_small_link_keeps_direct_arguments(self):
        command = ['ld', '-T', 'a script.ld', '-Map=module.map', '-o', 'module.elf', 'one.o']
        with patch.object(subprocess, 'check_output') as invoke:
            run_linker('.', command)
        self.assertEqual(invoke.call_args.args[0], command)

    def test_large_link_preserves_arguments_and_cleans_up_after_failure(self):
        prefix = ['ld', '-T', 'a script.ld', '-Map=module.map', '-o', 'module.elf']
        inputs = [f'--defsym=machine_{i}=0x1' for i in range(1800)]
        inputs += ['a folder/one.o', r'sdk\two.o', 'a"b.o', 'one.o', 'one.o']
        with tempfile.TemporaryDirectory(prefix='link test ') as folder:
            def inspect(args, **options):
                self.assertEqual(options['cwd'], folder)
                self.assertEqual(args[:-1], prefix)
                self.assertTrue(args[-1].startswith('@'))
                contents = Path(args[-1][1:]).read_text(encoding='utf-8')
                self.assertEqual(shlex.split(contents), inputs)
                raise subprocess.CalledProcessError(1, args, output='overflow')

            with patch.object(subprocess, 'check_output', side_effect=inspect):
                with self.assertRaises(subprocess.CalledProcessError) as result:
                    run_linker(folder, prefix + inputs)
            self.assertEqual(result.exception.output, 'overflow')
            self.assertEqual(list(Path(folder).iterdir()), [])


def linked(machines, too_big, extensions=()):
    """linked_machines with GNU ld replaced: a selection overflows when too_big says so.
    Each call lists its machines, then its extensions as 'extension:<id>'."""
    calls = []
    collection = native.Collection(machines, extensions)

    def link(_directory, _tools, _profile, _definitions, machines_, selected, name='module', runtime_members=(),
             chosen_extensions=None):
        chosen = native.extensions_of(native.subset(machines_, selected, chosen_extensions))
        ids = [m.id for m in selected] + ['extension:' + e.id for e in chosen]
        calls.append((ids, name))
        return '2100.0 of 2032 KiB' if too_big(ids) else None
    with patch.object(native, 'link', link):
        return native.linked_machines(Path('unused'), {}, {}, collection, {}), calls


class LinkedMachines(unittest.TestCase):
    def test_a_collection_that_fits_links_everything_once(self):
        machines = [FM, MACRO, BIG, SMALL]
        result, calls = linked(machines, lambda ids: False)
        self.assertEqual(result, machines)
        self.assertEqual(calls, [(['fm2op', 'macroosc', 'big', 'small'], 'module')])

    def test_otherwise_it_links_the_official_machines_once_each_other_fits_on_its_own(self):
        result, calls = linked([FM, BIG, MACRO, SMALL], lambda ids: len(ids) == 4)
        self.assertEqual(result, [FM, MACRO])
        self.assertEqual(calls[1:], [(['big'], 'fit'), (['small'], 'fit'), (['fm2op', 'macroosc'], 'module')])

    def test_a_machine_needs_not_fit_beside_the_official_ones(self):
        result, _calls = linked([FM, MACRO, BIG, SMALL], lambda ids: 'big' in ids and len(ids) > 1)
        self.assertEqual(result, [FM, MACRO])

    def test_a_machine_too_big_on_its_own_fails_by_name(self):
        with self.assertRaisesRegex(ValueError, 'big exceeds the shared module memory on its own, 2100.0 of 2032 KiB'):
            linked([FM, MACRO, BIG, SMALL], lambda ids: 'big' in ids)

    def test_each_machine_fits_alone_and_each_extension_beside_the_official_machines(self):
        # Extensions are chosen like machines: a big machine needn't fit beside them.
        result, calls = linked([FM, MACRO, BIG], lambda ids: len(ids) > 4, [PAGE, MASTER])
        self.assertEqual(list(result), [FM, MACRO])
        self.assertEqual(list(result.extensions), [PAGE, MASTER])
        self.assertEqual(calls[1:], [(['big'], 'fit'),
                                     (['fm2op', 'macroosc', 'extension:page'], 'fit'),
                                     (['fm2op', 'macroosc', 'extension:master'], 'fit'),
                                     (['fm2op', 'macroosc', 'extension:page', 'extension:master'], 'module')])

    def test_buffered_units_keep_their_loader_in_each_fit_link(self):
        cpu = SimpleNamespace(id='cpu', sample_studio=False, capabilities=('l2_loader', 'l2_wide', 'l2_data'))
        result, calls = linked([FM, MACRO, BIG], lambda ids: len(ids) > 4, [PAGE, cpu])
        self.assertEqual(list(result), [FM, MACRO])
        self.assertEqual(calls[1:], [(['big', 'extension:cpu'], 'fit'),
                                     (['fm2op', 'macroosc', 'extension:page', 'extension:cpu'], 'fit'),
                                     (['fm2op', 'macroosc', 'extension:cpu'], 'fit'),
                                     (['fm2op', 'macroosc', 'extension:page', 'extension:cpu'], 'module')])

    def test_an_extension_too_big_beside_the_official_ones_fails_by_name(self):
        with self.assertRaisesRegex(ValueError, 'The page extension does not fit beside the official machines'):
            linked([FM, MACRO, SMALL], lambda ids: 'extension:page' in ids, [PAGE])

    def test_official_machines_alone_with_extensions_may_still_overflow_together(self):
        with self.assertRaisesRegex(ValueError, 'The official machines and the extensions exceed'):
            linked([FM, MACRO], lambda ids: len(ids) == 4, [PAGE, MASTER])

    def test_an_extension_whose_file_brings_its_memory_is_left_out_when_all_are_too_much(self):
        lfos = SimpleNamespace(id='lfos', sample_studio=False, capabilities=('multi_lfo',))
        result, calls = linked([FM, MACRO, BIG], lambda ids: len(ids) > 4, [PAGE, MASTER, lfos])
        self.assertEqual((list(result), list(result.extensions)), ([FM, MACRO], [PAGE, MASTER]))
        # It fits beside the official machines, as each extension must.
        self.assertIn((['fm2op', 'macroosc', 'extension:lfos'], 'fit'), calls)
        with self.assertRaisesRegex(ValueError, 'The lfos extension does not fit beside the official machines'):
            linked([FM, MACRO, BIG], lambda ids: 'extension:lfos' in ids, [PAGE, lfos])
        # Kept while there is room, and the others are never left out.
        result, _calls = linked([FM, MACRO, BIG], lambda ids: 'big' in ids and len(ids) > 1, [PAGE, lfos])
        self.assertEqual(list(result.extensions), [PAGE, lfos])
        with self.assertRaisesRegex(ValueError, 'The official machines and the extensions exceed'):
            linked([FM, MACRO], lambda ids: len(ids) > 3, [PAGE, MASTER, lfos])

    def test_a_collection_without_official_machines_must_fit_at_once(self):
        with self.assertRaisesRegex(ValueError, 'Machines exceed the shared module memory, 2100.0 of 2032 KiB'):
            linked([BIG, SMALL], lambda ids: len(ids) == 2)


class AbsentExtensions(unittest.TestCase):
    def test_an_unchosen_extensions_accessors_resolve_to_kit_absent_as_in_the_builder(self):
        page = SimpleNamespace(id='page', master_processor=None, motion=False)
        master = SimpleNamespace(id='master', master_processor={'artwork': 'a.svg'}, motion=False)
        self.assertEqual(native.absent_extension_symbols(page), {'sdk_extension_page_entry': 'kit_absent'})
        self.assertEqual(native.absent_extension_symbols(master), {'sdk_extension_master_entry': 'kit_absent'})
        page.motion = True
        self.assertEqual(native.absent_extension_symbols(page), {'sdk_extension_page_entry': 'kit_absent'})

    def test_a_subset_keeps_every_extension_unless_told_which(self):
        collection = native.Collection([FM, BIG], [PAGE, MASTER])
        self.assertEqual(native.subset(collection, [FM]).extensions, (PAGE, MASTER))
        self.assertEqual(native.subset(collection, [FM], (MASTER,)).extensions, (MASTER,))
        self.assertEqual(native.subset(collection, [FM], ()).extensions, ())


if __name__ == '__main__':
    unittest.main()
