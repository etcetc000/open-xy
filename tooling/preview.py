"""Build a synth or drum browser audition module, or a drawing note player's page preview, and
authenticate served artifacts."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
from xml.etree.ElementTree import ParseError

from . import audio_telemetry, rom_float
from .formats import require, sha
from .svg_safety import ARTWORK_LIMIT
from .definitions import EXTENDED_KEYS, ROOT, extended_display, synth_shift
from .machines import long_path, machine_at
from .pipeline import NO_WINDOW, add_overwrite_argument, fresh_output


VOICE_EXPORTS = ('opxy_preview_abi', 'opxy_state_bytes', 'opxy_state_alignment', 'opxy_parameter_count',
                 'opxy_block_frames', 'opxy_output_channels', 'opxy_sample_rate', 'opxy_output_peak_q31', 'opxy_voice_capacity',
                 'opxy_voice_state', 'opxy_initialize', 'opxy_start', 'opxy_release', 'opxy_destroy', 'opxy_render', 'opxy_preview_model',
                 '__heap_base')
DISPLAY_EXPORTS = tuple('opxy_display_' + name for name in ('abi', 'state_bytes', 'input_bytes', 'frame_bytes', 'state',
                                                            'input', 'frame', 'reset', 'render', 'valid', 'sample'))
# An extended display's: what its input appends, and the browser's control gestures.
EXTENDED_EXPORTS = ('opxy_display_extension', 'opxy_display_audio_words', 'opxy_control_source', 'opxy_control_event')
# A synth's audio snapshots (audioWords), and with the transport its handshake.
AUDIO_EXPORTS = ('opxy_audio_words', 'opxy_audio_track', 'opxy_take_audio')
TRANSPORT_EXPORTS = tuple('opxy_audio_' + name for name in ('capacity', 'sequence', 'requested', 'applied',
                                                            'reset_supported', 'reset'))
# A drawing note player's page (adapters.generate_player_preview): its drawing transport, without a
# sample overview, and a key's press and release and a player step.
PLAYER_EXPORTS = tuple(name for name in DISPLAY_EXPORTS if name != 'opxy_display_sample') + (
    'opxy_player_press', 'opxy_player_release', 'opxy_player_step')
# A drum kit's keys and names (adapters.DRUM_KEYS), which the builder reads.
DRUM_EXPORTS = ('opxy_drum_defaults', 'opxy_drum_model_name', 'opxy_drum_label', 'opxy_drum_count')
MANIFEST_LIMIT = 65536
# The maths functions of a romFloat machine (SDK 1.34), which run in the chip's boot ROM on the
# device: the preview computes them itself (docs/api.md#rom-float).
FLOAT_MATHS = 'sdk/host/float_maths.cpp'
# Shared inputs of every curated preview; the machine's own folder is added per build.
SDK_SOURCES = ('tooling/preview.py', 'tools/check_player_preview.mjs', 'tooling/machines.py', 'tooling/adapters.py', 'tooling/definitions.py',
               'tooling/contributors.py', 'tooling/graphics.py', 'tools/check_preview_contract.mjs', 'sdk/host/voice_preview.cpp.in',
               'sdk/host/display_preview.cpp', 'sdk/host/display_preview_extended.cpp', 'tooling/audio_telemetry.py',
               'sdk/platform/blackfin/memory.cpp', FLOAT_MATHS)
SDK_FOLDERS = ('sdk/include', 'sdk/browser', 'sdk/platform/blackfin/freestanding')
FLAGS = ['--target=wasm32', '-std=c++11', '-O2', '-ffreestanding', '-fno-exceptions', '-fno-rtti',
         '-fno-threadsafe-statics', '-fno-use-cxa-atexit', '-fno-c++-static-destructors', '-nostdlib',
         '-Wall', '-Werror', '-Wno-unused']
# Fixed browser allowance for code/data/state; no memory growth during audio.
# Native collections have a separate linker limit (builder moduleBytes).
MEMORY = 2 * 1024 * 1024


def float_maths(definition):
    """The preview's own maths functions, for a machine declaring romFloat; none otherwise."""
    return (ROOT / FLOAT_MATHS,) if rom_float.declares(definition) else ()


def compile_preview(compiler, definition, out, root, sources=(), includes=(), *, kind='synth'):
    """One WebAssembly module: the SDK voice preview, the machine's sources and its display transport."""
    from .adapters import generate_display, generate_voice_preview
    units = [generate_voice_preview(out, definition, kind=kind), *(root / s for s in sources),
             ROOT / 'sdk/platform/blackfin/memory.cpp', *float_maths(definition)]
    generate_display(out, definition=definition, kind=kind)
    display = definition.get('resources', {}).get('display', {})
    extended = extended_display(display)
    units += [out / 'display_binding.cpp',
              ROOT / ('sdk/host/display_preview_extended.cpp' if extended else 'sdk/host/display_preview.cpp')]
    paths = [ROOT, ROOT / 'sdk/include', ROOT / 'sdk/platform/blackfin/freestanding', root,
             *(root / extra for extra in includes), out]
    memory = MEMORY
    # A synth with a Shift row (SDK 1.13) also exports the row its display reads.
    exports = VOICE_EXPORTS + DISPLAY_EXPORTS + (('opxy_display_shift',) if kind == 'synth' and synth_shift(definition) else ())
    exports += DRUM_EXPORTS if kind == 'drum' else ()
    exports += EXTENDED_EXPORTS if extended else ()
    if kind == 'synth' and audio_telemetry.words(definition):
        exports += AUDIO_EXPORTS + TRANSPORT_EXPORTS
    command = [compiler, *FLAGS, *('-I' + str(path) for path in paths), *units, '-o', out / 'engine.wasm',
               '-Wl,--no-entry', '-Wl,-z,stack-size=16384', f'-Wl,--initial-memory={memory}',
               f'-Wl,--max-memory={memory}', *('-Wl,--export=' + name for name in exports)]
    result = subprocess.run([str(x) for x in command], capture_output=True, text=True, timeout=120,
                            creationflags=NO_WINDOW)
    require(result.returncode == 0, 'Preview compilation failed:\n' + result.stderr +
            f'\nCheck the compiler with: python sdk.py doctor --preview --cxx "{compiler}"')
    # A drum kit's model count, for the contract to read every key and model the builder shows.
    models = (definition['resources']['modelCount'],) if kind == 'drum' else ()
    check_runtime(out / 'engine.wasm', display.get('paths', 0), display.get('points', 0), *models)


def compile_player_preview(compiler, m, out):
    """A drawing note player's page as one WebAssembly module: its display and player.cpp, drawn
    from its State as on the device, silent (the instrument it plays is not in the preview)."""
    from .adapters import generate_player_preview, player_instrument
    from .native import PLAYER_INSTRUMENT_DEFINE
    exports = PLAYER_EXPORTS + (('opxy_display_extension',) if extended_display(m.definition['resources']['display']) else ())
    paths = [ROOT / 'sdk/include', ROOT / 'sdk/platform/blackfin/freestanding', m.root]
    # Controls.instrument, as the device unit has it (every drawn player declares 1.25 or later).
    defines = (PLAYER_INSTRUMENT_DEFINE,) if player_instrument(m) else ()
    command = [compiler, *FLAGS, *defines, *('-I' + str(path) for path in paths), generate_player_preview(out, m),
               ROOT / 'sdk/platform/blackfin/memory.cpp', *float_maths(m.definition), '-o', out / 'engine.wasm', '-Wl,--no-entry',
               '-Wl,-z,stack-size=16384', f'-Wl,--initial-memory={MEMORY}', f'-Wl,--max-memory={MEMORY}',
               *('-Wl,--export=' + name for name in exports)]
    result = subprocess.run([str(x) for x in command], capture_output=True, text=True, timeout=120,
                            creationflags=NO_WINDOW)
    require(result.returncode == 0, 'Preview compilation failed:\n' + result.stderr +
            f'\nCheck the compiler with: python sdk.py doctor --preview --cxx "{compiler}"')
    result = subprocess.run(['node', str(ROOT / 'tools/check_player_preview.mjs'), str(out / 'engine.wasm')],
                            capture_output=True, text=True, timeout=120, creationflags=NO_WINDOW)
    require(result.returncode == 0, 'Preview contract check failed:\n' + result.stdout + result.stderr)
    print(result.stdout.strip())


def previewed(m):
    """Whether a machine has a browser preview: a synth or drum kit, or a note player that
    draws its own page."""
    return m.kind in ('synth', 'drum') or m.kind == 'player' and m.display == 'drawing'


def check_runtime(module, paths=0, points=0, models=0):
    """Smoke-test host contracts without requiring a particular sound."""
    result = subprocess.run(['node', str(ROOT / 'tools/check_preview_contract.mjs'), str(module), str(paths), str(points),
                             str(models)],
                            capture_output=True, text=True, timeout=120,
                            creationflags=NO_WINDOW)
    require(result.returncode == 0, 'Preview contract check failed:\n' + result.stdout + result.stderr)
    print(result.stdout.strip())


def source_hashes(m):
    paths = set(SDK_SOURCES)
    for folder in SDK_FOLDERS:
        paths |= {p.relative_to(ROOT).as_posix() for p in (ROOT / folder).rglob('*')
                  if p.is_file() and '__pycache__' not in p.parts and p.suffix != '.md'}
    hashes = {name: sha((ROOT / name).read_bytes()) for name in paths}
    hashes.update({name: sha(path.read_bytes()) for name, path in m.files().items()})
    return dict(sorted(hashes.items()))


def graphics_metadata(m):
    from .native import display_ids
    asset = sha((m.root / 'panel.svg.fragment').read_bytes())
    display = m.definition['resources']['display']
    result = dict(drawing_bindings(display_ids(m.prefix, display), display), asset_sha256=asset)
    if m.grayscale:
        result['grayscale_sha256'] = sha((m.root / m.grayscale).read_bytes())
    return result


def drawing_bindings(ids, display):
    """Browser renderer bindings: node, text and palette IDs, how many nodes are paths, and their point count."""
    count = display['nodes'] + display['texts']
    bindings = dict(nodes=ids[:display['nodes']], texts=ids[display['nodes']:count], palette=ids[count:],
                    paths=display['paths'], points=display['points'])
    if extended_display(display):
        # An extended display's options, and its glyph outlines' IDs (docs/display.md#extended-drawing).
        from .native import glyph_ids
        prefix = ids[0].rsplit('_node_', 1)[0]
        bindings.update({key: display[key] for key in EXTENDED_KEYS if key in display and not key.startswith('audio')
                         and key not in ('encoderActivity', 'outputLevels')})
        if display.get('glyphs'):
            bindings['glyphSources'] = glyph_ids(prefix, display)
    return bindings


def build(compiler, m, out, overwrite=False):
    """The browser audition of a collection synth or drum, or the page of a note player that
    draws its own (a Machine)."""
    from .native import check_sources, validate_panel
    require(previewed(m), "Browser previews audition synths and drums and show drawing players' pages")
    require(not m.contains(out), 'Keep preview output outside the machine folder')
    executable = shutil.which(str(compiler))
    require(executable is not None, 'Clang++ with wasm32/wasm-ld is required; run python sdk.py doctor --preview')
    compiler = Path(executable).resolve()
    check_sources([m])
    validate_panel(m)
    before = source_hashes(m)
    out = fresh_output(out, overwrite, [m.root])
    if m.kind == 'player':
        compile_player_preview(compiler, m, out)
    else:
        compile_preview(compiler, m.definition, out, m.root, m.sources, m.includes, kind=m.kind)
    (out / 'panel.svg').write_bytes((m.root / 'panel.svg.fragment').read_bytes())
    if m.grayscale:
        (out / 'panel.grayscale.svg').write_bytes((m.root / m.grayscale).read_bytes())
    require(source_hashes(m) == before, 'Source changed during preview build')
    version = subprocess.check_output([str(compiler), '--version'], text=True, timeout=30).splitlines()[0]
    manifest = dict(schema=1, kind='cpp-browser-preview', engine=m.id, root=str(m.root),
                    description=m.description,
                    definition=m.definition, sample_rate=44100,
                    wasm_sha256=sha((out / 'engine.wasm').read_bytes()), sources=before,
                    graphics=graphics_metadata(m), compiler=dict(version=version, sha256=sha(compiler.read_bytes())))
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8', newline='\n')
    preview_bundle(out)
    print(m.name + ' preview built: ' + str(out))
    # The harness auditions sound; a player's page shows in the builder.
    if m.kind != 'player':
        print('Run: python tools/serve_harness.py --preview "' + str(out) + '"')


def preview_bundle(directory, *, require_reference=False):
    """Authenticate preview artifacts, including a declared grayscale variant."""
    directory = long_path(directory)
    require(directory.resolve() == directory, 'Redirected preview directory')
    files = {}
    for name, limit in [('manifest.json', MANIFEST_LIMIT), ('engine.wasm', 1048576), ('panel.svg', ARTWORK_LIMIT)]:
        path = directory / name
        require(path.resolve() == path and path.is_file() and 0 < path.stat().st_size <= limit,
                'Missing, oversized or redirected preview artifact')
        files[name] = path.read_bytes()
    manifest = json.loads(files['manifest.json'])
    require(isinstance(manifest, dict) and isinstance(manifest.get('graphics'), dict), 'Invalid preview manifest')
    if 'grayscale_sha256' in manifest.get('graphics', {}):
        path = directory / 'panel.grayscale.svg'
        require(path.resolve() == path and path.is_file() and 0 < path.stat().st_size <= ARTWORK_LIMIT,
                'Missing, oversized or redirected grayscale preview artifact')
        files['panel.grayscale.svg'] = path.read_bytes()
        require(sha(files['panel.grayscale.svg']) == manifest['graphics']['grayscale_sha256'],
                'Grayscale preview artwork identity mismatch')
    require(isinstance(manifest, dict), 'Invalid preview manifest')
    if manifest.get('kind') == 'cpp-browser-custom-preview':
        require(not require_reference, 'Custom previews are local auditions, not qualified collection inputs')
        from .custom_preview import authenticate
        authenticate(manifest, files)
        return artifact_bundle(files)
    require(set(manifest) == {'schema', 'kind', 'engine', 'root', 'description', 'definition', 'sample_rate', 'wasm_sha256',
                              'sources', 'compiler', 'graphics'}, 'Unexpected preview manifest fields')
    require(type(manifest['schema']) is int and manifest['schema'] == 1 and
            manifest['kind'] == 'cpp-browser-preview' and type(manifest['sample_rate']) is int and
            manifest['sample_rate'] == 44100, 'Unsupported preview contract')
    root = manifest['root']
    require(isinstance(root, str) and Path(root).is_absolute(), 'Invalid machine folder in preview')
    m = machine_at(root)
    require(m.id == manifest['engine'] and previewed(m),
            "Browser previews audition synths and drums and show drawing players' pages")
    require(manifest['sources'] == source_hashes(m), 'Preview is stale; rebuild from current source')
    require(manifest['definition'] == m.definition and manifest['description'] == m.description,
            'Preview controls or description differ from the machine')
    require(manifest['graphics'] == graphics_metadata(m), 'Preview graphics identity mismatch')
    require(sha(files['panel.svg']) == manifest['graphics']['asset_sha256'], 'Preview artwork identity mismatch')
    if m.grayscale:
        require(files.get('panel.grayscale.svg') == (m.root / m.grayscale).read_bytes(),
                'Grayscale preview differs from source')
    require(files['engine.wasm'][:8] == b'\0asm\x01\0\0\0' and
            sha(files['engine.wasm']) == manifest['wasm_sha256'], 'Preview module identity mismatch')
    return artifact_bundle(files)


def artifact_bundle(files):
    mime = {'manifest.json': 'application/json', 'engine.wasm': 'application/wasm',
            'panel.svg': 'image/svg+xml', 'panel.grayscale.svg': 'image/svg+xml'}
    return {'/preview/' + name: (mime[name], data) for name, data in files.items()}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', default='clang++')
    parser.add_argument('--out', required=True, type=Path)
    add_overwrite_argument(parser)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--machine', type=Path, help='Synth folder with machine.json, anywhere')
    source.add_argument('--source', type=Path, help='Local custom-machine directory')
    args = parser.parse_args(argv)
    try:
        if args.source:
            from .custom_preview import build as build_custom
            build_custom(args.cxx, args.source, args.out, args.overwrite)
        else:
            build(args.cxx, machine_at(args.machine), args.out, args.overwrite)
        return 0
    except (ValueError, OSError, ParseError, subprocess.SubprocessError) as error:
        print('FAIL: ' + str(error), file=sys.stderr)
        return 1
