"""Definition upgrades, generated headers and one set of caption vectors for all clients."""
from contextlib import redirect_stdout
from copy import deepcopy
from dataclasses import replace
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from machine_fixtures import fixture
from test_cpp_modules import HOST
from tooling import definition_v2, definitions, parameter_math, parameters
from tooling.adapters.registration import default_preset
from tooling.custom_preview import scaffold
from tooling.machines import machine_at
from tooling.machines.versions import V2_VERSION
from tooling.migrate import migrate
from tooling.pipeline import NO_WINDOW, ROOT


def vectors():
    cases = json.loads((ROOT / 'tests/fixtures/captions.json').read_bytes())
    for case in cases:
        p = case['descriptor']
        p.update(id='knob', label='Knob', default=0)
        definition_v2.parameter(p, '/parameters/0', 0, 'synth', False)
    return cases


def run(*args, data=None):
    result = subprocess.run(args, input=data, capture_output=True, text=True, timeout=120,
                            creationflags=NO_WINDOW)
    if result.returncode:
        raise AssertionError(result.stdout + result.stderr + f' (exit {result.returncode})')
    return result.stdout


class Captions(unittest.TestCase):
    def test_python(self):
        for case in vectors():
            with self.subTest(case=case['expected']):
                self.assertEqual(parameters.caption(case['descriptor'], case['word']), case['expected'])

    @unittest.skipUnless(shutil.which('node'), 'Node required')
    def test_browser(self):
        cases = vectors()
        module = (ROOT / 'sdk/browser/controls.mjs').as_uri()
        result = run('node', '--input-type=module', '-e',
                     f"import {{parameterCaption}} from '{module}';"
                     "import {readFileSync} from 'node:fs';"
                     "console.log(JSON.stringify(JSON.parse(readFileSync(0,'utf8')).map("
                     "v=>parameterCaption(v.descriptor,v.word))));", data=json.dumps(cases))
        self.assertEqual(json.loads(result), [v['expected'] for v in cases])

    def test_generated_cpp(self):
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder) / ('test.exe' if os.name == 'nt' else 'test')
            source = exe.with_suffix('.cpp')
            cases = vectors()
            statements = []
            with source.open('w', encoding='utf-8') as out:
                out.write('#include <cstdio>\n')
                for i, case in enumerate(cases):
                    name = f'knob{i}'
                    p = case['descriptor']
                    definition = dict(schema=2, id=name, resources={}, parameters=[p])
                    parameters.write(folder, definition, 'synth')
                    out.write(f'#include <{parameters.include(definition)}>\n')
                    statements.append(f'opxy::parameters::caption({name}::params::kTable[0],'
                                      f'{case["word"]}, text, sizeof(text)); std::puts(text);')
                    word = case['word']
                    if p['mapping']['kind'] == 'enum':
                        choice = parameter_math.choice(word, len(p['choiceIds']))
                        statements.append(f'{{ const opxy::i32 w[] = {{{word}}}; '
                                          f'if (unsigned({name}::params::Values(w).knob()) != {choice}) return 3; }}')
                    elif p.get('samples'):
                        scale = {'cents': 100, 'none': 10000}.get(p['unit'], p['scale'])
                        table = parameter_math.integer_table(p['mapping'], scale)
                        expected = parameter_math.interpolate(word, table)
                        getter = 'knobCentiCents' if p['unit'] == 'cents' else 'knobMapped'
                        statements.append(f'{{ const opxy::i32 w[] = {{{word}}}; '
                                          f'if ({name}::params::Values(w).{getter}() != {expected} || '
                                          f'{name}::params::Values::kKnobScale != {scale}) return 4; }}')
                for i, ids in enumerate([('gain', 'k-gain-scale'), ('k-gain-scale', 'gain')]):
                    name = f'collision{i}'
                    knob = next(v['descriptor'] for v in cases if 'samples' in v['descriptor'])
                    controls = [dict(knob, id=k, unit='none') for k in ids]
                    definition = dict(schema=2, id=name, resources={}, parameters=controls)
                    parameters.write(folder, definition, 'synth')
                    out.write(f'#include <{parameters.include(definition)}>\n')
                # An explicitly blank alternate owns its column. A gap has no column.
                gap = dict(absent=True)
                blanks = dict(schema=2, id='blanks', resources={},
                              parameters=[gap] * 4 + [dict(gap, control=2), gap])
                parameters.write(folder, blanks, 'synth')
                out.write(f'#include <{parameters.include(blanks)}>\n')
                statements.append('if (blanks::params::kTable[4].position != 2 || '
                                  'blanks::params::kTable[5].position < 4) return 5;')
                for name in ('probesynth', 'probefx', 'probeplayer', 'probesample', 'probekit21'):
                    m = fixture(name)
                    definition = definition_v2.upgrade(m.definition)
                    if m.kind == 'drum':
                        definition['models'] = [dict(name=s, count=1, labels=['Tone'], defaults=[n])
                                                for n, s in enumerate(('Kick', 'Hat'))]
                        statements.append('opxy::u8 model{}, words[8]{}; '
                                          'probekit21::drum_defaults(54, &model, words); '
                                          'if (words[0]!=1 || probekit21::parameter_count(model)!=1) return 2;')
                    checked = definitions.validate_definition(definition, m.kind)
                    parameters.write(folder, checked, m.kind)
                    out.write(f'#include <{parameters.include(checked)}>\n')
                out.write('int main(){char text[64];\n' + '\n'.join(statements) + '\n}\n')
            run(*HOST, '-I', folder, source, '-o', exe)
            self.assertEqual(run(exe).splitlines(), [v['expected'] for v in cases])


class Upgrade(unittest.TestCase):
    def test_custom_kit_keeps_per_key_assignment(self):
        kit = definition_v2.upgrade(fixture('probekit21').definition)
        kit['models'] = [dict(name=name, count=1) for name in ('Kick', 'Hat')]
        with self.assertRaisesRegex(ValueError, '/models/0'):
            definitions.validate_definition(kit, 'drum')
        kit['drumDefaults'] = 'custom'
        checked = definitions.validate_definition(kit, 'drum')
        self.assertEqual(checked['models'][0]['labels'], [kit['parameters'][0]['label']])
        with tempfile.TemporaryDirectory() as folder:
            parameters.write(folder, checked, 'drum')
            src = Path(folder) / 'custom.cpp'
            src.write_text(f'#include <{parameters.include(checked)}>\n' + """
namespace probekit21 {
void drum_defaults(opxy::u32, opxy::u8* model, opxy::u8*) { *model = 1; }
}
int main() {
    using namespace probekit21;
    opxy::u8 index = 0;
    drum_defaults(53, &index, nullptr);
    return model_name(index)[0] != 'H' || model_name(255)[0] != 'K' ||
           parameter_count(255) != 1 || parameter_name(255, 1)[0] != 0;
}
""", encoding='utf-8')
            exe = src.with_suffix('.exe' if os.name == 'nt' else '')
            run(*HOST, '-I', folder, src, '-o', exe)
            run(exe)
        for invalid in (dict(kit, drumDefaults=True), {k: v for k, v in kit.items() if k != 'models'}):
            with self.assertRaisesRegex(ValueError, '/drumDefaults'):
                definitions.validate_definition(invalid, 'drum')

    def test_large_enum_preview_keeps_labels_and_fits_with_artwork(self):
        from tooling.preview import MANIFEST_LIMIT, manifest_text, preview_definition
        source = deepcopy(fixture('probesynth').definition)
        labels = [f'Position {i}' for i in range(255)]
        for p in source['parameters']:
            p.update(display='enum', mapping=dict(kind='enum', labels=labels))
        checked = definitions.validate_definition(definition_v2.upgrade(source), 'synth')
        manifest = dict(definition=preview_definition(checked), graphics=dict(nodes=['node'] * 1500))
        data = manifest_text(manifest).encode()
        self.assertLessEqual(len(data), MANIFEST_LIMIT)
        for p in json.loads(data)['definition']['parameters']:
            self.assertEqual(p['mapping']['labels'], labels)
            self.assertNotIn('choiceIds', p)
            self.assertNotIn('savedChoices', p)
        self.assertEqual(len(checked['parameters'][0]['choiceIds']), 255)
        self.assertEqual(preview_definition(source), source)

    def test_full_kit_preview_includes_the_source_inventory(self):
        from tooling.preview import MANIFEST_LIMIT, graphics_metadata, manifest_text, preview_definition, source_hashes
        kit = fixture('probekit21')
        source = deepcopy(kit.definition)
        for p in source['parameters']:
            p.update(display='enum', mapping=dict(kind='enum', labels=[f'Position {i:06}' for i in range(255)]))
        checked = definitions.validate_definition(definition_v2.upgrade(source), 'drum')
        kit = replace(kit, definition=checked)
        manifest = dict(schema=1, kind='cpp-browser-preview', engine=kit.id, root=str(kit.root),
                        definition=preview_definition(checked), graphics=graphics_metadata(kit),
                        sources=source_hashes(kit), sample_rate=44100, description=kit.description,
                        wasm_sha256='0' * 64, compiler=dict(version='clang', sha256='0' * 64))
        self.assertLessEqual(len(manifest_text(manifest).encode()), MANIFEST_LIMIT)

    def test_sdk_identity_covers_names_and_contents(self):
        from tooling.preview import sdk_identity
        files = {'one': 'a', 'two': 'b'}
        self.assertEqual(sdk_identity(files, 1), files)
        self.assertEqual(sdk_identity(files, 2), sdk_identity(dict(reversed(list(files.items()))), 2))
        for changed in ({'one': 'a'}, {'one': 'a', 'two': 'c'}, {'one': 'a', 'three': 'b'}):
            self.assertNotEqual(sdk_identity(files, 2), sdk_identity(changed, 2))

    def test_saved_words(self):
        for name in ('probesynth', 'probeshift'):
            old = fixture(name)
            upgraded = definition_v2.upgrade(old.definition)
            checked = definitions.validate_definition(upgraded, old.kind)
            self.assertEqual(default_preset(old), default_preset(replace(old, definition=checked)))
            for amount in (0, .32, .5, 1):
                values = {p['id']: amount for p in checked.get('shift', [])}
                for pack in (definitions.shift_words, definitions.shift_preset_params):
                    self.assertEqual(pack(old.definition, values), pack(checked, values))

    def test_legacy_choices_cannot_change_position_before_migration(self):
        with tempfile.TemporaryDirectory() as folder, redirect_stdout(io.StringIO()):
            root = Path(folder) / 'probe'
            shutil.copytree(fixture('probesynth').root, root)
            path = root / 'definition.json'
            published = Path(folder) / 'published.json'
            for labels in (['1', '2'], ['A-B', 'A B']):
                original = json.loads(path.read_bytes())
                original['parameters'][0].update(mapping=dict(kind='enum', labels=labels), display='enum')
                published.write_text(json.dumps(original), encoding='utf-8')
                labels.reverse()
                path.write_text(json.dumps(original), encoding='utf-8')
                with self.assertRaisesRegex(ValueError, '/savedOrder'):
                    migrate(root, False, against=published)
                self.assertEqual(json.loads(path.read_bytes()), original)
                shutil.copyfile(published, path)
                migrate(root, True, against=published)

    def test_converted_choices_still_match_a_legacy_baseline(self):
        with tempfile.TemporaryDirectory() as folder, redirect_stdout(io.StringIO()):
            root = Path(folder) / 'probe'
            shutil.copytree(fixture('probeshift').root, root)
            path = root / 'definition.json'
            published = Path(folder) / 'published.json'
            template = json.loads(path.read_bytes())
            for group in ('parameters', 'shift'):
                for labels in (['1', '2'], ['A-B', 'A B']):
                    with self.subTest(group=group, labels=labels):
                        original = deepcopy(template)
                        original[group][0].update(mapping=dict(kind='enum', labels=labels), display='enum')
                        published.write_text(json.dumps(original), encoding='utf-8')
                        upgraded = definition_v2.upgrade(original)
                        path.write_text(json.dumps(upgraded), encoding='utf-8')
                        migrate(root, True, against=published)
                        # A separate upgrade after a reorder can recreate the original positional IDs.
                        reordered = deepcopy(original)
                        reordered[group][0]['mapping']['labels'].reverse()
                        path.write_text(json.dumps(definition_v2.upgrade(reordered)), encoding='utf-8')
                        before = path.read_bytes()
                        with self.assertRaisesRegex(ValueError, '/savedOrder'):
                            migrate(root, False, against=published)
                        self.assertEqual(path.read_bytes(), before)
                        published.write_text(json.dumps(upgraded), encoding='utf-8')
                        upgraded[group][0]['mapping']['labels'][0]['label'] = 'First'
                        path.write_text(json.dumps(upgraded), encoding='utf-8')
                        migrate(root, True, against=published)

    def test_upgrade_is_repeatable_and_safe(self):
        with tempfile.TemporaryDirectory() as folder, redirect_stdout(io.StringIO()):
            root = Path(folder) / 'probe'
            shutil.copytree(fixture('probesynth').root, root)
            path = root / 'definition.json'
            original = json.loads(path.read_bytes())
            original['parameters'][0].update(mapping=dict(kind='enum', labels=['One', 'Two']), display='enum')
            path.write_text(json.dumps(original), encoding='utf-8')
            baseline = Path(folder) / 'published.json'
            shutil.copyfile(path, baseline)
            snapshot = {p: p.read_bytes() for p in root.rglob('*') if p.is_file()}
            migrate(root, True)
            self.assertEqual(snapshot, {p: p.read_bytes() for p in root.rglob('*') if p.is_file()})
            migrate(root, False, against=baseline)
            data = path.read_bytes()
            migrate(root, False)
            self.assertEqual(path.read_bytes(), data)
            self.assertEqual(machine_at(root).definition['schema'], 2)
            self.assertTrue(all(p == path or p.read_bytes() == before for p, before in snapshot.items()))
            new = json.loads(data)
            labels = new['parameters'][0]['mapping']['labels']
            labels[0]['label'] = 'First'
            definitions.validate_definition(new, 'synth')
            labels.reverse()
            with self.assertRaisesRegex(ValueError, '/savedOrder'):
                definitions.validate_definition(new, 'synth')
            del new['savedOrder']
            path.write_text(json.dumps(new), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, '/savedOrder'):
                migrate(root, False, against=baseline)
            self.assertEqual(json.loads(path.read_bytes()), new)

    def test_pointer_and_line(self):
        for schema in (1, 2):
            d = deepcopy(fixture('probesynth').definition)
            if schema == 2:
                d = definition_v2.upgrade(d)
            d['parameters'][2]['mapping'] = dict(kind='linear', minimum=0, maximum=-123)
            with tempfile.TemporaryDirectory() as folder:
                path = Path(folder) / 'definition.json'
                data = json.dumps(d, indent=2)
                path.write_text(data, encoding='utf-8')
                line = data[:data.index('-123')].count('\n') + 1
                with self.assertRaisesRegex(ValueError, f'json:{line}: /parameters/2/mapping/maximum: .*above'):
                    definition_v2.read(path, 'synth')

    def test_schema_two_starters(self):
        with tempfile.TemporaryDirectory() as folder, redirect_stdout(io.StringIO()):
            for kind, n in [*(('synth', i) for i in range(4, 9)), ('effect', 4)]:
                name = f'new{kind}{n}'
                path = Path(folder) / name
                scaffold(path, name, 'New', kind, controls=n, schema=2)
                machine = machine_at(path)
                self.assertEqual(machine.sdk, V2_VERSION[:2])
                d = machine.definition
                self.assertEqual(d['schema'], 2)
                for file in [*path.glob('*.cpp'), *path.glob('*.h')]:
                    text = file.read_text(encoding='utf-8')
                    self.assertNotIn('@CONTROL', text)
                    self.assertNotIn('opxy::draw::Input', text)
                    for param in d['parameters']:
                        self.assertNotIn('"' + param['label'] + '"', text)
                self.assertIn('params::Values', (path / ('engine.cpp' if kind == 'synth' else 'fx.cpp')).read_text())
                self.assertTrue((path / '.opxy/generated' / parameters.include(d)).is_file())
                if kind == 'synth':
                    self.assertNotIn('Frame<', (path / 'display.h').read_text())
                    self.assertIn('ParameterHeader', (path / 'display.cpp').read_text())
