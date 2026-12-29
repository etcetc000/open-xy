"""Build a synth or drum browser audition module, or a drawing note player's page preview, and
authenticate served artifacts."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
from xml.etree.ElementTree import ParseError

from . import audio_telemetry, object_cache, rom_float
from .formats import require, sha
from .svg_safety import ARTWORK_LIMIT
from .definitions import EXTENDED_KEYS, ROOT, extended_display, shift_parameters, synth_shift
from .machines import long_path, machine_at
from .pipeline import NO_WINDOW, add_overwrite_argument, fresh_output
from .language import PORTABLE_STD


VOICE_EXPORTS = ('opxy_preview_abi', 'opxy_state_bytes', 'opxy_state_alignment', 'opxy_parameter_count',
                 'opxy_block_frames', 'opxy_output_channels', 'opxy_sample_rate', 'opxy_output_peak_q31', 'opxy_voice_capacity',
                 'opxy_voice_state', 'opxy_initialize', 'opxy_start', 'opxy_release', 'opxy_destroy', 'opxy_render', 'opxy_preview_model',
                 '__heap_base')
DISPLAY_EXPORTS = tuple('opxy_display_' + name for name in ('abi', 'state_bytes', 'input_bytes', 'frame_bytes', 'state',
                                                            'input', 'frame', 'reset', 'render', 'valid', 'sample'))
# An extended display's: what its input appends, and the browser's control gestures.
EXTENDED_EXPORTS = ('opxy_display_extension', 'opxy_display_audio_words', 'opxy_control_source', 'opxy_control_event')
# A synth's audio snapshots (audioWords), and with the transport its handshake.
AUDIO_EXPORTS = ('opxy_audio_words', 'opxy_audio_track', 'opxy_audio_frame', 'opxy_take_audio')
TRANSPORT_EXPORTS = tuple('opxy_audio_' + name for name in ('capacity', 'sequence', 'requested', 'applied',
                                                            'reset_supported', 'reset'))
# A drawing note player's page (adapters.generate_player_preview): its drawing transport, without a
# sample overview, and a key's press and release and a player step.
PLAYER_EXPORTS = tuple(name for name in DISPLAY_EXPORTS if name != 'opxy_display_sample') + (
    'opxy_player_press', 'opxy_player_release', 'opxy_player_step')
# A drum kit's keys and names (adapters.DRUM_KEYS), which the builder reads.
DRUM_EXPORTS = ('opxy_drum_defaults', 'opxy_drum_model_name', 'opxy_drum_label', 'opxy_drum_count')
# A send effect's workbench module (adapters.generate_effect_preview): its block, parameters and
# buffer, processed in place; with a display the synth path's transport (without a sample overview,
# which the effect's page has none of), with audioWords its snapshots.
EFFECT_EXPORTS = ('opxy_effect_abi', 'opxy_effect_state_bytes', 'opxy_effect_state_alignment', 'opxy_effect_parameter_count',
                       'opxy_effect_block_frames', 'opxy_effect_sample_rate', 'opxy_effect_buffer_words', 'opxy_effect_bus_shift',
                       'opxy_effect_transport', 'opxy_effect_dry_kind', 'opxy_effect_dry_value', 'opxy_effect_left',
                       'opxy_effect_right', 'opxy_effect_parameters', 'opxy_effect_load', 'opxy_effect_reset',
                       'opxy_effect_process', '__heap_base')
EFFECT_AUDIO_EXPORTS = ('opxy_audio_words', 'opxy_audio_capacity', 'opxy_take_audio', 'opxy_audio_sequence')
MANIFEST_LIMIT = 65536
# The maths functions of a romFloat machine (SDK 1.34), which run in the chip's boot ROM on the
# device: the preview computes them itself (docs/api.md#rom-float).
FLOAT_MATHS = 'sdk/host/FloatMaths.cpp'
# Shared inputs of every curated preview; the machine's own folder is added per build.
SDK_SOURCES = ('tooling/preview.py', 'tooling/machine_modules.py', 'tools/check_player_preview.mjs', 'tools/check_effect_preview.mjs', 'sdk/host/effect_preview.cpp.in',
               'sdk/platform/opxy-1.2.1/audio/SendBus.hpp', 'tooling/platform_files.py', 'tooling/boundary.py', 'tooling/runtime.py', 'tooling/definitions.py',
               'tooling/definition_v2.py', 'tooling/parameters.py', 'tooling/parameter_math.py',
               'tooling/contributors.py', 'tooling/graphics.py', 'tools/check_preview_contract.mjs', 'sdk/host/voice_preview.cpp.in',
               'sdk/host/DisplayPreview.cpp', 'sdk/host/DisplayPreviewExtended.cpp', 'tooling/audio_telemetry.py',
               'sdk/platform/blackfin/memory.cpp', FLOAT_MATHS)
SDK_FOLDERS = ('tooling/machines', 'tooling/adapters', 'sdk/include', 'sdk/src', 'sdk/browser', 'sdk/platform/blackfin/freestanding')
FLAGS = ['--target=wasm32', PORTABLE_STD, '-O2', '-ffreestanding', '-fno-exceptions', '-fno-rtti',
         '-fno-threadsafe-statics', '-fno-use-cxa-atexit', '-fno-c++-static-destructors', '-nostdlib',
         '-Wall', '-Werror', '-Wno-unused']
# Fixed browser allowance for code/data/state; no memory growth during audio.
# Native collections have a separate linker limit (builder moduleBytes).
MEMORY = 2 * 1024 * 1024


def float_maths(definition):
    """The preview's own maths functions, for a machine declaring romFloat; none otherwise."""
    return (ROOT / FLOAT_MATHS,) if rom_float.declares(definition) else ()


def link_wasm(compiler, out, units, paths, exports, defines=()):
    """Compile and link units into out/engine.wasm: self-contained, in the fixed allowance, with these exports."""
    from . import runtime
    tables = [ROOT / source for source, _symbol in runtime.LIBRARY.values()]
    command = [compiler, *FLAGS, runtime.TABLES, *defines, *('-I' + str(path) for path in paths),
               *units, *tables, '-o', out / 'engine.wasm',
               '-Wl,--no-entry', '-Wl,-z,stack-size=16384', f'-Wl,--initial-memory={MEMORY}',
               f'-Wl,--max-memory={MEMORY}', *('-Wl,--export=' + name for name in exports)]
    result = subprocess.run([str(x) for x in command], capture_output=True, text=True, timeout=120,
                            creationflags=NO_WINDOW)
    require(result.returncode == 0, 'Preview compilation failed:\n' + result.stderr +
            f'\nCheck the compiler with: python sdk.py doctor --preview --cxx "{compiler}"')


def run_check(script, *arguments):
    """Run a preview contract check from tools/ under node and print what it reports."""
    from .kit_reuse import check
    result = check(['node', str(ROOT / 'tools' / script), *(str(argument) for argument in arguments)],
                   capture_output=True, text=True, timeout=120, creationflags=NO_WINDOW)
    require(result.returncode == 0, 'Preview contract check failed:\n' + result.stdout + result.stderr)
    print(result.stdout.strip())


def link_machine(compiler, out, units, paths, exports, machine, defines=()):
    from . import machine_modules, local_platform
    if machine:
        paths = [*paths, *local_platform.headers(machine.root)]
    if getattr(machine, 'sdk', (1,))[0] == 2 and machine.kind != 'player':
        from .native import controls_defines
        defines = (*defines, *controls_defines(machine))
    link_wasm(compiler, out, [*units, *machine_modules.sources(machine)], paths, exports,
              (*defines, *machine_modules.flags(machine)))


def compile_preview(compiler, definition, out, root, sources=(), includes=(), *, kind='synth', machine=None):
    """One WebAssembly module: the SDK voice preview, the machine's sources and its display transport."""
    from .adapters import generate_display, generate_voice_preview
    from .parameters import paths as parameter_paths
    generated = parameter_paths(out, definition, kind)
    units = [generate_voice_preview(out, definition, kind=kind), *(root / s for s in sources),
             ROOT / 'sdk/platform/blackfin/memory.cpp', *float_maths(definition)]
    generate_display(out, definition=definition, kind=kind, machine=machine)
    display = definition.get('resources', {}).get('display', {})
    extended = extended_display(display)
    units += [out / 'display_binding.cpp',
              ROOT / ('sdk/host/DisplayPreviewExtended.cpp' if extended else 'sdk/host/DisplayPreview.cpp')]
    paths = [ROOT / 'sdk/include', ROOT / 'sdk/platform/blackfin/freestanding', *generated, root,
             *(root / extra for extra in includes), *([] if generated else [out])]
    # A synth with a Shift row (SDK 1.13) also exports the row its display reads.
    exports = VOICE_EXPORTS + DISPLAY_EXPORTS + (('opxy_display_shift',) if kind == 'synth' and synth_shift(definition) else ())
    exports += DRUM_EXPORTS if kind == 'drum' else ()
    exports += EXTENDED_EXPORTS if extended else ()
    if kind == 'synth' and audio_telemetry.words(definition):
        exports += AUDIO_EXPORTS + TRANSPORT_EXPORTS
    elif kind == 'synth' and definition['resources'].get('transport'):
        exports += ('opxy_audio_frame',)
    link_machine(compiler, out, units, paths, exports, machine)
    # A drum kit's model count, for the contract to read every key and model the builder shows.
    models = (definition['resources']['modelCount'],) if kind == 'drum' else ()
    check_runtime(out / 'engine.wasm', display.get('paths', 0), display.get('points', 0), *models)


def effect_exports(definition):
    """The exports of an effect's module, which tools/check_effect_preview.mjs requires exactly."""
    resources = definition['resources']
    exports = EFFECT_EXPORTS
    if 'display' in resources:
        exports += tuple(name for name in DISPLAY_EXPORTS if name != 'opxy_display_sample')
        exports += ('opxy_display_shift',) if shift_parameters(definition) else ()
        exports += EXTENDED_EXPORTS if extended_display(resources['display']) else ()
    return exports + (EFFECT_AUDIO_EXPORTS if audio_telemetry.enabled(definition) else ())


def compile_effect_preview(compiler, m, out):
    """A send effect's workbench module: its wrapper, sources and, with a page, the display
    transport as compile_preview builds it, in the one fixed allowance; the contract is then checked."""
    from .adapters import generate_display, generate_effect_preview
    from .parameters import paths as parameter_paths
    generated = parameter_paths(out, m.definition, m.kind)
    definition = m.definition
    units = [generate_effect_preview(out, m), *(m.root / s for s in m.sources),
             ROOT / 'sdk/platform/blackfin/memory.cpp', *float_maths(definition)]
    display = definition['resources'].get('display')
    if display:
        generate_display(out, definition=definition, kind='effect', machine=m)
        units += [out / 'display_binding.cpp',
                  ROOT / ('sdk/host/DisplayPreviewExtended.cpp' if extended_display(display) else 'sdk/host/DisplayPreview.cpp')]
    paths = [ROOT / 'sdk/include', ROOT / 'sdk/platform/blackfin/freestanding', *generated, m.root,
             *(m.root / extra for extra in m.includes), *([] if generated else [out])]
    exports = effect_exports(definition)
    link_machine(compiler, out, units, paths, exports, m)
    run_check('check_effect_preview.mjs', out / 'engine.wasm', json.dumps(sorted(exports)))


def compile_player_preview(compiler, m, out):
    """A drawing note player's page as one WebAssembly module: its display and player.cpp, drawn
    from its State as on the device, silent (the instrument it plays is not in the preview)."""
    from .adapters import generate_player_preview
    from .native import controls_defines
    exports = PLAYER_EXPORTS + (('opxy_display_extension',) if extended_display(m.definition['resources']['display']) else ())
    from .parameters import paths as parameter_paths
    paths = [ROOT / 'sdk/include', ROOT / 'sdk/platform/blackfin/freestanding',
             *parameter_paths(out, m.definition, m.kind), m.root]
    units = [generate_player_preview(out, m), ROOT / 'sdk/platform/blackfin/memory.cpp', *float_maths(m.definition)]
    # Controls.instrument and shift_presses, as the device unit has them (native.controls_defines).
    link_machine(compiler, out, units, paths, exports, m, controls_defines(m))
    run_check('check_player_preview.mjs', out / 'engine.wasm')


def previewed(m):
    """Whether a machine has a browser preview: a synth or drum kit, or a note player that
    draws its own page."""
    return m.kind in ('synth', 'drum') or m.kind == 'player' and m.display == 'drawing'


def workbench_previewed(m):
    """Whether the workbench can audition a machine: whatever has a browser preview, and a send
    effect. The builder site keeps to previewed."""
    return previewed(m) or m.kind == 'effect'


def has_artwork(m):
    """Whether a machine's preview carries panel artwork: all but an effect without a page of its own."""
    return m.kind != 'effect' or 'display' in m.definition['resources']


def check_runtime(module, paths=0, points=0, models=0):
    """Smoke-test host contracts without requiring a particular sound."""
    run_check('check_preview_contract.mjs', module, paths, points, models)


def sdk_identity(hashes, schema):
    """Keep the v1 inventory. Bind every SDK path and digest in one bounded v2 field."""
    if schema != 2:
        return hashes
    return {'sdk_sha256': sha(json.dumps(hashes, sort_keys=True, separators=(',', ':')).encode())}


def source_hashes(m):
    paths = set(SDK_SOURCES)
    for folder in SDK_FOLDERS:
        paths |= {p.relative_to(ROOT).as_posix() for p in (ROOT / folder).rglob('*')
                  if p.is_file() and '__pycache__' not in p.parts and p.suffix != '.md'}
    # Each file hashed once per process while its size and time stay the same (object_cache.file_identity): a kit
    # export asks this of every machine's preview several times.
    hashes = {name: object_cache.file_identity(ROOT / name) for name in paths}
    hashes = sdk_identity(hashes, m.definition.get('schema'))
    hashes.update({name: object_cache.file_identity(path) for name, path in m.files().items()})
    return dict(sorted(hashes.items()))


def panel_fragment(m):
    """The artwork a preview draws: the machine's own, or for stock artwork, which
    only the device has, a plain stand-in holding every bound ID."""
    from .native import display_ids, own_artwork
    if own_artwork(m):
        return (m.root / 'panel.svg.fragment').read_bytes()
    display = m.definition['resources']['display']
    ids = display_ids(m.prefix, display)
    count = display['nodes'] + display['texts']
    square = 'd="M-3 -3 L3 -3 L3 3 L-3 3 Z" fill="#ffffff" stroke="#ffffff" stroke-width="1"'
    font = 'fill="#ffffff" font-family="UniversNextPro-Light" font-size="16"'
    lines = [f'<g id="{m.prefix}_panel">',
             f'  <text transform="matrix(1 0 0 1 24 120)" {font}>'
             f'{display["artwork"]["stock"]}.svg: stock artwork, drawn on the device</text>',
             *(f'  <path id="{i}" {square}/>' for i in ids[:display['nodes']]),
             *(f'  <text id="{i}" {font}></text>' for i in ids[display['nodes']:count]),
             *(f'  <path id="{i}" {square}/>' for i in ids[count:]), '</g>']
    return ('\n'.join(lines) + '\n').encode('utf-8')


def graphics_metadata(m):
    from .native import display_ids
    asset = sha(panel_fragment(m))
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


def preview_definition(definition):
    """Keep labels and mapping samples, omit code generation and migration metadata."""
    if definition.get('schema') != 2:
        return definition
    visible = dict(definition)
    for key in ('parameters', 'shift'):
        if key in visible:
            visible[key] = [{k: v for k, v in p.items() if k not in ('choiceIds', 'savedChoices')}
                            for p in definition[key]]
    return visible


def manifest_text(manifest):
    """Large choice lists and artwork bindings share the same bounded manifest."""
    if manifest['definition'].get('schema') == 2:
        return json.dumps(manifest, separators=(',', ':')) + '\n'
    return json.dumps(manifest, indent=2) + '\n'


def build(compiler, m, out, overwrite=False):
    """The browser audition of a collection synth, drum or send effect, or the page of a note
    player that draws its own (a Machine). Return the output directory verified below."""
    from .native import check_sources, validate_panel
    require(workbench_previewed(m), "Browser previews audition synths, drums and effects and show drawing players' pages")
    require(not m.contains(out), 'Keep preview output outside the machine folder')
    executable = shutil.which(str(compiler))
    require(executable is not None, 'Clang++ with wasm32/wasm-ld is required; run python sdk.py doctor --preview')
    compiler = Path(executable).resolve()
    check_sources([m])
    drawn = has_artwork(m)
    from .native import own_artwork
    from .adapters.display import envelope_view
    if view := envelope_view(m):
        validate_panel(view)
    if drawn and own_artwork(m):
        validate_panel(m)
    before = source_hashes(m)
    out = fresh_output(out, overwrite, [m.root])
    version = subprocess.check_output([str(compiler), '--version'], text=True, timeout=30).splitlines()[0]
    compiler_sha = object_cache.file_identity(compiler)

    def compiled():
        if m.kind == 'player':
            compile_player_preview(compiler, m, out)
        elif m.kind == 'effect':
            compile_effect_preview(compiler, m, out)
        else:
            compile_preview(compiler, m.definition, out, m.root, m.sources, m.includes, kind=m.kind, machine=m)
        return {p.relative_to(out).as_posix(): p.read_bytes() for p in sorted(out.rglob('*')) if p.is_file()}
    # With kept units (OPXY_BUILD_CACHE): the same machine's preview built before by everything that decides it, its
    # contract checks passed then (kept_preview).
    kept = compiled() if object_cache.folder() is None else \
        object_cache.remembered(preview_facts(m, compiler, version, compiler_sha), out, (), compiled)
    for name, data in kept.items():
        target = out / name
        if not target.is_file():
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
    if drawn:
        (out / 'panel.svg').write_bytes(panel_fragment(m))
    if drawn and m.grayscale:
        (out / 'panel.grayscale.svg').write_bytes((m.root / m.grayscale).read_bytes())
    require(source_hashes(m) == before, 'Source changed during preview build')
    manifest = dict(schema=1, kind='cpp-browser-preview', engine=m.id, root=str(m.root),
                    description=m.description,
                    definition=preview_definition(m.definition), sample_rate=44100,
                    wasm_sha256=sha((out / 'engine.wasm').read_bytes()), sources=before,
                    graphics=graphics_metadata(m) if drawn else {}, compiler=dict(version=version, sha256=compiler_sha))
    (out / 'manifest.json').write_text(manifest_text(manifest), encoding='utf-8', newline='\n')
    preview_bundle(out)
    print(m.name + ' preview built: ' + str(out))
    # The harness auditions sound; a player's page shows in the builder.
    if m.kind != 'player':
        print(run_hint(m, out))
    return out


def preview_facts(m, compiler, version, compiler_sha):
    """Everything but the tooling (object_cache.remembered) that decides machine `m`'s preview module and its contract
    checks: the machine (its definition and every file of it, by its name in it: not where it is, which no byte of the
    module names), the whole SDK tree and the checks by contents, the checkout's names (a header shadowing an included
    one), and Clang, wasm-ld and Node."""
    from .native import controls_defines
    beside = shutil.which('wasm-ld', path=str(Path(compiler).parent))
    node = shutil.which('node')
    return dict(kind='preview', id=m.id, machine_kind=m.kind, definition=m.definition, sources=list(m.sources),
                includes=list(m.includes), grayscale=m.grayscale, display=m.display,
                defines=list(controls_defines(m)) if m.kind == 'player' or m.sdk[0] == 2 else [],
                machine=object_cache.machine_identity(m), sdk=object_cache.sdk_identity(),
                compiler=dict(version=version, sha256=compiler_sha),
                wasm_ld=object_cache.file_identity(beside) if beside else None,
                node=object_cache.file_identity(node) if node else None)


def run_hint(m, out):
    """The command that serves a built preview in the workbench: an effect plays beside a synth."""
    if m.kind == 'effect':
        return 'Run: python tools/serve_harness.py --preview <synth preview> --effect "' + str(out) + '"'
    return 'Run: python tools/serve_harness.py --preview "' + str(out) + '"'


def preview_bundle(directory, *, require_reference=False, prefix='/preview/'):
    """Authenticate preview artifacts, including a declared grayscale variant, as paths under prefix."""
    directory = long_path(directory)
    require(directory.resolve() == directory, 'Redirected preview directory')
    files = {}

    def read(name, limit):
        path = directory / name
        require(path.resolve() == path and path.is_file() and 0 < path.stat().st_size <= limit,
                'Missing, oversized or redirected preview artifact')
        files[name] = path.read_bytes()

    read('manifest.json', MANIFEST_LIMIT)
    read('engine.wasm', 1048576)
    manifest = json.loads(files['manifest.json'])
    require(isinstance(manifest, dict) and isinstance(manifest.get('graphics'), dict), 'Invalid preview manifest')
    # An effect without a page of its own has no artwork; every other preview does.
    if manifest['graphics'] or manifest.get('kind') != 'cpp-browser-preview':
        read('panel.svg', ARTWORK_LIMIT)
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
        return artifact_bundle(files, prefix)
    require(set(manifest) == {'schema', 'kind', 'engine', 'root', 'description', 'definition', 'sample_rate', 'wasm_sha256',
                              'sources', 'compiler', 'graphics'}, 'Unexpected preview manifest fields')
    require(type(manifest['schema']) is int and manifest['schema'] == 1 and
            manifest['kind'] == 'cpp-browser-preview' and type(manifest['sample_rate']) is int and
            manifest['sample_rate'] == 44100, 'Unsupported preview contract')
    root = manifest['root']
    require(isinstance(root, str) and Path(root).is_absolute(), 'Invalid machine folder in preview')
    m = machine_at(root)
    require(m.id == manifest['engine'] and workbench_previewed(m),
            "Browser previews audition synths, drums and effects and show drawing players' pages")
    require(manifest['sources'] == source_hashes(m), 'Preview is stale; rebuild from current source')
    require(manifest['definition'] == preview_definition(m.definition) and manifest['description'] == m.description,
            'Preview controls or description differ from the machine')
    drawn = has_artwork(m)
    require(manifest['graphics'] == (graphics_metadata(m) if drawn else {}), 'Preview graphics identity mismatch')
    if drawn:
        require(sha(files['panel.svg']) == manifest['graphics']['asset_sha256'], 'Preview artwork identity mismatch')
    if drawn and m.grayscale:
        require(files.get('panel.grayscale.svg') == (m.root / m.grayscale).read_bytes(),
                'Grayscale preview differs from source')
    require(files['engine.wasm'][:8] == b'\0asm\x01\0\0\0' and
            sha(files['engine.wasm']) == manifest['wasm_sha256'], 'Preview module identity mismatch')
    return artifact_bundle(files, prefix)


def artifact_bundle(files, prefix):
    mime = {'manifest.json': 'application/json', 'engine.wasm': 'application/wasm',
            'panel.svg': 'image/svg+xml', 'panel.grayscale.svg': 'image/svg+xml'}
    return {prefix + name: (mime[name], data) for name, data in files.items()}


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
