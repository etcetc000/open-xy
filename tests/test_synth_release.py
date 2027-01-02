"""Opt-in synth note and release delivery: real native adapter, host ABI and browser WASM."""
from tooling import custom_preview, platform_files, preview_doctor
import copy
from functools import cache
import io
import json
import os
from contextlib import redirect_stdout
from pathlib import Path
import shutil
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tooling.adapters import generate_voice, generate_voice_preview
from tooling.definitions import validate_definition
from tooling.preview import SYNTH_EXPORTS, VOICE_EXPORTS, FLAGS, MEMORY, compile_preview
from machine_fixtures import fixture
from test_sample_services import HOST_CXX
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
CORE = '''#pragma once
#include <opxy/audio.hpp>
namespace probe {
struct Voice { opxy::u16 owner; opxy::u8 pending, strike; unsigned starts, releases, destroys; };
struct Shared { unsigned releases, destroys, last_owner; };
}
'''
ENGINE = '''#include "core.h"
namespace probe {
void initialize(Voice& v, Shared&, unsigned owner) { v={}; v.owner=owner; }
void start(Voice& v, Shared&, unsigned) { ++v.starts; v.strike=v.pending; v.pending=0; }
void release(Voice& v, Shared& s, unsigned owner) { ++v.releases; ++s.releases; s.last_owner=owner; }
void destroy(Voice& v, Shared& s, unsigned owner) { ++v.destroys; ++s.destroys; s.last_owner=owner; }
void render(Voice& v, Shared&, unsigned, opxy::Output out, opxy::Parameters, opxy::Pitch) {
    for (unsigned i=0;i<64;++i) out[i]=v.releases ? 100 : v.strike ? v.strike << 16 : 1000;
}
}
'''
# Only the new WASM probe opts in. Summing detects duplicate hooks before a start.
WASM_NOTE = '''namespace probe {
void note(Voice& v, Shared&, opxy::u32 velocity) { v.pending+=velocity; }
}
'''
# A v1 machine may name a helper `note`; the preview must not call it.
TRAP_NOTE = '''namespace probe {
void note(Voice&, Shared&, opxy::u32) { __builtin_trap(); }
}
'''
NATIVE = r'''#include "voice.cpp"
opxy::u32 sdk_voice_ticks() { return 0; }
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 i) { return i; }
int main() {
    void* h=probe_factory(0); void* other=probe_factory(1);
    const void* const* table=*static_cast<const void* const* const*>(h);
    auto off=reinterpret_cast<int(*)(void*)>(const_cast<void*>(table[7]));
    off(h); if (shared.releases) return 1;
    probe_start(h); off(h);
    if (shared.releases!=1 || shared.last_owner!=1 || sdk_pool.held(static_cast<Handle*>(h))->voice.releases!=1) return 2;
    reinterpret_cast<void(*)()>(const_cast<void*>(table[5]))();
    if (shared.releases!=1) return 3;
    probe_start(h); if (sdk_pool.held(static_cast<Handle*>(h))->voice.starts!=2 || shared.destroys) return 4;
    off(h); if (shared.releases!=2) return 5;
    probe_start(other);
    opxy::i32 output[64], parameters[8]={};
    probe_render(h,output,parameters); probe_render(other,output,parameters);
    void* waiting=probe_factory(2); probe_start(waiting);
    Slot* taken=sdk_pool.pending(static_cast<Handle*>(waiting)); if (!taken) return 6;
    void* previous=&sdk_pool.handles[taken->owner-1];
    off(waiting); if (shared.releases!=2) return 7;
    probe_render(previous,output,parameters);
    Slot* started=sdk_pool.held(static_cast<Handle*>(waiting));
    if (!started || started->voice.starts!=1 || started->voice.releases!=1 || shared.last_owner!=3) return 8;
    off(previous); if (shared.releases!=3) return 9;
    probe_destroy(waiting); off(waiting);
    if (shared.releases!=3 || shared.destroys!=2) return 10;
    return 0;
}
'''
HOST = '''#include "voice_preview.cpp"
int main() {
    auto* v=opxy_voice_state(0); opxy_initialize(v); opxy_start(v); opxy_release(v);
    if (v->starts!=1 || v->releases!=1 || shared.last_owner!=1) return 1;
    opxy_start(v); opxy_release(v); opxy_destroy(v);
    return v->starts!=2 || v->releases!=2 || v->destroys!=1;
}
'''

def definition():
    value=copy.deepcopy(fixture('probesynth').definition)
    value['id']='probe'
    value['resources'].update(voiceBytes=16, voiceAlignment=4, voiceCapacity=1,
                              sharedBytes=12, releaseCallback=1)
    return value

class SynthRelease(unittest.TestCase):
    def run_command(self, command):
        r=subprocess.run(list(map(str,command)), capture_output=True, text=True, timeout=120, **HIDDEN)
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)

    def test_resource_and_default_compatibility(self):
        value=definition()
        for flag in (0,1):
            value['resources']['releaseCallback']=flag
            validate_definition(value,'synth')
        for flag in (-1,2,True,'1',None):
            value['resources']['releaseCallback']=flag
            with self.assertRaises(ValueError): validate_definition(value,'synth')
        with tempfile.TemporaryDirectory() as folder:
            del value['resources']['releaseCallback']
            m=SimpleNamespace(definition=value,prefix='probe',native_name='probe',kind='synth')
            absent=generate_voice(folder,m).read_bytes()
            value['resources']['releaseCallback']=0
            self.assertEqual(absent,generate_voice(folder,m).read_bytes())
            self.assertNotIn(b'probe_release',absent)
            preview=generate_voice_preview(folder,value).read_text()
            self.assertIn('void opxy_release(Voice* voice) {  }',preview)
            self.assertNotIn('probe::release',preview)

    @unittest.skipUnless(HOST_CXX,'Host C++ compiler required')
    def test_native_slot7_and_host_lifecycle(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)
            (p/'core.h').write_text(CORE)
            (p/'engine.cpp').write_text(ENGINE)
            generate_voice(p,SimpleNamespace(definition=definition(),prefix='probe',native_name='probe',kind='synth'))
            generate_voice_preview(p,definition())
            for name,source in [('native',NATIVE),('host',HOST)]:
                (p/(name+'.cpp')).write_text(source)
                binary=p/(name+('.exe' if os.name=='nt' else ''))
                self.run_command([HOST_CXX,PORTABLE_STD,'-O2','-Wall','-Werror','-Wno-unused',
                    '-I'+str(ROOT/'sdk/include'),*platform_files.FLAGS,p/(name+'.cpp'),'-o',binary])
                self.run_command([binary])

    @staticmethod
    @cache
    def wasm_compiler():
        compiler = os.environ.get('OPXY_TEST_PREVIEW_CXX', 'clang++')
        node = shutil.which('node')
        if not node:
            raise unittest.SkipTest('Node required for browser previews')
        try:
            preview_doctor.probe(compiler, node)
        except ValueError as error:
            raise unittest.SkipTest(str(error)) from error
        return compiler

    def test_kit_preview_ignores_a_function_named_note(self):
        compiler = self.wasm_compiler()
        kit = fixture('probekit21')
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            # The generated wrapper includes this local variant of the kit's engine.
            (out / 'engine.cpp').write_text((kit.root / 'engine.cpp').read_text(encoding='utf-8') + '''
namespace probekit21 {
void note(Voice&, Shared&, opxy::u32) { __builtin_trap(); }
}
''', encoding='utf-8')
            # The preview contract plays the kit, so calling the synth hook would trap.
            compile_preview(compiler, kit.definition, out, kit.root, kind='drum')

    def test_wasm_noteoff_retrigger_steal_and_old_modules(self):
        compiler = self.wasm_compiler()
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)
            (p/'core.h').write_text(CORE)
            source=generate_voice_preview(p,definition())
            binary=p/'engine.wasm'
            legacy=tuple(x for x in VOICE_EXPORTS if x!='opxy_release')
            for mode,exports,defines,hook in [
                    ('v2',SYNTH_EXPORTS,('-DOPXY_SDK_V2=1','-DOPXY_SYNTH_VELOCITY=1'),WASM_NOTE),
                    ('v1',SYNTH_EXPORTS,(),TRAP_NOTE),
                    ('release',VOICE_EXPORTS,(),''),
                    ('legacy',legacy,(),'')]:
                (p/'engine.cpp').write_text(ENGINE + hook)
                self.run_command([compiler,*FLAGS,*defines,'-I'+str(ROOT/'sdk/include'),source,
                    ROOT/'sdk/platform/blackfin/memory.cpp','-o',binary,'-Wl,--no-entry',
                    '-Wl,-z,stack-size=16384',f'-Wl,--initial-memory={MEMORY}',f'-Wl,--max-memory={MEMORY}',
                    *('-Wl,--export='+x for x in exports)])
                self.run_command(['node',ROOT/'tools/check_synth_release.mjs',binary,mode])

    def test_custom_preview_build_gates_the_strike_hook_on_the_contract(self):
        compiler = self.wasm_compiler()
        # The preview contract plays notes at default velocity and checks the synth export.
        for sdk, expected, keyed in ((None, 0, False), ('1.47', 0, False), ('^2.1', 102, False), ('^2.1', 102, True)):
            with self.subTest(sdk=sdk, keyed=keyed), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp).resolve()
                folder = root / 'machine'
                with redirect_stdout(io.StringIO()):
                    custom_preview.scaffold(folder, 'strikecheck', 'Strike Check', schema=1)
                manifest = folder / 'machine.json'
                if sdk is None:
                    manifest.unlink()
                elif expected:
                    # Keep the schema-1 definition but use the v2 display callback.
                    record = json.loads(manifest.read_text())
                    record['sdk'] = sdk
                    record['experimental'] = ['synthVelocity'] + (['synthNoteKey'] if keyed else [])
                    manifest.write_text(json.dumps(record))
                    display = folder / 'display.cpp'
                    text = display.read_text().replace('opxy::draw::Input', 'opxy::SynthScreenInput')
                    text = text.replace('input.elapsed', 'input.elapsed()').replace('input.reduced_motion', 'input.reducedMotion()')
                    display.write_text(text.replace('input.parameters[3]', 'input.position(3)'))
                (folder / 'engine.cpp').write_text('''#include "core.h"
namespace strikecheck {
inline void initialize(Voice& v, Shared&, opxy::u32) { v.phase = 0; }
inline void note(Voice& v, Shared&, opxy::u32 velocity) { v.phase += velocity; }
inline void start(Voice& v, Shared&, opxy::u32@KEY@) {
    @CHECK_KEY@
    if (v.phase != @EXPECTED@) __builtin_trap();
    v.phase = 0;
}
inline void destroy(Voice&, Shared&, opxy::u32) {}
inline void render(Voice&, Shared&, opxy::u32, opxy::Output out, opxy::Parameters, opxy::Pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) out[i] = 1000;
}
}
'''.replace('@EXPECTED@', str(expected)).replace('@KEY@', ', opxy::u32 key' if keyed else '')
                    .replace('@CHECK_KEY@', 'if (key < 48 || key > 80 || (key & 1)) __builtin_trap();' if keyed else ''))
                with redirect_stdout(io.StringIO()):
                    custom_preview.build(compiler, folder, root / 'preview')

if __name__=='__main__': unittest.main()
