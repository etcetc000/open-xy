"""Shared master-filter adapter, using a passthrough probe extension."""
from tooling import platform_files
import copy
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from platform_fixture import copy_unit, host_source

from tooling.formats import ldr, mapped_offset, sha
from tooling.pipeline import config
import test_sample_services as services
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


class MasterFilter(unittest.TestCase):
    def test_insert_selection(self):
        from types import SimpleNamespace
        from tooling.native import master_page_defines
        other = SimpleNamespace(id='first', master_processor={'artwork': 'panel.svg'})
        insert = SimpleNamespace(id='second', master_processor={'page': 'm3', 'state_id': 'saved'})
        self.assertEqual(master_page_defines([other]), ())
        self.assertEqual(master_page_defines([other, insert]), ('-DOPXY_M3_ALT_OWNER="saved"',))
        with self.assertRaisesRegex(ValueError, 'Only one master processor'):
            master_page_defines([insert, insert])
        for field in ('version', 'processor', 'parameters', 'sweep'):
            insert.master_processor['state_id'] = field
            with self.assertRaisesRegex(ValueError, 'M3 state_id'):
                master_page_defines([insert])


    def test_palette_and_optional_header_safety_match_instruments(self):
        import xml.etree.ElementTree as ET
        from tooling import extensions, native
        from machine_fixtures import fixture
        machine = fixture('probesynth')
        original = (machine.root / 'panel.svg.fragment').read_bytes()
        mutations = [('fill', None), ('fill', 'none'), ('fill', 'red'),
                     ('stroke', None), ('stroke', 'none'), ('stroke', 'red'),
                     ('stroke-width', None), ('stroke-width', '0'), ('stroke-width', '-1')]
        with tempfile.TemporaryDirectory(prefix='master-palette-') as directory:
            path = Path(directory) / 'panel.svg'
            for attribute, value in [(None, None)] + mutations:
                with self.subTest(attribute=attribute, value=value):
                    root = ET.fromstring(original)
                    donor = next(n for n in root.iter() if n.get('id') == machine.prefix + '_palette_0')
                    if attribute:
                        if value is None:
                            donor.attrib.pop(attribute, None)
                        else:
                            donor.set(attribute, value)
                    fragment = ET.tostring(root)
                    root.tag = 'svg'
                    root.set('xmlns', 'http://www.w3.org/2000/svg')
                    root.set('viewBox', '0 0 480 222')
                    path.write_bytes(ET.tostring(root))
                    definition = dict(machine.definition, id=machine.prefix)
                    if attribute is None:
                        extensions.validate_master_artwork(path, definition)
                        native.validate_panel(machine, fragment)
                    else:
                        with self.assertRaises(ValueError):
                            extensions.validate_master_artwork(path, definition)
                        with self.assertRaises(ValueError):
                            native.validate_panel(machine, fragment)
            for tag in ('text', 'path'):
                root = ET.fromstring(original)
                ET.SubElement(root, tag, id=machine.prefix + '_header_value_0',
                              fill='#ECECEC', attrib={'font-family': 'UniversNextPro-Light', 'font-size': '20'})
                fragment = ET.tostring(root)
                root.tag = 'svg'
                root.set('xmlns', 'http://www.w3.org/2000/svg')
                root.set('viewBox', '0 0 480 222')
                path.write_bytes(ET.tostring(root))
                if tag == 'text':
                    extensions.validate_master_artwork(path, definition)
                    native.validate_panel(machine, fragment)
                else:
                    with self.assertRaisesRegex(ValueError, 'Header bindings must be text'):
                        extensions.validate_master_artwork(path, definition)
                    with self.assertRaisesRegex(ValueError, 'Header bindings must be text'):
                        native.validate_panel(machine, fragment)

    def test_shared_mutable_paths_can_start_with_an_opaque_fill(self):
        import xml.etree.ElementTree as ET
        from tooling.native import check_outlines
        display = dict(paths=1, points=4, nodes=1, texts=0, palette=1)
        node = ET.fromstring('<path id="probe_node_0" d="M 0 0 L 20 0 L 20 20 L 0 20 Z" '
                             'fill="#2F2F2F" stroke="#CCCCCC" stroke-width="1"/>')
        check_outlines({'probe_node_0': node}, 'probe', display)
        node.set('d', 'M 0 0 L 10 0 L 20 0 L 30 0 Z')
        with self.assertRaisesRegex(ValueError, 'enclose area'):
            check_outlines({'probe_node_0': node}, 'probe', display)
        node.set('fill', 'none')
        check_outlines({'probe_node_0': node}, 'probe', display)

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_multi_parameter_companion_and_defaults(self):
        import json
        from test_projects import host_writer
        with tempfile.TemporaryDirectory(prefix='master-parameters-') as directory:
            folder = Path(directory)
            writer, reader = host_writer(folder), host_writer(folder, 'project_load.cpp')
            project = folder / 'song.xy'
            saved = subprocess.run([str(writer), str(project), '1', str((1 << 30) | 123), 'multi'],
                                   capture_output=True, text=True, timeout=30)
            self.assertEqual(saved.returncode, 0, saved.stderr)
            path = project.with_suffix('.oxy')
            document = json.loads(path.read_bytes())
            parameters = document['sections']['open-xy.master-filter']['parameters']
            self.assertEqual(parameters, dict(sweep=123 << 21, gain=1234567, mix=2469134,
                                             mode=3703701, alt=4938268))
            def load():
                result = subprocess.run([str(reader), str(project), '1', 'master-multi', '0:36'],
                                        capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                return result.stdout.strip().splitlines()
            self.assertEqual(load(), ['0:41', f'parameters:1,{123 << 21},1234567,2469134,3703701,4938268'])
            parameters.pop('mix')
            parameters['future'] = 999
            path.write_text(json.dumps(document))
            self.assertEqual(load(), ['0:41', f'parameters:1,{123 << 21},1234567,200,3703701,4938268'])
            parameters['gain'] = True
            path.write_text(json.dumps(document))
            self.assertEqual(load(), ['0:41', 'parameters:0,1073741824,100,200,0,300'])

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_shift_row_companion_entries_and_compatibility(self):
        import json
        from test_projects import host_writer
        word = lambda choice, count: choice * (0x7fffffff // count) + (0x7fffffff // count) // 2
        with tempfile.TemporaryDirectory(prefix='master-shift-') as directory:
            folder = Path(directory)
            writer, reader = host_writer(folder), host_writer(folder, 'project_load.cpp')
            project = folder / 'song.xy'
            saved = subprocess.run([str(writer), str(project), '1', str((1 << 30) | 123), 'shift'],
                                   capture_output=True, text=True, timeout=30)
            self.assertEqual(saved.returncode, 0, saved.stderr)
            path = project.with_suffix('.oxy')
            document = json.loads(path.read_bytes())
            section = document['sections']['open-xy.master-filter']
            self.assertEqual(section['version'], 2)
            # Shift controls are parameter entries keyed by their IDs, after the parameters.
            self.assertEqual(section['parameters'], dict(sweep=123 << 21, gain=1234567, mix=2469134, mode=3703701,
                                                         alt=4938268, tone=word(4, 6), wave=word(7, 8)))
            self.assertEqual(list(section['parameters'])[-2:], ['tone', 'wave'])
            parameters = f'{123 << 21},1234567,2469134,3703701,4938268'
            def load(mode='master-shift'):
                result = subprocess.run([str(reader), str(project), '1', mode, '0:36'],
                                        capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stderr)
                return result.stdout.strip().splitlines()[-1]
            self.assertEqual(load(), f'parameters:1,{parameters},{word(4, 6)},{word(7, 8)},0,0')
            # A build whose processor has no shift row ignores the entries.
            self.assertEqual(load('master-multi'), f'parameters:1,{parameters}')
            # A missing entry takes its declared default; a saved word selects its choice.
            section['parameters'].pop('tone')
            section['parameters']['wave'] = word(3, 8) + 1000
            path.write_text(json.dumps(document))
            self.assertEqual(load(), f'parameters:1,{parameters},{word(2, 6)},{word(3, 8)},0,0')
            # Projects saved before shift rows load with the row's defaults.
            section['parameters'].pop('wave')
            path.write_text(json.dumps(document))
            self.assertEqual(load(), f'parameters:1,{parameters},{word(2, 6)},{word(1, 8)},0,0')
            # An invalid known value does not activate the processor, as for parameters.
            section['parameters']['wave'] = True
            path.write_text(json.dumps(document))
            self.assertEqual(load(), f'parameters:0,1073741824,100,200,0,300,{word(2, 6)},{word(1, 8)},0,0')

    def test_shift_row_validation_and_registration(self):
        from tooling import extensions
        from tooling.definitions import MASTER_SHIFT_STATES, validate_definition
        from test_extensions import Folder
        def control(name, count, default=0):
            return dict(id=name, label=name, default=default, display='enum',
                        mapping=dict(kind='enum', labels=[f'{name}{i}' for i in range(count)]))
        with Folder() as folder, tempfile.TemporaryDirectory(prefix='master-shift-row-') as out:
            (folder.root/'panel.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222"><path id="probe_node_0" d="M 0 0 L 1 1" fill="none" stroke="#000000" stroke-width="1"/><path id="probe_palette_0" d="M 0 0 L 1 0 L 1 1 Z" fill="#000000" stroke="#000000" stroke-width="1"/></svg>')
            root = folder.declare(master_filter={'artwork': 'panel.svg'})
            definition = json.loads((root/'definition.json').read_text())
            # Chroma's row: four enums of 6, 6, 6 and 8 choices.
            definition['shift'] = [control('tone', 6, .5), control('bits', 6), control('rate', 6, 1), control('wave', 8, .2)]
            validate_definition(copy.deepcopy(definition), 'master')
            (root/'definition.json').write_text(json.dumps(definition))
            source = extensions.generate_processor_panel(Path(out), extensions.extension_at(root)).read_text()
            self.assertIn('static const char* const shift_labels_3[] = {"wave0","wave1","wave2","wave3","wave4",'
                          '"wave5","wave6","wave7"};', source)
            bucket = lambda n: 0x7fffffff // n
            words = [3 * bucket(6) + bucket(6) // 2, bucket(6) // 2, 5 * bucket(6) + bucket(6) // 2,
                     1 * bucket(8) + bucket(8) // 2]
            self.assertIn('static const opxy::platform::master_processor::Shift master_shift[] = {{"tone","tone",shift_labels_0,6,%d},{"bits","bits",shift_labels_1,6,%d},'
                          '{"rate","rate",shift_labels_2,6,%d},{"wave","wave",shift_labels_3,8,%d}};' % tuple(words), source)
            self.assertIn('master_shift, 4, nullptr};', source)
            # Without a row, the registration is as before.
            del definition['shift']
            (root/'definition.json').write_text(json.dumps(definition))
            source = extensions.generate_processor_panel(Path(out), extensions.extension_at(root)).read_text()
            self.assertNotIn('master_shift', source)
        base = dict(definition, shift=[control('a', 2)])
        for shift, message in (([], 'one to four'), ([control(f's{i}', 2) for i in range(5)], 'one to four'),
                               ([dict(control('a', 2), mapping=dict(kind='linear', minimum=0, maximum=1),
                                      display='percent')], 'enum'),
                               ([control('sweep', 2)], 'Duplicate'),
                               ([control('a', 256), control('b', 256), control('c', 33)], 'combinations')):
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                validate_definition(dict(copy.deepcopy(base), shift=shift), 'master')
        # The commit word's 21 bits hold every combination up to 2^21.
        self.assertEqual(MASTER_SHIFT_STATES, 1 << 21)
        validate_definition(dict(copy.deepcopy(base), shift=[control('a', 256), control('b', 256), control('c', 32)]), 'master')

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_processor_identity_survives_reordering_and_missing_plugins(self):
        import json
        from test_projects import host_writer
        with tempfile.TemporaryDirectory(prefix='master-identity-') as directory:
            folder=Path(directory);writer=host_writer(folder);reader=host_writer(folder,'project_load.cpp')
            project=folder/'song.xy'
            result=subprocess.run([str(writer),str(project),'1',str((1<<30)|123)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
            path=project.with_suffix('.oxy');document=json.loads(path.read_bytes())
            section=document['sections']['open-xy.master-filter']
            # JSON field order is not semantic; parameters can precede identity.
            section.clear();section.update(parameters={'depth':777,'rate':888},processor='second',version=2)
            path.write_text(json.dumps(document))
            def load(mode):
                result=subprocess.run([str(reader),str(project),'1',mode,'0:36'],capture_output=True,text=True)
                self.assertEqual(result.returncode,0,result.stderr)
                return result.stdout.strip().splitlines()[-1]
            self.assertEqual(load('master-two'),'parameters:2,777,888,0,0,0')
            self.assertEqual(load('master-two-reverse'),'parameters:1,777,888,0,0,0')
            self.assertEqual(load('master-multi'),'parameters:0,1073741824,100,200,0,300')
            # The first version kept one value, the first parameter's whatever its name, in 10 bits.
            section.clear();section.update(processor='second',version=1,sweep=600)
            path.write_text(json.dumps(document))
            self.assertEqual(load('master-two'),f'parameters:2,{600<<21},4321,0,0,0')
            section.clear();section.update(version=2)
            section['processor']='probe';section['parameters']={'sweep':12345}
            path.write_text(json.dumps(document))
            self.assertEqual(load('master-two'),'parameters:1,12345,0,0,0,0')
            self.assertEqual(load('master-two-reverse'),'parameters:2,12345,0,0,0,0')

    def test_svg_safety_is_shared_with_instrument_artwork(self):
        from tooling import extensions, native
        from machine_fixtures import fixture
        machine = fixture('probesynth')
        original = (machine.root / 'panel.svg.fragment').read_bytes()
        with tempfile.TemporaryDirectory(prefix='master-svg-') as directory:
            path = Path(directory) / 'panel.svg'
            for number, safe in (('0.1234', True), ('0.12345', False), ('1e-3', False)):
                with self.subTest(number=number):
                    path.write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222">'
                                    f'<path d="M {number} 0 L 10 0 L 10 10 Z" fill="#000000"/></svg>')
                    fragment = original.rsplit(b'</g>',1)[0] + f'<path d="M {number} 0 L 10 0 L 10 10 Z" fill="#000000"/></g>'.encode()
                    if safe:
                        extensions.validate_master_artwork(path)
                        native.validate_panel(machine, fragment)
                    else:
                        with self.assertRaises(ValueError):
                            extensions.validate_master_artwork(path)
                        with self.assertRaises(ValueError):
                            native.validate_panel(machine, fragment)
            path.write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222" width="480.12345"/>')
            with self.assertRaisesRegex(ValueError, 'four decimal'):
                extensions.validate_master_artwork(path)

    def test_stock_loader_rejects_xml_prefixed_element_names(self):
        from tooling import extensions, native
        with tempfile.TemporaryDirectory(prefix='master-svg-prefix-') as directory:
            path = Path(directory) / 'panel.svg'
            for xml in (
                '<ns0:svg xmlns:ns0="http://www.w3.org/2000/svg" viewBox="0 0 480 222"/>',
                '<svg xmlns="http://www.w3.org/2000/svg" xmlns:p="http://www.w3.org/2000/svg" '
                'viewBox="0 0 480 222"><p:path d="M 0 0 L 1 1" fill="none" stroke="#000000" stroke-width="1"/></svg>',
            ):
                path.write_text(xml)
                with self.subTest(xml=xml), self.assertRaisesRegex(ValueError, 'unprefixed'):
                    extensions.validate_master_artwork(path)
                with self.assertRaisesRegex(ValueError, 'unprefixed'):
                    native.panel_root(xml.encode(), 'probe')
            path.write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222">'
                            '<path d="M 0 0 L 1 1" fill="none" stroke="#000000" stroke-width="1"/></svg>')
            self.assertEqual(extensions.validate_master_artwork(path), path.read_bytes())

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_mix_hooks_selector_transport_and_project_reset(self):
        with tempfile.TemporaryDirectory(prefix='master-hooks-') as folder:
            folder = Path(folder)
            stock = (PLATFORM / 'runtime/Stock.hpp').read_text()
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock)
            for name in ('StockBrowser.hpp', 'StockBrowser.cpp'):
                copy_unit(folder, name)
            (folder / 'master_filter_stock_fixture.cpp').write_bytes((PLATFORM / 'extension/MasterFilterStock.cpp').read_bytes())
            binary = folder / ('hooks.exe' if os.name == 'nt' else 'hooks')
            command = [services.HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                       '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                       '-DOPXY_M3_ALT_OWNER="second"', str(ROOT / 'tests/fixtures/master_filter_stock.cpp'),
                       str(PLATFORM / 'extension/MasterFilterState.cpp'),
                       str(folder / 'StockBrowser.cpp'),
                       '-o', str(binary)]
            for dual in (True, False):
                if not dual:
                    command.remove('-DOPXY_M3_ALT_OWNER="second"')
                result = subprocess.run(command, capture_output=True, text=True, timeout=120)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Private stock input not supplied')
    def test_exact_stock_hook_boundaries(self):
        data=Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        profile=config()
        self.assertEqual(sha(data),profile['stock_sha256'])
        for patch in profile['patches']:
            if patch.get('service')!='master_filter' and 'master_filter' not in patch.get('symbols',{}):continue
            start=int(patch['address'],16)
            offset=mapped_offset(ldr(data),start,patch['length'])
            self.assertEqual(data[offset:offset+patch['length']],bytes.fromhex(patch['before']))

    def test_capability_activates_only_its_service_and_assets(self):
        from tooling import extensions,native
        from tooling.firmware import active_services
        from test_extensions import Folder
        with Folder() as folder:
            (folder.root/'panel.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222"><path id="probe_node_0" d="M 0 0 L 1 1" fill="none" stroke="#000000" stroke-width="1"/><path id="probe_palette_0" d="M 0 0 L 1 0 L 1 1 Z" fill="#000000" stroke="#000000" stroke-width="1"/></svg>')
            e=extensions.extension_at(folder.declare(master_filter={'artwork':'panel.svg'}))
            collection=native.Collection([], [e])
            self.assertIn('master_filter',active_services(config(),native.service_users(collection)))
            self.assertNotIn('master_filter',active_services(config(),['extension']))
            from dataclasses import replace
            with self.assertRaisesRegex(ValueError,'assets must be unique'):
                extensions.check_collection([e,replace(e,id='other',claims=(),actions=())])
            other=replace(e,id='other',claims=(),actions=(),master_processor={'artwork':'other.svg','state_id':'second'})
            self.assertEqual(extensions.check_collection([e,other]),[e,other])
            with self.assertRaisesRegex(ValueError,'state IDs must be unique'):
                extensions.check_collection([e,replace(other,master_processor={'artwork':'other.svg','state_id':e.id})])
            with self.assertRaises(ValueError):
                extensions.extension_at(folder.declare(master_filter={'artwork':'../panel.svg'}))

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_registered_processors_have_independent_bindings_and_numbers_with_gaps(self):
        import json
        from tooling import extensions
        from test_extensions import Folder
        with Folder() as first, Folder() as second, tempfile.TemporaryDirectory(prefix='processor-registry-') as temporary:
            folder=Path(temporary);entries=[];objects=[]
            # Compile generated panels on a 64-bit host; all production layout
            # assertions except the pointer-sized screen base remain active.
            # Native release verification checks the unchanged 32-bit assertion.
            for name in ('MasterProcessorPanel.hpp','RetainedDrawing.hpp','ScreenHeader.hpp','Screen.hpp'):
                text=host_source(name)
                (folder/name).write_text(text)
            for index,fixture in enumerate((first,second)):
                name=('first','second')[index]
                fixture.declare(id=name,claims=[],actions=[],master_filter={'artwork':name+'.svg'})
                manifest=json.loads((fixture.root/'extension.json').read_text())
                manifest['master_processor']=manifest.pop('master_filter')
                if name=='first': manifest['master_processor']['transport']=True
                (fixture.root/'extension.json').write_text(json.dumps(manifest))
                if name=='first':
                    # A shift row, a transport callback and the panel's tempo; second keeps the
                    # four-member Processor initializer of earlier extensions.
                    definition=json.loads((fixture.root/'definition.json').read_text())
                    definition['shift']=[dict(id='tone',label='tone',default=.5,display='enum',
                                              mapping=dict(kind='enum',labels=['dark','mid','bright']))]
                    (fixture.root/'definition.json').write_text(json.dumps(definition))
                (fixture.root/(name+'.svg')).write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222">'
                    f'<path id="{name}_node_0" d="M 0 0 L 1 1" fill="none" stroke="#000000" stroke-width="1"/>'
                    f'<path id="{name}_palette_0" d="M 0 0 L 1 0 L 1 1 Z" fill="#000000" stroke="#000000" stroke-width="1"/></svg>')
                namespace='namespace opxy { namespace extensions { namespace '+name+' {'
                (fixture.root/'extension.cpp').write_text('#include <opxy/extension.hpp>\n#include <opxy/master_processor.hpp>\n'+namespace+
                    '\nconst Hooks hooks={};void reset(){} void prepare(Parameters){} void process(i32*,i32*){}\n'+
                    ('void transport(const Transport&){}\nconst master::Processor processor={"'+name+'",reset,prepare,process};'
                     if name=='first' else 'const master::Processor processor={"'+name+'",reset,prepare,process};')+'\n}}}\n')
                (fixture.root/'display.h').write_text('#pragma once\n#include <opxy/draw.hpp>\n'+namespace+
                    '\nstruct DisplayState {u32 count;};using Frame=draw::Frame<0,0,1,0,1>;\n'
                    'void display_reset(DisplayState&);void display(DisplayState&,const draw::Input&,Frame&);}}}\n')
                (fixture.root/'display.cpp').write_text('#include "display.h"\n'+namespace+
                    '\nvoid display_reset(DisplayState& s){s.count=0;}\n'
                    'void display(DisplayState& s,const draw::Input& input,Frame& f){++s.count;f={};'+
                    ('s.count+=input.choices[0]+input.shift+draw::projectTempoX10();' if name=='first' else '')+'} }}}\n')
                entry=extensions.extension_at(fixture.root);entries.append(entry)
                source=extensions.generate_extension(folder,entry);obj=folder/(name+'.o');objects.append(obj)
                panel=folder/('panel_'+name)/'panel.cpp'
                panel.write_text(panel.read_text().replace((PLATFORM/'extension/MasterProcessorPanel.hpp').as_posix(),(folder/'MasterProcessorPanel.hpp').as_posix()))
                result=subprocess.run([services.HOST_CXX,PORTABLE_STD,'-O2','-Wall','-Werror',
                    '-I'+str(folder),'-I'+str(ROOT/'sdk/include'),*platform_files.FLAGS,'-I'+str(fixture.root),'-c',str(source),'-o',str(obj)],
                    capture_output=True,text=True,timeout=120)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            main=folder/'main.cpp'
            main.write_text('#include "MasterProcessor.hpp"\n#include <cstring>\nusing namespace opxy::platform;\n'
                'using namespace opxy::platform::master_processor;\n'
                'extern "C" opxy::u32 opxy_display_tempo(){return 1200;}\n'
                'extern "C" const ExtensionRecord* first() __asm__("sdk_extension_first_entry");\n'
                'extern "C" const ExtensionRecord* second() __asm__("sdk_extension_second_entry");\n'
                'const Registration* sdkExtensionsMaster(opxy::u32 row){return row==1 ? first()->master : row==4 ? second()->master : nullptr;}\n'
                'int main(){const Registration* a=registration(2);const Registration* b=registration(5);\n'
                'if(!a || !b || registration(0) || registration(1) || registration(3) || registration(17) || first_processor()!=2)return 1;\n'
                'if(std::strcmp(a->id,"first") || std::strcmp(b->id,"second"))return 2;\n'
                'if(std::strcmp(a->processor->label,"first") || a->display==b->display || !a->display->frame)return 3;\n'
                'if(std::strcmp(first()->artwork,"first.svg") || std::strcmp(second()->artwork,"second.svg"))return 4;\n'
                'if(a->shift_count!=1 || std::strcmp(a->shift[0].labels[2],"bright") || !a->transport || b->transport)return 5;\n'
                'if(defaults(2).values[8]!=shift_word(1,3) || b->shift_count)return 6;\n'
                'return a->parameterCount!=1;}\n')
            binary=folder/('registry.exe' if os.name=='nt' else 'registry')
            result=subprocess.run([services.HOST_CXX,PORTABLE_STD,'-O2','-Wall','-Werror',
                '-I'+str(ROOT/'sdk/include'),*platform_files.FLAGS,str(main),
                str(PLATFORM/'extension/MasterFilterState.cpp'),*map(str,objects),'-o',str(binary)],
                capture_output=True,text=True,timeout=120)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(binary)],capture_output=True,text=True,timeout=30)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_state_identity_survives_an_extension_rename(self):
        from tooling import extensions
        from test_extensions import Folder
        with Folder() as folder:
            (folder.root/'panel.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222"><path id="renamed_filter_node_0" d="M 0 0 L 1 1" fill="none" stroke="#000000" stroke-width="1"/><path id="renamed_filter_palette_0" d="M 0 0 L 1 0 L 1 1 Z" fill="#000000" stroke="#000000" stroke-width="1"/></svg>')
            e=extensions.extension_at(folder.declare(id='renamed_filter',
                master_filter={'artwork':'panel.svg','state_id':'original_filter'}))
            source=extensions.generate_processor_panel(folder.root/'panel',e).read_text()
            self.assertIn('"original_filter", &opxy::extensions::renamed_filter::filter, master_parameters',source)
            for invalid in ('eq','bad-id','',True):
                with self.subTest(state_id=invalid), self.assertRaises(ValueError):
                    extensions.extension_at(folder.declare(master_filter={'artwork':'panel.svg','state_id':invalid}))

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_filter_state_survives_streamed_companion_with_high_machine_numbers(self):
        import json
        from test_projects import host_writer
        layout = {f'm{i:03d}': {'engine': 34 + i, 'page': 100} for i in range(219)}
        layout['karplus'] = {'engine': 253, 'page': 254}
        table = ''.join(f'    {{"{name}", number({n["engine"]}), number({n["page"]}), false}},\n'
                        for name, n in layout.items())
        source = (ROOT / 'tests/fixtures/project_companion.cpp').read_text()
        start = source.index('static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {\n')
        end = source.index('    {nullptr, nullptr, nullptr, false}', start)
        with tempfile.TemporaryDirectory(prefix='master-stream-') as directory:
            folder = Path(directory)
            fixture = folder / 'project_companion_many.cpp'
            fixture.write_text(source[:start] +
                               'static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {\n' +
                               table + source[end:])
            writer = host_writer(folder, fixture)
            reader = host_writer(folder, 'project_load.cpp')
            project = folder / 'song.xy'
            packet = (1 << 30) | 987
            saved = subprocess.run([str(writer), str(project), '1', str(packet)],
                                   capture_output=True, text=True, timeout=30)
            self.assertEqual(saved.returncode, 0, saved.stderr)
            raw = project.with_suffix('.oxy').read_bytes()
            self.assertGreater(len(raw), 8 * 1024)
            document = json.loads(raw)
            self.assertEqual(document['sections']['open-xy.machines']['machines'], layout)
            self.assertEqual(document['sections']['open-xy.master-filter'],
                             dict(version=2, processor='probe', parameters={'sweep':987<<21}))
            loaded = subprocess.run([str(reader), str(project), '1', 'master', '0:253,34'],
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(loaded.returncode, 0, loaded.stderr)
            self.assertEqual(loaded.stdout.strip().splitlines(), ['0:41,18', f'master:{packet},512'])

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_companion_round_trip_remapping_and_safe_defaults(self):
        import json
        from test_projects import host_writer
        with tempfile.TemporaryDirectory(prefix='master-project-') as directory:
            folder=Path(directory)
            writer=host_writer(folder)
            reader=host_writer(folder,'project_load.cpp')
            project=folder/'song.xy'
            packet=(1<<30)|123
            result=subprocess.run([str(writer),str(project),'1',str(packet)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
            path=project.with_suffix('.oxy')
            saved=path.read_bytes()
            document=json.loads(saved)
            section=document['sections']['open-xy.master-filter']
            self.assertEqual(section,dict(version=2,processor='probe',parameters={'sweep':123<<21}))
            def load():
                result=subprocess.run([str(reader),str(project),'1','master','0:36,18'],capture_output=True,text=True)
                self.assertEqual(result.returncode,0,result.stderr)
                return result.stdout.strip().splitlines()
            self.assertEqual(load(),['0:41,18',f'master:{packet},512'])
            # Missing/future/foreign processor and bad values restore EQ/neutral;
            # the upstream machine mapping still applies to a valid companion.
            for changes in (dict(version=3),dict(processor='missing'),dict(sweep=-1),dict(sweep=1024),dict(sweep=True)):
                section.update(version=1,processor='probe',sweep=123)
                section.update(changes)
                path.write_text(json.dumps(document))
                self.assertEqual(load(),['0:41,18','master:512,512'])
            # Older machine-only companions preserve remapping and default the filter.
            document['sections'].pop('open-xy.master-filter')
            path.write_text(json.dumps(document))
            self.assertEqual(load(),['0:41,18','master:512,512'])
            # No companion or a binding mismatch also preserves stock pattern numbers.
            path.unlink()
            self.assertEqual(load(),['0:36,18','master:512,512'])
            path.write_bytes(saved)
            project.write_bytes(project.read_bytes()+b'changed')
            self.assertEqual(load(),['0:36,18','master:512,512'])
