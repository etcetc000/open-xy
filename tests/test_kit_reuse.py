"""A personal kit export kept and reused whole (tooling/kit_reuse.py): kept only with every input seen, reused only
when each is unchanged, copied back exactly, checked again, and bounded."""
import argparse
import contextlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

from tooling import browser_kit, kit_reuse
from tooling.pipeline import ROOT


class Rules(unittest.TestCase):
    def test_make_rules_are_read_as_files(self):
        text = 'unit.o: unit.cpp a/b.hpp \\\n  C:/sdk/include/opxy/x.hpp with\\ space.h\n'
        self.assertEqual(kit_reuse.dependencies(text, 'work'),
                         [os.path.join('work', 'unit.cpp'), os.path.join('work', 'a/b.hpp'), 'C:/sdk/include/opxy/x.hpp',
                          os.path.join('work', 'with space.h')])

    def test_a_windows_command_line_is_split_back(self):
        for argv in (['g++', '-O2', '-IC:\\Program Files\\sdk', 'a b.cpp', '-DX="1"', 'C:\\dir\\', '', 'x\\\\"y'],
                     ['node', 'C:\\tools\\check.mjs', '{"a": [1, 2]}', 'tab\there']):
            self.assertEqual(kit_reuse.command_line_arguments(subprocess.list2cmdline(argv)), argv)

    def test_a_compile_becomes_a_dependency_query(self):
        self.assertEqual(kit_reuse.query_arguments(['g++', '-O2', '-S', 'a.cpp', '-o', 'a.s', '-fstack-usage'], False),
                         ['g++', '-O2', 'a.cpp', '-fstack-usage', '-M'])
        self.assertEqual(kit_reuse.query_arguments(['clang++', '-O2', 'a.cpp', 'b.cpp', '-o', 'e.wasm', '-Wl,--no-entry'],
                                                   True),
                         ['clang++', '-O2', 'a.cpp', 'b.cpp', '-M', '-Wno-unused-command-line-argument'])

    def test_an_assembler_reads_its_includes_and_a_linker_its_scripts(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            (work / 'inc').mkdir()
            (work / 'inc' / 'hook.inc').write_text('.macro hook\n.endm\n', encoding='utf-8')
            (work / 'unit.s').write_text('.include "hook.inc"\n.text\n', encoding='utf-8')
            (work / 'base.ld').write_text('SECTIONS {}\n', encoding='utf-8')
            (work / 'main.ld').write_text('INCLUDE base.ld\n', encoding='utf-8')
            (work / 'a.o').write_bytes(b'object')
            trace = kit_reuse.Trace(work / 'out', [work])
            trace.assemble(['as', '-mcpu=bf707', '-I', str(work / 'inc'), '-o', str(work / 'unit.o'), 'unit.s'], str(work))
            trace.binary(['ld', '-T', 'main.ld', 'a.o', '-o', 'out/module.elf'], str(work))
            read = {Path(p).name for p in trace.files}
            self.assertEqual(read, {'unit.s', 'hook.inc', 'main.ld', 'base.ld', 'a.o'})
            self.assertFalse(trace.refusals)
            (work / 'missing.s').write_text('.include "nowhere.inc"\n', encoding='utf-8')
            trace.assemble(['as', 'missing.s'], str(work))
            self.assertTrue(any('nowhere.inc' in r for r in trace.refusals))


class Preprocessed(unittest.TestCase):
    def test_a_kept_units_preprocessed_text_names_its_headers(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary).resolve()
            (work / 'unit.cpp').write_text('#include "a b.hpp"\n', encoding='utf-8')
            (work / 'a b.hpp').write_text('int x;\n', encoding='utf-8')
            trace = kit_reuse.Trace(work / 'out', [work])
            trace.drivers['g++'] = {'version': 'gcc'}
            command = ['g++', '-O2', '-E', 'unit.cpp']
            trace.compile('g++', command, str(work), None)
            self.assertEqual(len(trace.pending), 1)
            # Without its text the export is not kept.
            self.assertIn('1 preprocessed units whose text never came', trace.report()['refusals'][0])
            # report() also records modules already loaded by the test runner.
            before = set(trace.files)
            header = str(work / 'a b.hpp').replace('\\', '\\\\').encode()
            text = b'# 1 "unit.cpp"\n# 1 "<built-in>"\n# 1 "' + header + b'" 1\nint x;\n'
            with mock.patch.object(kit_reuse.shutil, 'which', lambda name, path=None: name):
                trace.preprocessed(command, work, text)
            self.assertEqual(trace.pending, set())
            expected = {kit_reuse.normal(work / name) for name in ('unit.cpp', 'a b.hpp')}
            self.assertEqual(set(trace.files), before | expected)
            # The compile after it asks nothing more.
            with mock.patch.object(kit_reuse.subprocess, 'run') as run:
                trace.compile('g++', ['g++', '-O2', '-S', 'unit.cpp', '-o', 'unit.s'], str(work), None)
            run.assert_not_called()


class Export:
    """A stand-in export: reads a collection file, asks git, starts a check, writes a kit and a page."""

    def __init__(self, test):
        temporary = tempfile.TemporaryDirectory()
        test.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name).resolve()
        self.machine = self.work / 'machine'
        self.machine.mkdir()
        (self.machine / 'engine.cpp').write_text('// one\n', encoding='utf-8')
        self.kept = self.work / 'kept'
        self.runs = 0

    def store(self):
        return kit_reuse.Store(self.kept, {'stock_os': 'stock'}, [self.machine])

    def run(self, out, during=None):
        """The export into out, traced: returns why it was not kept, or None."""
        store = self.store()
        out.mkdir()
        store.start(out)
        self.runs += 1
        source = (self.machine / 'engine.cpp').read_text(encoding='utf-8')
        subprocess.run(['git', 'rev-parse', '--is-inside-work-tree'], cwd=ROOT, capture_output=True, check=True)
        (out / 'kit.json').write_text(json.dumps({'source': source}), encoding='utf-8')
        kit_reuse.check([sys.executable, '-c', 'import sys, pathlib; sys.exit(not pathlib.Path(sys.argv[1]).is_file())',
                         str(out / 'kit.json')], cwd=ROOT, check=True)
        if during:
            during()
        with kit_reuse.untraced():
            (out / 'builder.pending.html').write_text('<html>', encoding='utf-8')
        return store.keep(out, store.stop())


class Reuse(unittest.TestCase):
    def test_a_kept_export_is_reused_only_while_its_inputs_are_unchanged(self):
        export = Export(self)
        self.assertIsNone(export.run(export.work / 'first'))
        store = export.store()
        kept = store.lookup()
        self.assertIsNotNone(kept)
        out = export.work / 'second'
        out.mkdir()
        entry = store.restore(kept, out)
        self.assertEqual(sorted(p.name for p in out.iterdir()), ['kit.json'])  # the page is written again
        self.assertEqual((out / 'kit.json').read_bytes(), (export.work / 'first' / 'kit.json').read_bytes())
        self.assertEqual(entry['checks'][0]['command'][-1], '{out}/kit.json')
        kit_reuse.run_checks(entry, out)
        (out / 'kit.json').unlink()
        with self.assertRaisesRegex(ValueError, 'A check of the reused export failed'):
            kit_reuse.run_checks(entry, out)
        # A machine file changed, or one added (a file the export may only have asked about): not reused.
        (export.machine / 'engine.cpp').write_text('// two\n', encoding='utf-8')
        self.assertIsNone(export.store().lookup())
        (export.machine / 'engine.cpp').write_text('// one\n', encoding='utf-8')
        self.assertIsNotNone(export.store().lookup())
        (export.machine / 'hot-functions.json').write_text('[]', encoding='utf-8')
        self.assertIsNone(export.store().lookup())
        (export.machine / 'hot-functions.json').unlink()
        # Other arguments are another context.
        self.assertIsNone(kit_reuse.Store(export.kept, {'stock_os': 'other'}, [export.machine]).lookup())
        self.assertIsNotNone(export.store().lookup())

    def test_a_changed_copy_is_refused(self):
        export = Export(self)
        self.assertIsNone(export.run(export.work / 'first'))
        store = export.store()
        kept = store.lookup()
        (kept / 'files' / 'kit.json').write_text('{}', encoding='utf-8')
        out = export.work / 'second'
        out.mkdir()
        with self.assertRaisesRegex(kit_reuse.Damaged, 'differs from its record'):
            store.restore(kept, out)

    def test_nothing_is_kept_when_an_input_changes_or_cannot_be_seen(self):
        export = Export(self)
        edit = lambda: (export.machine / 'engine.cpp').write_text('// edited\n', encoding='utf-8')
        self.assertEqual(export.run(export.work / 'edited', edit), 'an input changed during the export')
        unknown = lambda: subprocess.run([sys.executable, '-c', 'pass'], check=True)
        self.assertIn('a program it cannot read through', export.run(export.work / 'unknown', unknown))
        self.assertIsNone(export.store().lookup())

    def test_trim_keeps_the_newest_per_context(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            now = time.time()
            for index in range(kit_reuse.MAX_ENTRIES + 2):
                place = folder / 'context' / f'entry{index}'
                place.mkdir(parents=True)
                (place / 'entry.json').write_text('{}', encoding='utf-8')
                os.utime(place / 'entry.json', (now - index, now - index))
            old = folder / 'other' / 'old'
            old.mkdir(parents=True)
            (old / 'entry.json').write_text('{}', encoding='utf-8')
            os.utime(old / 'entry.json', (now - kit_reuse.MAX_AGE - 1,) * 2)
            kit_reuse.trim(folder, now=now)
            self.assertEqual(sorted(p.name for p in (folder / 'context').iterdir()),
                             [f'entry{i}' for i in range(kit_reuse.MAX_ENTRIES)])
            self.assertFalse(old.exists())
            with mock.patch.object(kit_reuse, 'MAX_BYTES', 4):
                kit_reuse.trim(folder, now=now)
            self.assertEqual(sorted(p.name for p in (folder / 'context').iterdir()), ['entry0', 'entry1'])


class Command(unittest.TestCase):
    def test_reuse_is_for_personal_kits(self):
        error = io.StringIO()
        with contextlib.redirect_stderr(error), self.assertRaises(SystemExit):
            browser_kit.main(['--stock-os', 'stock', '--out', 'out', '--reuse', 'kept'])
        self.assertIn('--reuse applies to personal kits', error.getvalue())

    def test_the_arguments_are_matched_without_the_output(self):
        args = argparse.Namespace(out='a', overwrite=True, reuse=Path('kept'), stock_os=str(ROOT / 'sdk.py'),
                                  machine=[ROOT / 'tooling'], preview_cxx='no-such-compiler', personal=True)
        self.assertEqual(browser_kit.reuse_arguments(args),
                         {'machine': [str((ROOT / 'tooling').resolve())], 'personal': True,
                          'preview_cxx': 'no-such-compiler', 'stock_os': str((ROOT / 'sdk.py').resolve())})


if __name__ == '__main__':
    unittest.main()
