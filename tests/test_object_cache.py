"""Kept compiled units (tooling/object_cache.py): keyed on everything that decides a unit's files, copied back only
whole and unchanged, bounded, and never used by a package's verification rebuild."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest
from unittest import mock

from off_path_code import toolchain
from tooling import native, object_cache
from tooling.pipeline import tool_paths


class Seen:
    """object_cache's view of a compile without a compiler: the preprocessor's text and the tools' identities."""

    def __init__(self, test, text=b'int unit;\n'):
        self.text = text
        cache = tempfile.TemporaryDirectory()
        test.addCleanup(cache.cleanup)
        self.folder = Path(cache.name)
        for patch in (mock.patch.dict(os.environ, {object_cache.VARIABLE: str(self.folder)}),
                      mock.patch.object(object_cache, 'compiler_identity', lambda cxx: {'bin/g++': 'pinned'}),
                      mock.patch.object(object_cache, 'file_identity', lambda path: 'assembler ' + str(path)),
                      mock.patch.object(object_cache.subprocess, 'run', self.run)):
            patch.start()
            test.addCleanup(patch.stop)

    def run(self, command, **options):
        return subprocess.CompletedProcess(command, 0, self.text, b'')

    def unit(self, flags=('-O2',), hot=None, assembler='as'):
        return object_cache.Unit('g++', assembler, list(flags), 'unit.cpp', '.', hot)


def written(folder, name='unit', **files):
    folder.mkdir(parents=True, exist_ok=True)
    for suffix, data in files.items():
        (folder / f'{name}.{suffix}').write_bytes(data)
    return folder / f'{name}.o'


class Keys(unittest.TestCase):
    def test_off_without_the_variable(self):
        with mock.patch.dict(os.environ, {object_cache.VARIABLE: ''}):
            unit = object_cache.Unit('g++', 'as', [], 'unit.cpp', '.', None)
        self.assertIsNone(unit.key)
        self.assertEqual(unit.restore('x.o'), (False, None))

    def test_the_key_follows_every_input(self):
        seen = Seen(self)
        key = seen.unit().key
        self.assertEqual(seen.unit().key, key)
        self.assertNotEqual(seen.unit(flags=('-O1',)).key, key)
        self.assertNotEqual(seen.unit(hot=('render',)).key, key)
        self.assertNotEqual(seen.unit(assembler='other-as').key, key)
        with mock.patch.dict(os.environ, {'GCC_EXEC_PREFIX': 'elsewhere'}):
            self.assertNotEqual(seen.unit().key, key)
        # A header's change, a macro or a path the unit expands: the preprocessor's text differs (with no reads kept,
        # as Reads tells unchanged units apart: Reads below).
        seen.text = b'int unit = 1;\n'
        for record in (seen.folder / object_cache.READS).rglob('*.json'):
            record.unlink()
        self.assertNotEqual(seen.unit().key, key)

    def test_verification_preprocesses_despite_recorded_reads(self):
        seen = Seen(self)
        key = seen.unit().key
        calls = []
        real = seen.run
        seen.run = lambda command, **options: (calls.append(command), real(command, **options))[1]
        with mock.patch.object(object_cache.subprocess, 'run', seen.run):
            self.assertEqual(seen.unit().key, key)
            self.assertEqual(calls, [])  # its reads gave the key
            with object_cache.verifying():
                self.assertEqual(seen.unit().key, key)
            self.assertEqual(len(calls), 1)

    def test_an_unreviewed_compiler_or_a_failed_preprocess_keeps_nothing(self):
        seen = Seen(self)
        with mock.patch.object(object_cache, 'compiler_identity', lambda cxx: None):
            self.assertIsNone(seen.unit().key)
        seen.run = lambda command, **options: subprocess.CompletedProcess(command, 1, b'', b'error')
        with mock.patch.object(object_cache.subprocess, 'run', seen.run):
            self.assertIsNone(seen.unit().key)

    def test_verification_compiles_again_only_what_no_verification_proved(self):
        seen = Seen(self)
        work = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(work, ignore_errors=True))
        unit = seen.unit()
        unit.keep(written(work / 'fresh', o=b'object', s=b'asm'))
        # The build kept it; its verification compiles it again, finds the entry equal, then proves it.
        with object_cache.verifying() as tally:
            again = seen.unit()
            self.assertEqual(again.restore(written(work / 'v1', o=b'x')), (False, None))
            again.keep(written(work / 'v1', o=b'object', s=b'asm'))
        self.assertEqual(tally.passed(), (1, 0))
        self.assertTrue(object_cache.proven(unit.place))
        # A later verification takes the proven entry.
        with object_cache.verifying() as tally:
            self.assertEqual(seen.unit().restore(written(work / 'v2', o=b'x')), (True, None))
        self.assertEqual(tally.passed(), (0, 1))
        # An entry changed after it was proven is no longer proven.
        meta = unit.place / 'meta.json'
        meta.write_text(meta.read_text(encoding='utf-8') + ' ', encoding='utf-8')
        self.assertFalse(object_cache.proven(unit.place))

    def test_a_stale_entry_fails_verification_and_is_never_proven(self):
        seen = Seen(self)
        work = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(work, ignore_errors=True))
        # Kept by a build (a unit the package may not even link), stale: a fresh compile gives other bytes.
        stale = seen.unit(flags=('-O1',))
        stale.keep(written(work / 'old', o=b'stale'))
        with object_cache.verifying() as tally:
            fresh = seen.unit(flags=('-O1',))
            self.assertEqual(fresh.restore(written(work / 'v', o=b'x')), (False, None))
            with self.assertRaisesRegex(ValueError, 'differs from a fresh compile'):
                fresh.keep(written(work / 'v', o=b'fresh'))
        self.assertEqual(tally.matched, {})
        self.assertFalse(object_cache.proven(stale.place))
        # One verification at a time.
        with object_cache.verifying(), self.assertRaisesRegex(ValueError, 'one|One'):
            with object_cache.verifying():
                pass
        import inspect
        source = inspect.getsource(native.verification)
        self.assertIn("object_cache.verifying() as tally:", source)

    def test_the_reviewed_compiler_files_are_its_identity(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            pins = {'bin/g++': None, 'libexec/cc1plus': None}
            for relative in pins:
                (root / relative).parent.mkdir(parents=True, exist_ok=True)
                (root / relative).write_bytes(relative.encode())
                pins[relative] = object_cache.file_digest(root / relative)
            with mock.patch.object(object_cache, 'host_pins', lambda kind: (pins, '')):
                self.assertEqual(object_cache.compiler_identity(root / 'bin/g++'), pins)
                (root / 'libexec/cc1plus').write_bytes(b'another compiler')
                self.assertIsNone(object_cache.compiler_identity(root / 'bin/g++'))


class Entries(unittest.TestCase):
    def test_a_kept_unit_comes_back_byte_for_byte(self):
        seen = Seen(self)
        work = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(work, ignore_errors=True))
        obj = written(work / 'fresh', o=b'\x7fELF object', s=b'.text\n', su=b'unit.cpp:1:5:f\t0\tstatic\n')
        unit = seen.unit(hot=('f',))
        self.assertEqual(unit.restore(work / 'none.o'), (False, None))
        unit.keep(obj, ({'f'}, {'f', 'g'}))
        again = written(work / 'again', o=b'stale', s=b'stale', su=b'stale')
        restored, found = seen.unit(hot=('f',)).restore(again)
        self.assertTrue(restored)
        self.assertEqual(found, ({'f'}, {'f', 'g'}))
        for suffix in ('o', 's', 'su'):
            self.assertEqual((work / 'again' / f'unit.{suffix}').read_bytes(), (work / 'fresh' / f'unit.{suffix}').read_bytes())
        # A unit without a stack-usage file comes back without one.
        bare = written(work / 'bare', o=b'obj', s=b'asm')
        other = seen.unit(flags=('-O3',))
        other.keep(bare)
        target = written(work / 'target', o=b'x', s=b'x', su=b'left over')
        self.assertEqual(other.restore(target), (True, None))
        self.assertFalse((work / 'target/unit.su').exists())

    def test_a_changed_entry_is_not_used(self):
        seen = Seen(self)
        work = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(work, ignore_errors=True))
        unit = seen.unit()
        unit.keep(written(work / 'fresh', o=b'object', s=b'asm', su=b'su'))
        (unit.place / 'unit.o').write_bytes(b'tampered')
        self.assertEqual(seen.unit().restore(written(work / 'again', o=b'x')), (False, None))
        # A damaged entry is removed, so the next fresh compile keeps the unit again.
        self.assertFalse(unit.place.exists())
        unit.keep(written(work / 'fresh', o=b'object', s=b'asm', su=b'su'))
        self.assertEqual(seen.unit().restore(written(work / 'third', o=b'x')), (True, None))

    def test_a_unit_whose_assembly_reads_a_file_is_never_kept(self):
        seen = Seen(self)
        work = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(work, ignore_errors=True))
        unit = seen.unit()
        unit.keep(written(work / 'fresh', o=b'object', s=b'.incbin "table.bin"\n'))
        self.assertFalse(unit.place.exists())

    def test_a_cache_is_trimmed_at_most_hourly(self):
        with tempfile.TemporaryDirectory() as temporary, mock.patch.object(object_cache, '_used', {temporary}), \
                mock.patch.object(object_cache, 'trim') as trim:
            object_cache.trim_used(now=time.time())
            object_cache.trim_used(now=time.time() + 60)
            self.assertEqual(trim.call_count, 1)
            object_cache.trim_used(now=time.time() + object_cache.TRIM_EVERY + 60)
            self.assertEqual(trim.call_count, 2)

    def test_trim_bounds_count_bytes_and_age_and_clears_stopped_builds(self):
        with tempfile.TemporaryDirectory() as temporary:
            cache = Path(temporary)
            now = time.time()
            for index in range(5):
                place = cache / f'{index:02d}' / f'{index:02d}key'
                place.mkdir(parents=True)
                (place / 'unit.o').write_bytes(b'x' * 100)
                (place / 'meta.json').write_text(json.dumps({}), encoding='utf-8')
                os.utime(place / 'meta.json', (now - index * 10, now - index * 10))
            stale = cache / '00' / 'k.1.2.tmp'
            stale.mkdir()
            os.utime(stale, (now - 2 * object_cache.STALE, now - 2 * object_cache.STALE))
            fresh = cache / '00' / 'k.3.4.tmp'
            fresh.mkdir()
            self.assertEqual(object_cache.trim(cache, max_entries=4, max_bytes=10 ** 6, max_age=10 ** 6, now=now),
                             (4, 4 * (100 + 2)))
            self.assertFalse((cache / '04' / '04key').exists())  # the least recently used
            self.assertFalse(stale.exists())
            self.assertTrue(fresh.exists())  # another build's, still running
            self.assertEqual(object_cache.trim(cache, max_entries=10, max_bytes=2 * 102, max_age=10 ** 6, now=now)[0], 2)
            self.assertEqual(object_cache.trim(cache, max_entries=10, max_bytes=10 ** 6, max_age=5, now=now)[0], 1)
            self.assertTrue((cache / '00' / '00key').exists())

    def test_the_limits_can_be_set(self):
        with mock.patch.dict(os.environ, {'OPXY_BUILD_CACHE_MAX_BYTES': '1000', 'OPXY_BUILD_CACHE_MAX_ENTRIES': '7',
                                          'OPXY_BUILD_CACHE_MAX_DAYS': '2'}):
            self.assertEqual(object_cache.limits(), (1000, 7, 2 * 86400))


@unittest.skipUnless(toolchain(), 'OPXY_TEST_COMPILER names no pinned Blackfin compiler')
class WithTheCompiler(unittest.TestCase):
    """The pinned compiler: a kept unit equals a fresh compile byte for byte, and a header's change is a new unit."""

    def test_kept_units_equal_fresh_ones(self):
        compiler = toolchain()
        gcc, tools = native.compiler_paths(compiler), tool_paths(compiler / 'bin')
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            source = work / 'src' / 'unit.cpp'
            source.parent.mkdir()
            (source.parent / 'value.hpp').write_text('#define VALUE 3\n', encoding='utf-8')
            source.write_text('#include "value.hpp"\nint read_value(int x) { return x * VALUE; }\n', encoding='utf-8')

            def compiled(name, cache):
                folder = work / name
                folder.mkdir()
                with mock.patch.dict(os.environ, {object_cache.VARIABLE: str(work / 'cache') if cache else ''}):
                    native.compile_cxx(gcc['cxx'], tools['as'], str(source), folder / 'unit.o')
                return {p.name: p.read_bytes() for p in folder.iterdir()}

            fresh = compiled('fresh', False)
            first = compiled('first', True)
            kept = compiled('kept', True)
            self.assertEqual(sorted(fresh), ['unit.o', 'unit.s', 'unit.su'])
            self.assertEqual(first, fresh)
            self.assertEqual(kept, fresh)
            self.assertEqual(len(list((work / 'cache').glob('*/*/meta.json'))), 1)
            (source.parent / 'value.hpp').write_text('#define VALUE 5\n', encoding='utf-8')
            changed = compiled('changed', True)
            self.assertNotEqual(changed['unit.o'], fresh['unit.o'])
            self.assertEqual(changed, compiled('changed-fresh', False))
            self.assertEqual(len(list((work / 'cache').glob('*/*/meta.json'))), 2)

    def test_reads_give_the_key_until_an_include_could_change(self):
        compiler = toolchain()
        gcc, tools = native.compiler_paths(compiler), tool_paths(compiler / 'bin')
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            source, headers = work / 'src' / 'unit.cpp', work / 'inc'
            source.parent.mkdir()
            headers.mkdir()
            (headers / 'value.hpp').write_text('#define VALUE 3\n', encoding='utf-8')
            source.write_text('#include "value.hpp"\nint read_value(int x) { return x * VALUE; }\n', encoding='utf-8')
            for path in (source, headers / 'value.hpp'):  # older than the build: not edited as it ran (Reads.record)
                os.utime(path, (time.time() - 60, time.time() - 60))
            real, preprocessed = subprocess.run, []

            def run(command, *arguments, **options):
                if '-E' in command:
                    preprocessed.append(command)
                return real(command, *arguments, **options)

            def compiled(name, cache=True):
                folder = work / name
                folder.mkdir()
                preprocessed.clear()
                with mock.patch.dict(os.environ, {object_cache.VARIABLE: str(work / 'cache') if cache else ''}), \
                        mock.patch.object(object_cache.subprocess, 'run', run):
                    native.compile_cxx(gcc['cxx'], tools['as'], str(source), folder / 'unit.o', [headers])
                return (folder / 'unit.o').read_bytes(), len(preprocessed)

            first, ran = compiled('first')
            self.assertEqual(ran, 1)
            # Nothing it read changed: its key comes from its reads, without the preprocessor.
            self.assertEqual(compiled('again'), (first, 0))
            # A header beside the unit now shadows the included one: the folder's names changed, so it preprocesses.
            (source.parent / 'value.hpp').write_text('#define VALUE 7\n', encoding='utf-8')
            shadowed, ran = compiled('shadowed')
            self.assertEqual(ran, 1)
            self.assertNotEqual(shadowed, first)
            self.assertEqual(shadowed, compiled('shadowed-fresh', cache=False)[0])
            # An included header's contents changed.
            (source.parent / 'value.hpp').write_text('#define VALUE 9\n', encoding='utf-8')
            changed, ran = compiled('changed')
            self.assertEqual(ran, 1)
            self.assertEqual(changed, compiled('changed-fresh', cache=False)[0])


class Reads(unittest.TestCase):
    """A unit's reads (object_cache.Reads): its key while every file it read and every folder an include is looked up in
    are unchanged; never recorded when a source changed as the preprocessor ran."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        (self.work / 'src').mkdir()
        (self.work / 'inc').mkdir()
        self.header = self.work / 'inc' / 'a.hpp'
        self.header.write_text('one', encoding='utf-8')
        self.reads = lambda: object_cache.Reads(self.work / 'cache', {'flags': []}, self.work / 'src',
                                                ['-I' + str(self.work / 'inc')])
        object_cache._names.clear()
        self.addCleanup(object_cache._names.clear)

    def test_a_recorded_key_comes_back_while_reads_and_names_stand(self):
        self.reads().record('k', [str(self.header)], time.time() + 5)
        self.assertEqual(self.reads().key(), 'k')
        self.header.write_text('two', encoding='utf-8')
        self.assertIsNone(self.reads().key())

    def test_same_size_edit_within_one_clock_tick_changes_the_key(self):
        stamp = self.header.stat().st_mtime_ns
        with mock.patch.object(time, 'time_ns', return_value=stamp):
            self.reads().record('k', [str(self.header)], time.time() + 5)
            self.assertEqual(self.reads().key(), 'k')
            self.header.write_text('two', encoding='utf-8')
            os.utime(self.header, ns=(stamp, stamp))
            self.assertIsNone(self.reads().key())

    def test_a_new_file_in_an_include_folder_drops_it(self):
        self.reads().record('k', [str(self.header)], time.time() + 5)
        (self.work / 'inc' / 'b.hpp').write_text('', encoding='utf-8')
        object_cache._names.clear()  # a new process lists the folders again
        self.assertIsNone(self.reads().key())
        # The unit's own folder is listed each time, but for the files a compile writes there.
        self.reads().record('k', [str(self.header)], time.time() + 5)
        (self.work / 'src' / 'unit.o').write_bytes(b'')
        self.assertEqual(self.reads().key(), 'k')
        (self.work / 'src' / 'a.hpp').write_text('', encoding='utf-8')
        self.assertIsNone(self.reads().key())

    def test_a_source_edited_while_it_was_read_is_not_recorded(self):
        self.reads().record('k', [str(self.header)], began=os.stat(self.header).st_mtime)
        self.assertIsNone(self.reads().key())

    def test_observers_hear_the_reads(self):
        heard = []
        self.reads().record('k', [str(self.header)], time.time() + 5)
        with mock.patch.object(object_cache, 'read_observers', [lambda cwd, files: heard.append(files)]):
            self.reads().key()
        self.assertEqual(heard, [[os.path.normpath(str(self.header))]])


class Known(unittest.TestCase):
    def test_a_check_known_passed_is_known_until_trimmed(self):
        with tempfile.TemporaryDirectory() as cache, mock.patch.dict(os.environ, {object_cache.VARIABLE: cache}):
            self.assertFalse(object_cache.known('check', 'a'))
            object_cache.learn('check', 'a')
            self.assertTrue(object_cache.known('check', 'a'))
            self.assertFalse(object_cache.known('check', 'b'))
            object_cache.trim(cache, max_age=0, now=time.time() + 10)
            self.assertFalse(object_cache.known('check', 'a'))
        with mock.patch.dict(os.environ, {object_cache.VARIABLE: ''}):
            object_cache.learn('check', 'a')
            self.assertFalse(object_cache.known('check', 'a'))


class Remembered(unittest.TestCase):
    def test_a_result_is_kept_by_its_facts_and_files(self):
        with tempfile.TemporaryDirectory() as cache, tempfile.TemporaryDirectory() as folder, \
                mock.patch.dict(os.environ, {object_cache.VARIABLE: cache}):
            (Path(folder) / 'in').write_text('one', encoding='utf-8')
            calls = []

            def compute():
                calls.append(1)
                return {'plan': (1, 2), 'calls': len(calls)}
            first = object_cache.remembered({'kind': 'x'}, folder, ['in'], compute)
            self.assertEqual(object_cache.remembered({'kind': 'x'}, folder, ['in'], compute), first)
            self.assertEqual(len(calls), 1)
            self.assertEqual(first['plan'], (1, 2))  # pickled: tuples stay tuples
            object_cache.remembered({'kind': 'y'}, folder, ['in'], compute)
            (Path(folder) / 'in').write_text('two', encoding='utf-8')
            object_cache.remembered({'kind': 'x'}, folder, ['in'], compute)
            self.assertEqual(len(calls), 3)
            # A damaged result is computed again.
            for result in Path(cache).rglob(object_cache.RESULT):
                result.write_bytes(b'damaged')
            object_cache.remembered({'kind': 'x'}, folder, ['in'], compute)
            self.assertEqual(len(calls), 4)
            # A kept result that no longer stands is computed again and replaces it.
            stands = lambda kept: kept['calls'] != 4
            self.assertEqual(object_cache.remembered({'kind': 'x'}, folder, ['in'], compute, stands)['calls'], 5)
            self.assertEqual(object_cache.remembered({'kind': 'x'}, folder, ['in'], compute, stands)['calls'], 5)
            self.assertEqual(len(calls), 5)


if __name__ == '__main__':
    unittest.main()
