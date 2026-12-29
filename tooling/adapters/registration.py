"""Open-XY adapters / registration."""
import copy
import json
import math
from pathlib import Path
from ..definitions import shift_parameters
from ..formats import require
from ..roles import PresetKind, preset_kind
from ..stock_tables import REGISTRATION as RELOCATED
from ..voice_heap import STANDARD, on_heap
from .common import DEFAULT_PRESET_TEMPLATE
from .controls import track_control
from .display import envelope_view, screen_bytes
from .player import PLAYER_CATALOG_OFFSET


def generate_registration(directory, m, memory=STANDARD):
    """A machine's stock record (and own screen) for the SDK's checked registration, in the
    module memory layout `memory` (a synth with heap voices reserves them as it registers)."""
    p, effect = m.prefix, m.kind == 'effect'
    name = m.native_name.encode('ascii')
    require(1 <= len(name) <= 15 and b'\0' not in name, 'Unsupported inline engine name')
    own = 'fx_' if effect else ''
    addresses = [f'{p}_{own}factory', f'{p}_{own}parameter_name', f'{p}_{own}name',
                 f'{p}_fx_id' if effect else f'{p}_engine_id', f'{p}_{own}page_id']
    declarations = [f'extern const char {symbol}[] __asm__("{symbol}");' for symbol in addresses]
    objects = [f'const opxy::platform::Record record = {{{", ".join(addresses)}, {int(m.kind in ("sample", "drum"))}}};']
    entries, screen = {}, 'nullptr'
    if m.display != 'stock':
        declarations += [f'extern char {p}_screen_state[] __asm__("{p}_screen_state");',
                         *(f'extern const char {p}_screen_{part}[] __asm__("{p}_screen_{part}");'
                           for part in ('vtable', 'asset')),
                         f'char* {p}_screen_ctor(char*, opxy::u32) __asm__("{p}_screen_ctor");']
        objects.append(f'const opxy::platform::Screen screen = {{{p}_screen_state, {screen_bytes(m)}, '
                       f'{p}_screen_vtable, {p}_screen_asset, {p}_screen_ctor}};')
        if m.kind == 'sample':
            # A sample engine keeps its stock page; its own screen has a page of its
            # own, registered and checked apart from the engine.
            declarations.append(f'extern const char {p}_screen_page_id[] __asm__("{p}_screen_page_id");')
            objects.append(f'const opxy::platform::Record screen_record = {{{", ".join(addresses[:4])}, '
                           f'{p}_screen_page_id, 1}};')
            entries[p + '_screen_register()'] = 'sdk_register_screen(&screen_record, &screen)'
            entries[p + '_screen_ready()'] = 'sdk_screen_ready(&screen_record, &screen)'
        else:
            screen = '&screen'
            entries[p + '_screen_register()'] = 'sdk_register_screen(&record, &screen)'
    view = envelope_view(m) if m.kind == 'synth' else None
    functions = []
    if view:
        # The M2 page's screen takes the highest free page slot when it registers,
        # after every other screen (startup); its page is never saved.
        e = view.prefix
        declarations += [f'extern char {e}_screen_state[] __asm__("{e}_screen_state");',
                         *(f'extern const char {e}_screen_{part}[] __asm__("{e}_screen_{part}");'
                           for part in ('vtable', 'asset')),
                         f'char* {e}_screen_ctor(char*, opxy::u32) __asm__("{e}_screen_ctor");',
                         'opxy::u32 sdk_free_page() __asm__("sdk_free_page");',
                         f'opxy::u32 {e}_page() __asm__("{e}_page");']
        objects += [f'opxy::platform::Record envelope_record = {{{", ".join(addresses[:4])}, nullptr, 0}};',
                    f'const opxy::platform::Screen envelope_screen = {{{e}_screen_state, {screen_bytes(view)}, '
                    f'{e}_screen_vtable, {e}_screen_asset, {e}_screen_ctor}};',
                    'opxy::u32 envelope_page;']
        entries[e + '_screen_register()'] = '(envelope_page = envelope_page ? envelope_page : sdk_free_page(), ' \
            'envelope_record.page = reinterpret_cast<const char*>(envelope_page), ' \
            'envelope_page ? sdk_register_screen(&envelope_record, &envelope_screen) : 0)'
        functions.append(f'opxy::u32 {e}_page() {{ return envelope_page && '
                         'sdk_screen_ready(&envelope_record, &envelope_screen) == 1 ? envelope_page : 0; }')
    if effect:
        entries[p + '_fx_register()'] = 'sdk_register_effect(&record)'
        entries[p + '_ready()'] = f'sdk_effect_ready(&record, {screen})'
    else:
        entries[p + '_register()'] = 'sdk_register_engine(&record)'
        if on_heap(m, memory):
            # A synth with heap voices reserves their arena as it first registers on the audio
            # role at boot (VoiceHeap.hpp); an unselected synth in a browser kit never reserves.
            declarations.append(f'opxy::u32 {p}_voice_heap_reserve() __asm__("{p}_voice_heap_reserve");')
            entries[p + '_register()'] = f'({p}_voice_heap_reserve(), sdk_register_engine(&record))'
        if (m.definition['resources'].get('trackControl') or {}).get('pageKeys'):
            # Names the page keys' export, so that the machine's file asks for a base that has them.
            declarations.append('int sdk_control_page_keys() __asm__("sdk_control_page_keys");')
            entries[p + '_register()'] = f"(sdk_control_page_keys(), {entries[p + '_register()']})"
        entries[p + '_record_ready()'] = 'sdk_engine_ready(&record, nullptr)'
        entries[p + '_name_matches(const void* string)'] = 'sdk_name_matches(&record, string)'
        entries[p + '_ready()'] = f'sdk_engine_ready(&record, {screen})'
    declarations += [f'int {signature} __asm__("{signature.split("(")[0]}");' for signature in entries]
    lines = [f"// Generated: {m.id}'s stock identity for the SDK's checked registration.",
             '#include "Registration.hpp"', 'extern "C" {', *declarations, '}', 'namespace {', *objects, '}',
             *(f'int {signature} {{ return {call}; }}' for signature, call in entries.items()), *functions]
    destination = Path(directory) / 'Registration.cpp'
    destination.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    return destination


def generate_registration_stock(directory):
    """The stock tables behind checked registration, from the audited relocated layout."""
    from . import expand
    return expand('registration_stock.cpp.in', RELOCATED, Path(directory) / 'registration_stock.cpp')


def stock_labels(m):
    """Control names as the stock parameter page shows them."""
    return ', '.join(json.dumps(p['label'].lower()) for p in m.definition['parameters'])


# The stock role of each aux track a machine can take over (1-based), as presets name it.
AUX_ROLES = {12: 'cv'}
# The entries of an aux track's Shift + M1 list: its stock role, then machines (AuxTracks.cpp kChoices).
AUX_CHOICES = 32
# The aux presets the device lists, in every folder together, and its folders
# (AuxTracks.cpp kPresets, kFolders).
AUX_PRESETS, AUX_FOLDERS = 64, 16


def check_aux_presets(machines):
    """Refuses a build whose aux preset list the device cannot show whole."""
    paths = {path for m in machines for path in aux_preset_files(m)}
    require(len(paths) <= AUX_PRESETS, f'The aux machines in one build have at most {AUX_PRESETS} presets '
                                       f'together, the role inits included, not {len(paths)}')
    folders = {path.split('/')[2] for path in paths}
    require(len(folders) <= AUX_FOLDERS, f'The aux machines in one build have at most {AUX_FOLDERS} preset '
                                         f'folders together, the roles included, not {len(folders)}')


def aux_preset_files(m):
    """A machine that takes over aux tracks: its definition's presets as the files the
    aux preset list reads (AuxTracks.cpp), by path. Each names the machine in "type"
    and holds its eight controls as instrument presets store them (0..32767). With
    them, an `init` for the stock role of each of its tracks, without controls: it
    gives the track back to that role, so the role is listed for those who only
    choose presets."""
    if preset_kind(m) != PresetKind.AUX:
        return {}
    tracks = track_control(m).get('aux', ())
    parameters = m.definition['parameters']
    # The device lists at most 64 aux presets (AuxTracks.cpp kPresets), the role's init among them.
    names = [name.lower() for name in m.definition['presets']]
    require(len(set(names)) == len(names), 'A machine that takes over aux tracks names its presets apart, ignoring case')
    require(len(names) + len(tracks) <= AUX_PRESETS,
            f'A machine that takes over aux tracks has at most {AUX_PRESETS - 1} presets')
    files = {}
    for track in tracks:
        role = AUX_ROLES[track]
        document = {'platform': 'OP-XY', 'type': role, 'version': 1}
        files[f'content/aux_presets/{role}/init.json'] = (json.dumps(document, indent=2) + '\n').encode()
    for name, preset in m.definition['presets'].items():
        params = [math.floor(preset.get(p['id'], p['default']) * 32767 + 0.5) for p in parameters]
        params += [0] * (8 - len(params))
        document = {'params': params, 'platform': 'OP-XY', 'type': m.id, 'version': 1}
        files[f'content/aux_presets/{m.id}/{name.lower()}.json'] = (json.dumps(document, indent=2) + '\n').encode()
    return files


def catalog_defaults(definition):
    """Eight Q15 stock parameter defaults from normalized definition defaults. A note player
    declaring saveShift (SDK 1.38) keeps its shift row in words 4..7: their defaults are the
    row's, so selecting the player stores them as it stores the four controls'."""
    defaults = [math.floor(p['default'] * 32767 + 0.5) for p in definition['parameters']]
    if definition['resources'].get('saveShift'):
        defaults += [0] * (4 - len(defaults))
        defaults += [math.floor(p['default'] * 32767 + 0.5) for p in shift_parameters(definition)]
    return defaults + [0] * (8 - len(defaults))


def catalog_entry(m):
    """The stock catalog text inserted for a machine, in the reviewed byte layout. A machine
    that takes over aux tracks has none: it is chosen there, never in tracks 1-8's engine list."""
    if preset_kind(m) == PresetKind.AUX:
        return ''
    if m.kind in ('effect', 'player'):
        return (',\n        {\n            "type": ' + json.dumps(m.native_name) +
                ',\n            "id": ' + str(m.identity['effect'] if m.kind == 'effect' else m.identity['player'] + PLAYER_CATALOG_OFFSET) +
                ',\n            "default_params": ' + json.dumps(catalog_defaults(m.definition)) + '\n        }')
    return (',\n        {\n            "type": ' + json.dumps(m.native_name) +
            ',\n            "default_params": ' + json.dumps([16384] * 8 if m.kind == 'drum' else catalog_defaults(m.definition)) + '\n        }\n')


def preset_path(m):
    """content/presets/<id>/default.json for an instrument; None for an effect, a
    player or a machine on an aux track (builder/core.mjs presetPath). An aux machine
    has no catalog entry and keeps its presets under content/aux_presets/ instead
    (aux_preset_files)."""
    return f'content/presets/{m.id}/default.json' if preset_kind(m) == PresetKind.INSTRUMENT else None


def default_preset(m):
    """The generated init preset: catalog defaults merged into the shared template
    (tooling/default_preset.json, also embedded into builder/core.mjs's defaultPreset).
    Engine controls come from the catalog, never from a copied factory sound."""
    from . import catalog_entry
    entry = json.loads(catalog_entry(m).strip().lstrip(','))
    amp = m.preset_defaults.get('amp', {})
    preset = copy.deepcopy(DEFAULT_PRESET_TEMPLATE)
    preset['engine']['params'] = list(entry['default_params'])
    # Match a device-saved minimum amp release: the stored endpoint is 32767.
    preset['envelope']['amp'].update(amp)
    if 'volume' in m.preset_defaults:
        preset['engine']['volume'] = m.preset_defaults['volume']
    preset['type'] = entry['type']
    return preset


def preset_files(m):
    """The machine's init preset, then its own presets (tooling.machines.read_presets):
    each a version 4 preset of this machine, pointing at no samples or, for a sample
    engine shipping its own (SDK 1.10), at one of those. Its own default replaces the
    generated init preset (builder/core.mjs presetFiles)."""
    path = preset_path(m)
    if not path:
        return {}
    presets = m.presets or {}
    files = {} if 'default' in presets else {path: default_preset(m)}
    for name, preset in presets.items():
        files[f'content/presets/{m.id}/{name}.json'] = preset
    return files
