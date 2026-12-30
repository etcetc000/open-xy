"""Open-XY adapters / display."""
import json
from pathlib import Path
from .. import audio_telemetry
from ..definitions import extended_display, validate_definition
from ..stock_tables import REGISTRATION as RELOCATED
from .common import loaded, stock_identity
from .drum import kit_controls, played_pad, selected_key
from .render import render, template


def drawing_layout(display):
    """Frame byte layout shared by the C++ frame and the browser."""
    if extended_display(display):
        return extended_layout(display)
    paths, points, nodes, texts, palette = (display[k] for k in ('paths', 'points', 'nodes', 'texts', 'palette'))
    path_bytes = 4 + 8 * points
    # An empty path or text array keeps one unused element (draw.hpp).
    nodes_at = max(paths, 1) * path_bytes
    texts_at = nodes_at + 28 * nodes
    header_at = texts_at + 36 * max(texts, 1)
    return dict(PATHS=paths, POINTS=points, NODES=nodes, TEXTS=texts, PALETTE=palette, PATH_BYTES=path_bytes,
                FRAME_NODES_AT=nodes_at, FRAME_TEXTS_AT=texts_at, FRAME_HEADER_AT=header_at,
                FRAME_BYTES=header_at + 32)


def extended_layout(display):
    """An extended frame's byte layout (draw.hpp ExtendedFrame, GlyphFrame): its path and node
    types, then the glyph selectors after the header."""
    paths, points, nodes, texts, palette = (display[k] for k in ('paths', 'points', 'nodes', 'texts', 'palette'))
    commands = display.get('commands', 0)
    if display.get('quadratic'):
        path_bytes, points_at = 8 + 20 * commands, 8
    else:
        points_at = 8 if display.get('countedPaths') else 4
        path_bytes = points_at + 8 * points
    node_bytes = 32 if display.get('affine') else 28
    nodes_at = max(paths, 1) * path_bytes
    texts_at = nodes_at + node_bytes * nodes
    header_at = texts_at + 36 * max(texts, 1)
    return dict(PATHS=paths, POINTS=points, COMMANDS=commands, NODES=nodes, TEXTS=texts, PALETTE=palette,
                PATH_BYTES=path_bytes, POINTS_AT=points_at, NODE_BYTES=node_bytes, FRAME_NODES_AT=nodes_at,
                FRAME_TEXTS_AT=texts_at, FRAME_HEADER_AT=header_at, FRAME_GLYPHS_AT=header_at + 32,
                FRAME_BYTES=header_at + 32 + 4 * display.get('glyphs', 0))


def extended_frame(display):
    """The C++ type of an extended display's frame, spelled as draw.hpp's aliases resolve."""
    layout, flag = extended_layout(display), lambda k: 'true' if display.get(k) else 'false'
    size = layout['COMMANDS'] if display.get('quadratic') else layout['POINTS']
    frame = (f"opxy::draw::ExtendedFrame<{layout['PATHS']}, {size}, {layout['NODES']}, {layout['TEXTS']}, "
             f"{layout['PALETTE']}, {flag('affine')}, {flag('cubic')}, {display.get('openPaths', 0)}u, "
             f"{display.get('segmentPaths', 0)}u, {flag('quadratic')}, {flag('countedPaths')}>")
    if display.get('rgba'):
        frame = f'opxy::draw::RgbaFrame<{frame} >'
    if display.get('glyphs'):
        frame = f"opxy::draw::GlyphFrame<{frame}, {display['glyphs']}, {display['glyphDefinitions']}, {display['glyphStart']}>"
    return frame


def player_frame(display):
    """The C++ type of a note player's frame, as its display.h names it."""
    if extended_display(display):
        return extended_frame(display)
    return 'opxy::draw::Frame<{PATHS}, {POINTS}, {NODES}, {TEXTS}, {PALETTE}>'.format(**drawing_layout(display))


def display_extension(definition):
    """What an extended display's input appends to draw::Input, as the browser reads it
    (display.mjs): 1 sixteen audio words, 2 the transport's 256 and its handshake, 4 the encoders,
    8 stock's output and input levels."""
    display = definition['resources']['display']
    audio = (2 if audio_telemetry.wide(definition) else 1) if display.get('audioWords') else 0
    return audio | (4 if display.get('encoderActivity') else 0) | (8 if display.get('outputLevels') else 0)


def display_input_type(definition):
    name = audio_telemetry.input_type(definition)
    name = 'Encoder' + name if definition['resources']['display'].get('encoderActivity') else name
    return f'WithOutputLevels<draw::{name}>' if definition['resources']['display'].get('outputLevels') else name


def screen_bytes(m):
    """Renderer object size: the 76-byte stock screen, then the renderer's words
    (ScreenDrawing.hpp). The generated renderer asserts its C++ object has this size."""
    display = m.definition['resources']['display']
    # Nodes; text leaves and each slot's applied 24 characters; palette; frame
    # delta; then validated geometry and applied key per path (one word each when absent).
    texts, paths = max(display['texts'], 1), max(display['paths'], 1)
    words = display['nodes'] + 7 * texts + display['palette'] + 1 + 2 * paths
    if extended_display(display):
        # ExtendedDrawing.hpp: a palette word even without a palette, each node's authored
        # visibility byte (whole words), and the glyph atlas's definitions and buffers.
        words += (display['palette'] == 0) + (display['nodes'] + 3) // 4
        glyphs = display.get('glyphs', 0)
        return 76 + 4 * words + (1032 * display['glyphDefinitions'] + 28 * glyphs + 4 if glyphs else 0)
    return 76 + 4 * words


def screen_arguments(machine, definition, kind, raw):
    """Only the callback sees a kind-specific view. Renderers keep the ABI 7 snapshot."""
    if getattr(machine, 'sdk', (1,))[0] != 2:
        return dict(HISTORY='', RESET_HISTORY='', SCREEN=raw)
    target = {'synth': 'Synth', 'drum': 'Kit', 'effect': 'Effect', 'sample': 'Sample', 'player': 'Player'}[kind]
    flags = display_extension(definition)
    return dict(HISTORY='namespace { opxy::detail::abi::ScreenHistory screen_history; }\n',
                RESET_HISTORY='screen_history = {}; ',
                SCREEN=f'opxy::detail::abi::screen<opxy::{target}ScreenInput, {flags}>({raw}, screen_history)')


def generate_display(directory, *, machine=None, definition=None, kind="synth", namespace=None, symbol_prefix=None, binding_namespace="binding"):
    """Same authored display callback for host, WebAssembly and native wrappers."""
    if definition is None:
        definition, assignment = machine.definition, stock_identity(machine)
        kind = getattr(machine, 'kind', kind)
    else:
        validate_definition(definition, kind)
        assignment = {'symbol_prefix': 'local_preview'}
    namespace, prefix = namespace or definition['id'], symbol_prefix or assignment['symbol_prefix']
    display = definition['resources']['display']
    if machine is not None and loaded(machine):
        return generate_loaded_display(Path(directory), machine, namespace, prefix)
    if extended_display(display):
        effect = (machine.kind if machine is not None else kind) == 'effect'
        return generate_extended_display(Path(directory), definition, namespace, prefix, effect, machine, kind)
    layout = drawing_layout(display)
    frame = 'opxy::draw::Frame<{PATHS}, {POINTS}, {NODES}, {TEXTS}, {PALETTE}>'.format(**layout)
    header = render('display_binding',
        NAMESPACE=namespace,
        FRAME=frame,
        STATEBYTES=display['stateBytes'],
        STATEALIGNMENT=display['stateAlignment'],
        PREFIX=prefix) + '\n'
    source = render('display_body',
        **screen_arguments(machine, definition, kind, '*input'),
        FRAME_BYTES=layout['FRAME_BYTES'],
        PATH_BYTES=layout['PATH_BYTES'],
        FRAME_NODES_AT=layout['FRAME_NODES_AT'],
        FRAME_TEXTS_AT=layout['FRAME_TEXTS_AT'],
        FRAME_HEADER_AT=layout['FRAME_HEADER_AT'],
        PREFIX=prefix,
        NAMESPACE=namespace) + '\n'
    directory = Path(directory)
    header = header.replace('namespace binding', 'namespace '+binding_namespace).replace('opxy::binding', 'opxy::'+binding_namespace)
    source = source.replace('opxy::binding', 'opxy::'+binding_namespace)
    base = 'display'
    if isinstance(machine, EnvelopeView):
        base = 'envelope'
        header = header.replace('"display.h"', '"envelope.h"')
        source = source.replace('"display.cpp"', '"envelope.cpp"').replace('"display_binding.hpp"', '"envelope_binding.hpp"')
    (directory / (base + '_binding.hpp')).write_text(header, encoding='utf-8', newline='\n')
    (directory / (base + '_binding.cpp')).write_text(source, encoding='utf-8', newline='\n')


def generate_loaded_display(directory, m, namespace, prefix):
    """A loaded synth's display unit (its GUI part's first entries, tooling/loadable/xymod.py GUI_ENTRIES): its own
    display_reset and display behind C entry points. The base clears the frame's path keys on a reset and checks every
    frame before applying it (LoadPages.hpp displayReset, frameValid), so a fix there reaches the file without a
    rebuild."""
    display = m.definition['resources']['display']
    layout = drawing_layout(display)
    source = render('loaded_display',
        **screen_arguments(m, m.definition, m.kind, '*input'),
        **{key: layout[key] for key in ('FRAME_BYTES', 'PATH_BYTES', 'FRAME_NODES_AT', 'FRAME_TEXTS_AT', 'FRAME_HEADER_AT')},
        FRAME=player_frame(display),
        STATE_BYTES=display['stateBytes'],
        STATE_ALIGNMENT=display['stateAlignment'],
        PREFIX=prefix,
        NAMESPACE=namespace) + '\n'
    (directory / 'display_binding.cpp').write_text(source, encoding='utf-8', newline='\n')


def generate_extended_display(directory, definition, namespace, prefix, effect=False, machine=None, kind="synth"):
    """An extended display's binding (docs/display.md#extended-drawing): its frame and input
    types, and the audio and encoder snapshots the renderer gives its input."""
    display = definition['resources']['display']
    layout, frame, input_type = extended_layout(display), extended_frame(display), display_input_type(definition)
    header = render('extended_binding',
        NAMESPACE=namespace,
        INPUT_TYPE=input_type,
        FRAME=frame,
        STATEBYTES=display['stateBytes'],
        STATEALIGNMENT=display['stateAlignment'],
        DISPLAY_GET_FULLCANVAS='true' if display.get('fullCanvas') else 'false',
        GET=display.get('audioWords', 0),
        DISPLAY_EXTENSION=display_extension(definition),
        PREFIX=prefix) + '\n' + audio_binding(definition, prefix, effect) + encoder_binding(display) + levels_binding(display)
    glyphs = (f"              __builtin_offsetof(Frame, glyphs) == {layout['FRAME_GLYPHS_AT']} &&\n"
              if display.get('glyphs') else '')
    member = 'commands' if display.get('quadratic') else 'points'
    source = render('extended_body',
        **screen_arguments(machine, definition, kind, '*input'),
        FRAME_BYTES=layout['FRAME_BYTES'],
        PATH_BYTES=layout['PATH_BYTES'],
        NODE_BYTES=layout['NODE_BYTES'],
        MEMBER=member,
        POINTS_AT=layout['POINTS_AT'],
        FRAME_NODES_AT=layout['FRAME_NODES_AT'],
        FRAME_TEXTS_AT=layout['FRAME_TEXTS_AT'],
        FRAME_HEADER_AT=layout['FRAME_HEADER_AT'],
        GLYPHS=glyphs,
        PREFIX=prefix,
        NAMESPACE=namespace) + '\n'
    (directory / 'display_binding.hpp').write_text(header, encoding='utf-8', newline='\n')
    (directory / 'display_binding.cpp').write_text(source, encoding='utf-8', newline='\n')


def audio_binding(definition, prefix, effect=False):
    """How the renderer fills an extended display's audio snapshot: through the native transport
    on the device, and from the browser host in previews. An effect's screen reads its send's
    words under its effect key (AudioTransportNative.hpp effect_key)."""
    host = 'namespace opxy { namespace binding {\ninline void audio_screen_reset() {}\n' \
           'inline void snapshot_audio(DisplayInput&) {}\ninline void finish_audio(DisplayInput&) {}\n}}\n'
    if not audio_telemetry.words(definition):
        return host
    wide = audio_telemetry.wide(definition)
    metadata = ''
    if wide:
        reset = int(bool(audio_telemetry.display(definition).get('audioReset')))
        metadata = render('audio_binding_body', RESET=reset) + '\n'
    symbol = prefix + ('_fx_id' if effect else '_engine_id')
    key = 'platform::telemetry::effect_key | ' if effect else ''
    return render('audio_binding',
        SYMBOL=symbol,
        KEY=key,
        CAPACITY=audio_telemetry.capacity(definition),
        METADATA=metadata,
        WIDE='input.audio_reset_request' if wide else '0',
        HOST=host) + '\n'


def encoder_binding(display):
    if not display.get('encoderActivity'):
        return 'namespace opxy { namespace binding { inline void snapshot_encoders(DisplayInput&) {} }}\n'
    return template('encoder_binding_body') + '\n'


def levels_binding(display):
    """Stock's output and input levels on an extended display's input (outputLevels)."""
    if not display.get('outputLevels'):
        return 'namespace opxy { namespace binding { inline void snapshot_levels(DisplayInput&) {} }}\n'
    return template('levels_binding_body') + '\n'


def generate_screen_order(directory, *, input_overlay=False):
    """The compositor traversal over the relocated screen slots."""
    from . import expand
    values = dict(RELOCATED, INPUT_FRAME_DECLARATION='', INPUT_FRAME_CALL='')
    if input_overlay:
        values['INPUT_FRAME_DECLARATION'] = 'void sdk_input_monitor_frame(opxy::u32, opxy::u32) __asm__("sdk_input_monitor_frame");\n'
        values['INPUT_FRAME_CALL'] = '    if (cursor->page == 0 || (cursor->page == 63 && selected == 63)) sdk_input_monitor_frame(cursor->page, selected);\n'
    return expand('screen_order.cpp.in', values, Path(directory) / 'screen_order.cpp')


class EnvelopeView:
    """A stock-voice synth's own M2 page (resources.envelopeDisplay) as the display,
    screen and artwork steps see a machine: prefix <prefix>_env, asset <id>_env.svg,
    authored envelope.h, envelope.cpp and envelope.svg.fragment, display namespace
    <id>::envelope. Its page is chosen at startup, not numbered in a layout."""
    kind = 'synth'
    display = 'drawing'
    grayscale = None
    fragment = 'envelope.svg.fragment'

    def __init__(self, machine):
        self.sdk = machine.sdk
        self.machine, self.id, self.root = machine, machine.id, machine.root
        self.prefix, self.native_name = machine.prefix + '_env', machine.native_name + '_env'
        resources = machine.definition['resources']
        self.definition = dict(machine.definition, resources=dict(resources, display=resources['envelopeDisplay']))

    def source(self, relative=''):
        return self.machine.source(relative)


def envelope_view(m):
    """A machine's own M2 page, or None."""
    return EnvelopeView(m) if 'envelopeDisplay' in m.definition['resources'] else None


def generate_screen(directory, m):
    """The machine's renderer: its display shape and artwork IDs as data for the
    SDK renderer (ScreenDrawing.hpp), and its exported screen symbols. Compiled
    after the display binding it includes."""
    from ..native import display_ids
    ids = display_ids(m.prefix, m.definition['resources']['display'])
    table = ''.join(f'    "{name}",\n' for name in ids)
    if extended_display(m.definition['resources']['display']):
        return generate_extended_screen(Path(directory), m, ids, table)
    drum = getattr(m, 'kind', 'synth') == 'drum'
    display = m.definition['resources']['display']
    envelope = isinstance(m, EnvelopeView)
    borrow = display.get('borrow', [])
    def origin(b, axis):
        return round(b.get('origin', (0, 0))[axis] * 1024)
    borrowed = ''.join(f'    {{{b["node"]}, "{b["from"]}", "{b["id"]}", {origin(b, 0)}, {origin(b, 1)}}},\n'
                       for b in borrow) or '    {0, "", "", 0, 0},\n'
    source = render('screen',
        NATIVE_NAME=display.get('artwork', {}).get('stock', m.native_name),
        BINDING='envelope' if envelope else 'display',
        STOCK_ARTWORK='true' if 'artwork' in display else 'false',
        ENVELOPE='true' if envelope else 'false',
        BORROW_COUNT=len(borrow), BORROW_SIZE=max(1, len(borrow)), BORROW=borrowed,
        COUNT=len(ids),
        PLAYED_PAD_M='true' if played_pad(m) else 'false',
        DRUM_AND_NOT_PLAYED_PAD_M='true' if drum and (not played_pad(m)) else 'false',
        GETATTR_M_KIND_SYNTH_SAMPLE='true' if getattr(m, 'kind', 'synth') == 'sample' else 'false',
        GETATTR_M_SDK_1_0_1_15='true' if getattr(m, 'sdk', (1, 0)) >= (1, 15) else 'false',
        KIT_CONTROLS_M_3='true' if kit_controls(m) & 3 else 'false',
        SELECTED_KEY_M='true' if selected_key(m) else 'false',
        TABLE=table,
        PREFIX=m.prefix,
        PAGE_LIMIT=RELOCATED['PAGE_LIMIT'],
        SCREEN_BYTES=screen_bytes(m)) + '\n'
    destination = Path(directory) / ('envelope_screen.cpp' if envelope else 'screen.cpp')
    destination.write_text(source, encoding='utf-8', newline='\n')
    return destination


def glyph_tables(m, owner):
    """Declare and bind the renderer's immutable outline IDs only for glyph frames."""
    from ..native import glyph_ids
    glyphs = glyph_ids(m.prefix, m.definition['resources']['display'])
    if not glyphs:
        return '', ''
    names = ', '.join(json.dumps(name) for name in glyphs)
    return (f'    static const char* const glyph_ids[{len(glyphs)}];\n',
            f'const char* const {owner}::glyph_ids[{len(glyphs)}] = {{{names}}};\n')


def generate_extended_screen(directory, m, ids, table):
    """An extended display's renderer (ExtendedDrawing.hpp), with its glyph outlines' IDs: a
    synth's, an effect's or, from SDK 1.28, a drum kit's, which keeps a kit's played-pad
    snapshot, selected key and Shift cells."""
    flag = lambda value: 'true' if value else 'false'
    drum = getattr(m, 'kind', 'synth') == 'drum'
    declare, define = glyph_tables(m, 'Machine')
    source = render('extended_screen',
        NATIVE_NAME=m.native_name,
        COUNT=len(ids),
        DECLARE=declare,
        GETATTR_M_SDK_1_0_1_15='true' if getattr(m, 'sdk', (1, 0)) >= (1, 15) else 'false',
        FLAG=flag(drum),
        FLAG_5=flag(drum and played_pad(m)),
        FLAG_6=flag(drum and selected_key(m)),
        FLAG_7=flag(drum and kit_controls(m) & 3),
        TABLE=table,
        DEFINE=define,
        PREFIX=m.prefix,
        PAGE_LIMIT=RELOCATED['PAGE_LIMIT'],
        SCREEN_BYTES=screen_bytes(m)) + '\n'
    destination = directory / 'screen.cpp'
    destination.write_text(source, encoding='utf-8', newline='\n')
    return destination
