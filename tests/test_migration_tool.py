"""A migration must be inspectable, repeatable and preserve audio expressions."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from machine_fixtures import fixture
from tooling import migrate
from tooling.migration_map import GUIDE, ROOT, TABLE, markdown, rewrite


class Migration(unittest.TestCase):
    def test_using_declaration_is_manual_in_cpp17(self):
        code = 'using\n ::opxy::player::Add;\nconst auto value = opxy::player::Add;'
        self.assertEqual(rewrite(code), code.replace('= opxy::player::Add', '= opxy::player::UpdateMode::Add'))

    def test_commented_and_multiple_imports_stay_manual(self):
        code = ('using /* event */ opxy::player::Add, opxy::player::Replace;\n'
                'using // source\n ::opxy::player::MidiNote;\n')
        self.assertEqual(rewrite(code + 'auto a = opxy::player::Add;'),
                         code + 'auto a = opxy::player::UpdateMode::Add;')

    def test_guide_and_headers_share_the_table(self):
        self.assertEqual(GUIDE.read_text(encoding='utf-8'), markdown())
        for old, new in TABLE['headers'].items():
            self.assertTrue((ROOT / 'sdk/include' / new).is_file(), new)
            for prefix in ('opxy/', 'opxy/v1/'):
                source = '# include <' + old.replace('opxy/', prefix) + '> // test\r\n'
                self.assertEqual(rewrite(source), '# include <' + new + '> // test\r\n')
        for old, new in TABLE['symbols'].items():
            self.assertEqual(rewrite(old), new)
            self.assertEqual(rewrite(new), new)
            self.assertEqual(rewrite(old + '_extra'), old + '_extra')

    def test_early_v2_headers_use_exact_case(self):
        paths = {p.relative_to(ROOT / 'sdk/include').as_posix() for p in (ROOT / 'sdk/include').rglob('*.hpp')}
        for old, new in TABLE['betaHeaders'].items():
            self.assertIn(new, paths)
            updated = f'#include <{new}>\n'
            self.assertEqual(rewrite(f'#include <{old}>\n'), updated)
            self.assertEqual(rewrite(updated), updated)
            quoted = f'#include "{old}"\n'
            self.assertEqual(rewrite(quoted), quoted)

    def test_include_with_trailing_comments_preserves_the_comments(self):
        for old, new in (('opxy/core/type_traits.hpp', 'opxy/core/TypeTraits.hpp'),
                         ('opxy/q31.hpp', 'opxy/math/Q31.hpp')):
            for comment in (' /* shared */', '/**/ /* second */ // opxy::player::Add',
                            ' /* first\r\n#include <opxy/q31.hpp>\r\nopxy::player::Add */'):
                with self.subTest(old=old, comment=comment):
                    suffix = comment + '\r\n'
                    source = f'#include <{old}>' + suffix + 'auto a = opxy::player::Add;'
                    expected = f'#include <{new}>' + suffix + 'auto a = opxy::player::UpdateMode::Add;'
                    self.assertEqual(rewrite(source), expected)
                    self.assertEqual(rewrite(expected), expected)

    def test_literal_and_ambiguous_tokens_are_untouched(self):
        code = r'''// opxy::draw::stroke
/* next
#include <opxy/q31.hpp>
*/
#define EXAMPLE \
    opxy::player::Add
#include "opxy/q31.hpp"
auto s = R"test(opxy::draw::stroke " opxy::prepare_done) test)test";
const char* literal = "opxy::draw::keep";
auto n = 44'100;
auto p = vendor::opxy::player::Add;
auto dsp = opxy::tone_ratio_q16(x) + sine(x) + (x >> 16);
'''
        self.assertEqual(rewrite(code), code)
        self.assertEqual(rewrite(code + '::opxy::player::Add'), code + '::opxy::player::UpdateMode::Add')

    def test_directives_containing_multiline_tokens(self):
        code = r"""#define X /* comment
opxy::player::Add */ opxy::player::Add
#define Y R"tag(
#include <opxy/q31.hpp>
)tag"
 /* leading comment */ #define Z opxy::player::Add
"""
        self.assertEqual(rewrite(code), code)
        self.assertEqual(rewrite(code + 'opxy::player::Add'), code + 'opxy::player::UpdateMode::Add')

    def test_cli_dry_run_rollback_and_second_pass(self):
        with TemporaryDirectory() as folder, redirect_stdout(io.StringIO()) as output:
            root = shutil.copytree(fixture('probesynth').root, Path(folder) / 'trial')
            source = b'#include <opxy/q31.hpp>\r\nint sample = sine(44100);\r\n'
            for dest in ['helpers.cpp', 'vendor/third.h', 'third_party/library.cpp']:
                file = root / dest
                file.parent.mkdir(exist_ok=True)
                file.write_bytes(source)

            def snapshot():
                return {f: f.read_bytes() for f in root.rglob('*') if f.is_file()}

            args = ['--machine', str(root)]
            before = snapshot()
            self.assertEqual(migrate.main('migrate', [*args, '--dry-run']), 0)
            self.assertEqual(snapshot(), before)
            self.assertIn('DSP or math', output.getvalue())
            self.assertIn('+#include <opxy/math/Q31.hpp>', output.getvalue())
            with patch.object(migrate.parameters, 'editor_copy', side_effect=OSError('write failed')):
                with self.assertRaisesRegex(OSError, 'write failed'):
                    migrate.migrate(root, False, source_edits=True)
            self.assertEqual(snapshot(), before)
            self.assertEqual(migrate.main('migrate', args), 0)
            self.assertEqual((root / 'helpers.cpp').read_bytes(), source.replace(b'opxy/q31.hpp', b'opxy/math/Q31.hpp'))
            for name in ['vendor/third.h', 'third_party/library.cpp', 'machine.json']:
                self.assertEqual((root / name).read_bytes(), before[root / name])
            first = snapshot()
            self.assertEqual(migrate.main('migrate', args), 0)
            self.assertEqual(snapshot(), first)
