"""Large text budgets keep the retained frame ABI and are opt-in."""
import json
from pathlib import Path
import shutil
import subprocess
import unittest
from tooling import adapters, definitions, native, platform_files, preview
from tooling.language import DEVICE_STD
from tooling.machine_test import drawn_player
from test_sample_services import HOST_CXX
from test_player_drawing import DISPLAY, DISPLAY_H, DISPLAY_CPP, PANEL
import test_player_drawing
ROOT = Path(__file__).resolve().parents[1]

class LargePlayerTexts(unittest.TestCase):
    def setUp(self):
        self.factory = test_player_drawing.PlayerDrawnPage()
        self.factory.setUp()
        self.addCleanup(self.factory.doCleanups)
        self.factory.write_machine('^2.1')

    def test_bounds_and_revision(self):
        d = dict(DISPLAY, texts=256, largeTexts=1)
        definitions.validate_display(d, 'player')
        for kind in ('synth', 'effect', 'drum', 'master', None):
            with self.assertRaisesRegex(ValueError, 'largeTexts is for'):
                definitions.validate_display(d, kind)
        for bad in (0, 2, True, '1'):
            with self.assertRaisesRegex(ValueError, 'largeTexts must be 1'):
                definitions.validate_display(dict(d, largeTexts=bad), 'player')
        with self.assertRaisesRegex(ValueError, 'texts must be 0..256'):
            definitions.validate_display(dict(d, texts=257), 'player')
        with self.assertRaisesRegex(ValueError, 'texts must be 0..32'):
            definitions.validate_display(dict(DISPLAY, texts=33), 'player')
        self.factory.write_definition(display=d)
        self.factory.write_machine('1.47')
        with self.assertRaisesRegex(ValueError, 'largeTexts.*2.1'):
            self.factory.machine()

    def test_large_frame_host_native_syntax_and_wasm(self):
        clang = shutil.which('clang++')
        if not HOST_CXX or not clang or not shutil.which('wasm-ld') or not shutil.which('node'):
            self.skipTest('Needs host C++, clang++, wasm-ld and Node.js')
        for affine in (False, True):
            with self.subTest(affine=affine):
                d = dict(DISPLAY, nodes=512, texts=256, largeTexts=1)
                if affine: d['affine'] = 1
                self.factory.write_definition(display=d)
                m = self.factory.root
                header = DISPLAY_H.replace('draw::Frame<0, 0, 1, 0, 1>', 'draw::'+('AffineFrame' if affine else 'Frame')+'<0, 0, 512, 256, 1>')
                (m/'display.h').write_text(header)
                body = DISPLAY_CPP[:DISPLAY_CPP.index('    opxy::draw::place(')].replace('opxy::draw::Input', 'opxy::PlayerScreenInput')
                body += ('    for (opxy::u32 i=0; i<512; ++i) opxy::draw::place(f, i, 0, 0, 1024, 0, opxy::draw::Paint::keep);\n' if not affine else '    for (opxy::u32 i=0; i<512; ++i) opxy::draw::affine(f, i, opxy::draw::Matrix{1024,0,0,1024,0,0});\n')
                body += '    for (opxy::u32 i=0; i<256; ++i) opxy::draw::text(f,i,0,0,1024,i==255 ? "last slot" : "slot");\n    opxy::draw::header(f,0,"end");\n}\n}\n'
                (m/'display.cpp').write_text(body)
                extra = ''.join(f'<circle id="probedraw_node_{i}" cx="0" cy="0" r="1" fill="#FFFFFF"/>\n' for i in range(1,512))
                extra += ''.join(f'<text id="probedraw_text_{i}" fill="#FFFFFF" font-family="sans-serif" font-size="8">x</text>\n' for i in range(256))
                (m/'panel.svg.fragment').write_text(PANEL.replace('</g>',extra+'</g>'))
                machine = self.factory.machine()
                native.validate_panel(machine)
                bindings = preview.drawing_bindings(native.display_ids(machine.prefix,d),d)
                self.assertEqual(len(bindings['texts']),256)
                self.assertEqual(bindings['largeTexts'],1)
                scratch = Path(self.factory.temp.name)/('large'+str(int(affine))); scratch.mkdir()
                self.assertEqual(drawn_player(machine, HOST_CXX, scratch),720)
                native_folder = scratch/'native'; native_folder.mkdir()
                unit = adapters.generate_player_object(native_folder,machine)
                command = [clang,'--target=i686-unknown-elf','-fsyntax-only',DEVICE_STD,'-ffreestanding','-fno-exceptions','-fno-rtti','-fno-threadsafe-statics','-nostdinc++','-nostdinc','-Wall','-Werror','-Wno-unused-variable','-Wno-unused-template',*native.own_unit_defines(machine),*('-I'+str(p) for p in (ROOT,ROOT/'sdk/include',ROOT/'sdk/platform',*(ROOT / path for path in platform_files.INCLUDES),ROOT/'sdk/platform/blackfin/freestanding',m)),str(unit)]
                result = subprocess.run(command,capture_output=True,text=True,timeout=120)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                wasm = scratch/'wasm'; wasm.mkdir()
                preview.compile_player_preview(clang,machine,wasm)
                program = f'''import {{PreviewDisplay}} from {json.dumps((ROOT/'sdk/browser/display.mjs').as_uri())};
import {{readFileSync}} from 'node:fs';
import assert from 'node:assert/strict';
const d = new PreviewDisplay(await WebAssembly.compile(readFileSync({json.dumps(str(wasm/'engine.wasm'))})));
d.reset(); d.api.opxy_display_render();
const f = d.frame;
const offset = 1 + {8 if affine else 7} * 512 + 9 * 255 + 3;
const chars = new TextDecoder().decode(new Uint8Array(f.buffer,f.byteOffset+offset*4,24)).split('\\0')[0];
assert.equal(chars,'last slot');
const header = new TextDecoder().decode(new Uint8Array(f.buffer,f.byteOffset+(offset+6)*4,8)).split('\\0')[0];
assert.equal(header,'end');
'''
                result = subprocess.run(['node','--input-type=module','-e',program],capture_output=True,text=True,timeout=30)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
