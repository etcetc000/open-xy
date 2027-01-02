"""Only code from an existing SDK header can inherit its style."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from tools import style_check as style


class StyleCheck(unittest.TestCase):
    def test_split_preserves_original_names_and_checks_new_lines(self):
        before = 'void old_name(int count);\nint lower_limit;'
        after = ('/// old_name\nvoid old_name(\n    int count);\n'
                 'void new_name();\nint changed_limit;\nint lower_limit; ///< units\n')
        self.assertEqual(style.new_ranges(before, after), [[4, 5]])
        self.assertEqual(style.new_ranges('void old_name();', 'void old_name_extra();'), [[1, 1]])

    def test_omitted_callback_parameter_name_checks_the_changed_declaration(self):
        old = 'void old_name(int (*callback)(int owner));'
        new = 'void old_name(int (*callback)(int));'
        self.assertEqual(style.new_ranges(old, new), [[1, 1]])
        self.assertEqual(style.new_ranges(old, new.replace('(int)', '(long)')), [[1, 1]])

    def test_callback_type_changes_are_checked(self):
        for before, after in (('unsigned char', 'unsigned long'), ('const Foo', 'const Bar'),
                              ('long long', 'long'), ('int const', 'int')):
            with self.subTest(before=before, after=after):
                declaration = 'void old_name(int (*callback)({}));'
                old, new = declaration.format(before), declaration.format(after)
                self.assertEqual(style.new_ranges(old, new), [[1, 1]])
                self.assertEqual(style.new_ranges(new, old), [[1, 1]])

    def test_new_headers_and_explicit_paths_use_all_checks(self):
        path = 'sdk/include/opxy/ui/Frame.hpp'
        with patch.object(style, 'git', return_value='') as git:
            self.assertEqual(style.split_filter('sdk/include/opxy/New.hpp', 'base'), [])
            self.assertEqual(style.split_filter(path, None), [])
            git.assert_not_called()
            self.assertEqual(style.split_filter(path, 'base'), [])
            git.assert_called_once()

    def test_platform_moves_require_a_same_name_and_original_location(self):
        moves = ('R035\tsdk/platform/opxy-1.2.1/a.cpp\tsdk/platform/opxy-1.2.1/synth/a.cpp\n'
                 'R043\tsdk/platform/opxy-1.2.1/aux_menu.cpp\tsdk/platform/opxy-1.2.1/track/AuxMenu.cpp\n'
                 'R029\tsdk/platform/old.cpp\tsdk/platform/common/new.cpp\n'
                 'R025\tsdk/platform/other/a.cpp\tsdk/platform/new/a.cpp\n')
        with patch.object(style, 'git', return_value=moves):
            self.assertEqual(style.moved_units('base'), {'sdk/platform/opxy-1.2.1/synth/a.cpp',
                                                         'sdk/platform/opxy-1.2.1/track/AuxMenu.cpp'})

    def test_only_the_retired_diagnostic_stub_is_exempt(self):
        name = 'sdk/include/opxy/v1/segments.hpp'
        with TemporaryDirectory() as folder, patch.object(style, 'ROOT', Path(folder)):
            target = Path(folder) / name
            target.parent.mkdir(parents=True)
            text = '#pragma once\n#error "opxy/segments.hpp was removed in SDK 1.0"\n'
            target.write_text(text, encoding='utf-8')
            self.assertTrue(style.retired(name))
            target.write_text(text + 'int something_else;\n', encoding='utf-8')
            self.assertFalse(style.retired(name))
