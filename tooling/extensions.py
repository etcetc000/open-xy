"""Firmware extensions: folders of their own, like machines, against the SDK's contracts.

An extension folder holds extension.json (its ID, the site's text, and the claims,
actions and capabilities it uses), extension.cpp and tests/. A settings extension
holds only extension.json: it declares capabilities and links no code. The SDK
holds the registry of claims, actions and capabilities (PROFILE) and the runtime;
a build's collection lists the extensions it links, in callback order. No dynamic
loading or arbitrary hooks.
"""
from dataclasses import dataclass, field
from pathlib import Path
import re
import sys
import base64
import hashlib
from .contract import MAX_EXTENSIONS
from .contributors import validate_source_boundary
from .formats import require
from .pipeline import PROFILE as FIRMWARE_PROFILE, ROOT, document

PROFILE = 'profiles/extensions.json'

NAME = re.compile(r'[a-z][a-z0-9_]{0,31}')
# IDs name an object beside the SDK's own (sdk/extension_<id>.o) and a C++ namespace.
RESERVED = {'runtime', 'collection', 'stock', *'''alignas alignof and and_eq asm auto bitand bitor bool break
    case catch char char16_t char32_t class compl const constexpr const_cast continue decltype default delete
    do double dynamic_cast else enum explicit export extern false float for friend goto if inline int long
    mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected public register
    reinterpret_cast return short signed sizeof static static_assert static_cast struct switch template this
    thread_local throw true try typedef typeid typename union unsigned using virtual void volatile wchar_t
    while xor xor_eq'''.split()}
# The site's row and details: one line saying what it does and how, and an
# optional note for its one limit. Short on purpose: people scan, not read.
# A settings page in stock's settings screen (COM, extension.json "settings_page"): a title and 1-12 rows, each
# a label and 2-8 values, or a label and a text shown beside it (an info row). Stock's own text is short and lowercase.
SETTING_TEXT = re.compile(r'[a-z0-9.+/-][a-z0-9 .+/-]*')
SETTING_LIMITS = {'title': 12, 'label': 16, 'value': 8, 'text': 16, 'rows': 12, 'values': 8, 'pages': 4}
TEXT_LIMITS = {'name': 32, 'description': 140, 'note': 100}
HEADER = 'sdk/include/opxy/extension/Extension.hpp'
DEVICE_IDENTITY_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]opxy/(?:(?:v1/)?device_identity|system/(?:DeviceSeed|DeviceIdentity|device_identity))\.hpp[>"]|\bopxy_device_identity\b', re.M)
RUNTIME = 'sdk/platform/common/extension/ExtensionRuntime.hpp'
SOURCE_SUFFIXES = ('.cpp', '.cc', '.h', '.hpp', '.inc')

# Stock Drumline's second page (docs/extensions/drumline-page.md): 1-4 parameters packed into
# 16 code bits of a pad's word +0x00; a send's choices are the SDK's per-key codes.
DRUMLINE_PAGE_LABEL = 'Drumline page 2'
DRUMLINE_SEND_CHOICES = ('TRK', '0', '17', '33', '50', '67', '83', '100')
DRUMLINE_ROLES = {'send1': 1, 'send2': 2}
DRUMLINE_TEXT = re.compile(r'[ -~]{1,7}')
DRUMLINE_CODE_BITS = 16


def registry():
    """The claims and actions an extension may declare: SDK contracts. Claims are
    data (a label, the key it governs and, optionally, the stock pages it applies
    on, whether Shift, Record and BAR are held or released, and "withholds": true for a claim whose
    owner may keep a press, and its release, from stock); actions are one bit each
    in RUNTIME."""
    data = document(ROOT / PROFILE)
    require(set(data) == {'schema', 'claims', 'actions', 'capabilities'} and data['schema'] == 5, 'Invalid extension registry')
    claims, actions = data['claims'], data['actions']
    require(isinstance(claims, dict) and isinstance(actions, dict), 'Claims and actions are registries')
    require(len(claims) <= 32 and len(actions) <= 32, 'At most 32 claims and 32 actions')
    for name, claim in claims.items():
        require(NAME.fullmatch(name) and isinstance(claim, dict) and
                {'label', 'key'} <= set(claim) <= {'label', 'key', 'chords', 'pages', 'shift', 'record', 'bar', 'withholds'},
                'Invalid claim: ' + name)
        require(isinstance(claim['label'], str) and 0 < len(claim['label']) <= 40,
                'A claim\'s label is 1 to 40 characters: ' + name)
        require(type(claim['key']) is int and 0 <= claim['key'] < 256, 'A claim\'s key is 0 to 255: ' + name)
        if 'chords' in claim:
            chords = claim['chords']
            require(claim['key'] < 56 and not 26 <= claim['key'] < 50 and isinstance(chords, list) and chords and
                    all(type(k) is int and 0 <= k < 56 and not 26 <= k < 50 and k != claim['key'] for k in chords) and
                    len(set(chords)) == len(chords), 'Invalid chord claim: ' + name)
            # The router owns a chord's keys: no conditions, and nothing to withhold.
            require(not {'pages', 'shift', 'record', 'bar', 'withholds'} & set(claim),
                    'A chord claim takes no pages, shift, record, bar or withholds: ' + name)
        pages = claim.get('pages', [0])
        require(isinstance(pages, list) and 0 < len(pages) <= 4 and
                all(type(p) is int and 0 <= p < 256 for p in pages) and len(set(pages)) == len(pages),
                'A claim\'s pages are 1 to 4 distinct page numbers, 0 to 255: ' + name)
        for condition in ('shift', 'record', 'bar'):
            require(claim.get(condition, 'held') in ('held', 'released'),
                    'A claim\'s %s is "held" or "released": %s' % (condition, name))
        require('record' not in claim or claim['key'] != 50,
                'A claim on Record cannot ask whether Record is held: ' + name)
        require('bar' not in claim or claim['key'] != 25,
                'A claim on BAR cannot ask whether BAR is held: ' + name)
        # A withholding claim keeps a press, and so its release, from stock: not
        # an encoder (stock's pending clicks) or Shift (whose release it tracks).
        require('withholds' not in claim or (claim['withholds'] is True and
                                             not 10 <= claim['key'] <= 13 and claim['key'] != 55),
                'A withholding claim is not on an encoder or Shift: ' + name)
    for name, action in actions.items():
        require(NAME.fullmatch(name) and isinstance(action, dict) and set(action) <= {'requires', 'event', 'exclusive'} and
                ('requires' not in action or action['requires'] in claims) and
                ('event' not in action or (action['event'] == 'motion' and 'requires' not in action)) and
                ('exclusive' not in action or type(action['exclusive']) is bool), 'Invalid action: ' + name)
    return claims, actions



def capabilities():
    """The registry's capabilities: each is the firmware profile service of the same name,
    which only extensions that declare it use. A capability carries no fields, or one
    whole-number `setting` (label, unit, minimum, maximum, default) whose edit lists the
    reviewed bytes of every value in `choices`, or `"build": true`. Each other capability
    needs at least one fixed edit (no `choices`) whose bytes differ from stock: that edit
    says whether the capability is on, since a setting's bytes may equal stock's
    (release_floor's -66 dB).

    A build capability (docs/cpu-capabilities.md) is chosen when the firmware is built
    (`sdk.py build` or the builder), never written into an existing image: its edits may be
    hooks into SDK code its service links, or data moves (fast_memory: tooling/data_moves.py,
    whose edits only a build capability has). Each of its fixed-byte (limit) edits is marked
    `"build": true` in the firmware profile, so the profile itself tells it apart from an image
    capability's (load_governor has only such edits). A build capability has no setting: it is on in
    every build whose extensions declare it, and off in every other. One with `units` (fast_helpers)
    has no edit at all: on, it chooses the source of the SDK units it names (tooling/native.py
    UNIT_SOURCES); no stock byte depends on it. A hook build capability whose service also changes
    the code generated for every machine (idle: the voice and effect adapters) says so with
    `"adapters": true`: a browser kit, whose objects serve every selection, refuses it
    (adapter_capabilities). One for developers alone (`"development": true`, dev_tools) is in no published
    kit (development_capabilities). A step capability (`"step": true`, hot_code) has no edit either: on, it
    runs a step of the SDK's own on the built image (step_capabilities). A switch (`"switch": true`,
    l2_loader) is a hook build capability whose edits and units a browser kit carries beside the build
    without it (switch_capabilities)."""
    data, firmware = document(ROOT / PROFILE)['capabilities'], document(ROOT / FIRMWARE_PROFILE)
    require(isinstance(data, dict) and len(data) <= 32, 'Capabilities are a registry')
    for name, capability in data.items():
        edits = [p for p in firmware['patches'] if p.get('service') == name]
        require(NAME.fullmatch(name) and firmware['services'].get(name) == [name], 'Invalid capability: ' + name)
        if capability.get('step') is not None:
            # A build capability whose work is a step after the link: no edit, no setting.
            require(capability == {'build': True, 'step': True} and not edits, 'Invalid build capability: ' + name)
            continue
        if capability.get('build') is not None and 'units' in capability:
            # A build capability that only chooses SDK units' sources: no edit, units by name, no setting.
            units = capability['units']
            require(capability.get('build') is True and set(capability) == {'build', 'units'} and
                    not edits and isinstance(units, list) and units and len(set(units)) == len(units) and
                    all(isinstance(u, str) and NAME.fullmatch(u) for u in units),
                    'Invalid build capability: ' + name)
            continue
        if capability.get('switch') is not None:
            # A switch: hooks and build-marked fixed bytes, as below; no setting.
            require(capability == {'build': True, 'switch': True} and edits and
                    all((p['kind'] == 'hook' or p['kind'] == 'limit' and p.get('build') is True) and
                        'choices' not in p and 'setting' not in p for p in edits),
                    'Invalid build capability: ' + name)
            continue
        if capability.get('build') is not None:
            # Hooks, data moves, and fixed bytes each marked as the build's (the profile's own record
            # that the edit is a build capability's); no setting.
            require(capability in ({'build': True}, {'build': True, 'adapters': True}, {'build': True, 'development': True})
                    and edits and
                    all((p['kind'] in ('hook', 'move') or p['kind'] == 'limit' and p.get('build') is True) and
                        'choices' not in p and 'setting' not in p for p in edits),
                    'Invalid build capability: ' + name)
            continue
        require(not any('build' in p for p in edits), 'Only a build capability marks its edits as the build ones: ' + name)
        # Fixed bytes only, so the builder can tell from an image that a capability is on.
        require(edits and all(p['kind'] == 'limit' for p in edits), 'Invalid capability: ' + name)
        require(any('choices' not in p and p['before'] != p['after'] for p in edits),
                'A capability needs a fixed edit that marks it on: ' + name)
        require(capability == {} or set(capability) == {'setting'}, 'Invalid capability: ' + name)
        chosen = [p for p in edits if 'setting' in p or 'choices' in p]
        if capability:
            spec = capability['setting']
            require(isinstance(spec, dict) and set(spec) == {'label', 'unit', 'minimum', 'maximum', 'default'} and
                    all(isinstance(spec[k], str) and 0 < len(spec[k]) <= 24 for k in ('label', 'unit')) and
                    all(type(spec[k]) is int for k in ('minimum', 'maximum', 'default')) and
                    spec['minimum'] <= spec['default'] <= spec['maximum'], 'Invalid capability setting: ' + name)
            values = {str(v) for v in range(spec['minimum'], spec['maximum'] + 1)}
            require(chosen and all(p.get('setting') == name and isinstance(p.get('choices'), dict) and
                                   set(p['choices']) == values and p['after'] == p['choices'][str(spec['default'])] and
                                   all(len(bytes.fromhex(b)) == p['length'] for b in p['choices'].values())
                                   for p in chosen), 'Invalid capability setting edits: ' + name)
        else:
            require(not chosen, 'Invalid capability: ' + name)
    return tuple(data)


def capability_settings():
    """Capability name -> its setting (label, unit, minimum, maximum, default), for those with one."""
    return {name: c['setting'] for name, c in document(ROOT / PROFILE)['capabilities'].items() if 'setting' in c}


def build_capabilities():
    """The registry's build capabilities (capabilities): chosen at build time only."""
    return tuple(name for name, c in document(ROOT / PROFILE)['capabilities'].items() if c.get('build'))


def adapter_capabilities():
    """The registry's build capabilities that change the code generated for every machine
    (`"adapters": true`, idle): a browser kit cannot carry them (tooling/browser_kit.py)."""
    return tuple(name for name, c in document(ROOT / PROFILE)['capabilities'].items() if c.get('adapters'))


def development_capabilities():
    """The registry's build capabilities for developers alone (`"development": true`, dev_tools): a release
    leaves out the SDK's extension that names one (tooling/release.py) and a published kit refuses any
    (tooling/browser_kit.py extension_origins)."""
    return tuple(name for name, c in document(ROOT / PROFILE)['capabilities'].items() if c.get('development'))


def step_capabilities():
    """The registry's build capabilities whose work is a step of the SDK's own after the link (`"step":
    true`, hot_code): declared, tooling/native.py runs it, and the builder with the kit's plan (builder/hot_code.mjs)."""
    return tuple(name for name, c in document(ROOT / PROFILE)['capabilities'].items() if c.get('step'))


def switch_capabilities():
    """The registry's switches (`"switch": true`, l2_loader): hook build capabilities whose units a browser kit
    carries beside the build without them (kit.switches, kit.switchUnits)."""
    return tuple(name for name, c in document(ROOT / PROFILE)['capabilities'].items() if c.get('switch'))


# The capabilities an extension's file can turn on, in bit order (ExtensionRecord::sites): each only replaces whole
# instructions of stock's code, which the startup loader does on the device (tooling/loadable/loader_source.py site_table).
SITES = ('aux_brain', 'long_samples')
# The capabilities a loader base always has, off until an extension's file turns them on (ExtensionRecord::lfos): the bytes
# the GUI processor's loader then takes for each (the constant's name, ExtensionRecord.hpp). The file states it in `uses`
# (loadable/interface.py). A base with one built in as well is refused (native/compile.py).
ROOMS = {'multi_lfo': 'lfo_room_bytes'}


def room_bytes(capabilities):
    """The memory the GUI processor's loader takes for an extension's file with these beside its part (ROOMS)."""
    text = (ROOT / 'sdk/platform/common/extension/ExtensionRecord.hpp').read_text(encoding='utf-8')
    return sum(int(a) * int(b) for name, constant in ROOMS.items() if name in capabilities
               for a, b in [re.search(rf'const u32 {constant} = (\d+) \* (\d+);', text).groups()])


def active_capabilities(extension):
    """The capabilities an extension turns on: every one it declares (a build capability has no setting)."""
    return tuple(extension.capabilities)


def unit_capabilities():
    """Build capability -> the SDK units whose source it chooses (capabilities: `units`)."""
    return {name: tuple(c['units']) for name, c in document(ROOT / PROFILE)['capabilities'].items()
            if c.get('build') and 'units' in c}


def check_coverage(profile, extensions_):
    """Every capability the extensions declare has its sites in this firmware profile: a
    capability without addresses for the profile's OS version fails the build, never skips."""
    for e in extensions_:
        for name in e.capabilities:
            require(profile.get('services', {}).get(name) == [name],
                    f'{e.id}: the {name} capability has no firmware sites for OP-XY OS '
                    f'{profile.get("firmware_version", "?")} (docs/cpu-capabilities.md lists each one\'s versions)')


def setting_edits(profile, settings):
    """Each setting edit's chosen bytes: address -> after, from {capability: value}; missing
    values take their defaults."""
    specs = capability_settings()
    require(set(settings) <= set(specs), 'Unknown capability setting')
    return {p['address']: p['choices'][str(settings.get(p['setting'], specs[p['setting']]['default']))]
            for p in profile['patches'] if 'setting' in p}


@dataclass(frozen=True)
class Extension:
    id: str
    root: Path
    claims: tuple
    actions: tuple
    text: dict  # name, description and optional note: the site's row and details

    master_processor: dict = None
    drumline_page: list = None  # the checked parameters (drumline_page_of)
    sample_studio: bool = False  # an editor for stock's library and a player (opxy/sample_studio.hpp)
    capabilities: tuple = ()  # firmware services it turns on (capabilities())
    linked: bool = True  # False for a settings extension: no code, no runtime
    settings: dict = field(default_factory=dict)  # capability -> chosen value (capability_settings())
    live_input: bool = False
    live_input_controls: bool = False
    motion: bool = False
    hooks: tuple = ()
    prototype: Path = None
    note_edit_claim: str = None
    settings_page: dict = None  # Optional built-in COM page, separate from capability values.
    sdk: tuple = ()
    loadable: int = False  # its place in --loadable (tooling/loadable/eligible.py loaded), or built in

    # What the packager reads of any module (tooling/native/loaded.py): an extension has no number, page or controls.
    kind = 'extension'
    display = 'stock'
    native = ()
    definition = {'resources': {}}

    @property
    def prefix(self):
        return 'sdk_extension_' + self.id

    @property
    def native_name(self):
        """Its name in a file, which has room for 15 characters: its title, else its ID, cut to that."""
        return self.title if len(self.title) <= 15 else self.id[:15]

    @property
    def title(self):
        return self.text.get('name', self.id)

    @property
    def description(self):
        return self.text.get('description', '')

    @property
    def master_filter(self):
        return self.master_processor  # Legacy Python caller compatibility.

    def sources(self):
        """Every file of the extension, by name relative to its folder."""
        return {p.relative_to(self.root).as_posix(): p for p in sorted(self.root.rglob('*'))
                if p.is_file() and '.git' not in p.relative_to(self.root).parts}


SAMPLE_STUDIO_ARTWORK = 'sample_studio.svg'   # a sample_studio extension's page artwork
# Its two tables, as extension.cpp declares them: `extern const studio::Editor editor = {...};`
# (the type qualified from studio:: up, extern optional) and the same for Player and player.
SAMPLE_STUDIO_EXPORT = r'(?:\bextern\s+)?\bconst\s+(?:::\s*)?(?:opxy\s*::\s*)?studio\s*::\s*{kind}\s+{symbol}\s*(?:=|\{{)'


def extension_at(folder):
    """The extension in `folder`, checked against the SDK's registry and source rules."""
    root = Path(folder).resolve()
    require((root / 'extension.json').is_file(), f'{root}: an extension folder holds extension.json')
    data = document(root / 'extension.json')
    from . import hook_points, local_platform
    local_platform.declarations(root, data)
    linked = (root / 'extension.cpp').is_file()
    keys = {'id', 'claims', 'actions', 'name', 'description'}
    require(isinstance(data, dict) and
            keys <= set(data) <= keys | {'note', 'master_filter', 'master_processor', 'drumline_page', 'sample_studio', 'capabilities',
                                    'settings', 'settings_page', 'live_input', 'motion', 'sdk', 'experimental', 'hooks', 'platformExtensions', 'noteEditClaim'},
            f'{root}: extension.json fields are id, name, description, claims, actions and optional note, '
            'master_processor, drumline_page, sample_studio, capabilities, settings, settings_page, live_input, motion, sdk, noteEditClaim and experimental')
    from .machines.features import opt_ins
    from .machines.versions import sdk_version
    version = sdk_version(data.get('sdk', '1.0'))
    experimental = opt_ins(data, version, {'usbHost'})
    hooks = hook_points.subscriptions(data.get('hooks', []))
    require(not hooks or linked, 'Named subscriptions need extension.cpp')
    name = data['id']
    input_spec = data.get('live_input')
    input_controls = isinstance(input_spec, dict) and input_spec == {'controls': True} and input_spec['controls'] is True
    require('live_input' not in data or input_spec is True or input_controls,
            'live_input must be true or declare controls: true')
    motion = data.get('motion') is True
    require('motion' not in data or motion and linked, 'motion must be true and requires extension.cpp')
    require(isinstance(name, str) and NAME.fullmatch(name) and name not in RESERVED, f'{root}: invalid extension id')
    for key in TEXT_LIMITS:
        require(key not in data or (isinstance(data[key], str) and 0 < len(data[key]) <= TEXT_LIMITS[key]),
                f'{name}: {key} is 1-{TEXT_LIMITS[key]} characters')
    if version[0] == 2:
        require('master_filter' not in data, 'Use master_processor in SDK 2.x')
    require(not ('master_filter' in data and 'master_processor' in data), 'Declare master_processor only once')
    master_filter = data.get('master_processor', data.get('master_filter'))
    if master_filter is not None:
        require(isinstance(master_filter, dict) and {'artwork'} <= set(master_filter) <= {'artwork', 'state_id'} and
                isinstance(master_filter['artwork'], str), f'{name}: master_processor declares artwork')
        state_id = master_filter.get('state_id', name)
        require(isinstance(state_id, str) and NAME.fullmatch(state_id) and state_id != 'eq',
                f'{name}: master_processor state_id is an extension ID other than eq')
        artwork = Path(master_filter['artwork'])
        require(not artwork.is_absolute() and '..' not in artwork.parts and
                re.fullmatch(r'[a-z][a-z0-9_]*\.svg', artwork.name) and
                (root / artwork).resolve().is_relative_to(root), f'{name}: invalid master processor artwork path')
        from .definitions import validate_definition
        definition=validate_definition(document(root/'definition.json'),'master')
        require(definition['id']==name, 'Master definition ID differs from extension ID')
        require((root/'display.h').is_file() and (root/'display.cpp').is_file(), 'Master processor needs shared display.h/display.cpp')
        validate_master_artwork(root / artwork, definition)
    drumline_page = drumline_page_of(name, data['drumline_page']) if 'drumline_page' in data else None
    require(drumline_page is None or linked and re.search(r'\bdrumline_processor\b', (root / 'extension.cpp').read_text(encoding='utf-8')),
            f'{name}: a drumline_page extension exports opxy::extensions::{name}::drumline_processor from extension.cpp')
    # Sample Studio (docs/extensions/sample-studio.md): the extension's editor and player on the SDK's library and
    # master-bus sites, with its own artwork; it takes no options yet.
    sample_studio = 'sample_studio' in data
    require(not sample_studio or data['sample_studio'] == {}, f'{name}: sample_studio takes no fields: {{}}')
    require(not sample_studio or linked and all(
        re.search(SAMPLE_STUDIO_EXPORT.format(kind=kind, symbol=symbol), (root / 'extension.cpp').read_text(encoding='utf-8'))
        for kind, symbol in (('Editor', 'editor'), ('Player', 'player'))) and (root / SAMPLE_STUDIO_ARTWORK).is_file(),
            f'{name}: a sample_studio extension exports opxy::extensions::{name}::editor and ::player from '
            f'extension.cpp and holds its artwork, {SAMPLE_STUDIO_ARTWORK}')
    claims, actions = registry()
    for field, known in (('claims', claims), ('actions', actions)):
        values = data[field]
        require(isinstance(values, list) and len(set(values)) == len(values) and
                all(isinstance(v, str) and v in known for v in values),
                f'{name}: unknown or repeated {field[:-1]}; the SDK declares them in {PROFILE} and {RUNTIME}')
    note_edit_claim = data.get('noteEditClaim')
    if 'noteEditClaim' in data:
        require(version[0] == 2 and 'edit_notes' in data['actions'] and note_edit_claim in data['claims'],
                f'{name}: noteEditClaim needs SDK 2.x, edit_notes and a claim held by this extension')
    for action in data['actions']:
        needed = note_edit_claim if action == 'edit_notes' and note_edit_claim else actions[action].get('requires')
        require(needed is None or needed in data['claims'], f'{name}: {action} requires the {needed} claim')
    require(data['claims'] or all('event' in actions[a] for a in data['actions']),
            f'{name}: control actions are granted through a claim it holds')
    for action in data['actions']:
        event = actions[action].get('event')
        if event:
            require(motion if event == 'motion' else event in {h[0] for h in hooks} or
                    'with_' + event + '(' in (root / 'extension.cpp').read_text(),
                    f'{name}: {action} needs a {event} subscription')
    declared = data.get('capabilities', [])
    known = capabilities()
    require(isinstance(declared, list) and len(set(declared)) == len(declared) and
            all(isinstance(c, str) and c in known for c in declared) and ('capabilities' not in data or declared),
            f'{name}: unknown or repeated capability; the SDK declares them in {PROFILE}')
    settings, specs = data.get('settings', {}), capability_settings()
    require(isinstance(settings, dict) and ('settings' not in data or settings),
            f'{name}: settings choose a value within range for a capability it declares that has a setting')
    # A build capability has no setting: declared, it is on. An extension.json written when some had one
    # (extensions/cpu's, with "fast_helpers": 0 and the like) still loads; its values are ignored, so a copy of it
    # can never build with a speed-up off.
    ignored = sorted(c for c in settings if c in build_capabilities())
    if ignored:
        print(f'WARNING: {name}: ignoring settings for {", ".join(ignored)}: build capabilities have no setting; '
              'each one declared is on (docs/cpu-capabilities.md)', file=sys.stderr)
        settings = {c: v for c, v in settings.items() if c not in ignored}
    require(all(c in declared and c in specs and type(v) is int and specs[c]['minimum'] <= v <= specs[c]['maximum']
                for c, v in settings.items()),
            f'{name}: settings choose a value within range for a capability it declares that has a setting')
    if not linked:
        # A settings extension only turns on SDK capabilities: nothing of its own runs.
        sources = [p for p in root.rglob('*') if p.is_file() and '.git' not in p.relative_to(root).parts and
                   p.relative_to(root).as_posix() not in ('extension.json', 'README.md', 'LICENSE')]
        require(declared and not data['claims'] and not data['actions'] and master_filter is None and
                drumline_page is None and input_spec is None and 'settings_page' not in data and not sources,
                f'{name}: an extension without extension.cpp is a settings extension: capabilities only, '
                'and no other files than README.md and LICENSE')
    for path in root.rglob('*'):
        if local_platform.private_source(path):
            continue
        if path.is_file() and path.suffix in SOURCE_SUFFIXES and '.git' not in path.relative_to(root).parts:
            text = path.read_text(encoding='utf-8')
            validate_source_boundary(text, f'{name}/{path.relative_to(root).as_posix()}')
            if version[0] == 2:
                code = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
                if re.search(r'\b(?:with_usb_host_ready|usb_host_ready|OnUsbHostReady)\b|\busb\s*::', code):
                    require('usbHost' in experimental, 'add "usbHost" to experimental in extension.json')
                require(not re.search(r'#\s*include\s*[<"]opxy/(?:v1/|(?:extension/)?master_filter\.hpp)', code),
                        'Use opxy/master_processor.hpp in SDK 2.x')
            # Only a machine can declare the device identity (docs/api.md#device-identity).
            require(not DEVICE_IDENTITY_INCLUDE.search(text),
                    f'{name}/{path.relative_to(root).as_posix()}: an extension cannot read the device identity '
                    '(opxy/device_identity.hpp); only a machine declaring deviceIdentity can')
    settings_page = check_settings_page(name, data['settings_page']) if 'settings_page' in data else None
    require(not settings_page or linked, f'{name}: a settings_page needs extension.cpp')
    return Extension(name, root, tuple(data['claims']), tuple(data['actions']),
                     {k: data[k] for k in TEXT_LIMITS if k in data}, master_filter, drumline_page,
                     sample_studio, tuple(declared), linked, dict(settings),
                     input_spec is True or input_controls, input_controls, motion, hooks, note_edit_claim=note_edit_claim, settings_page=settings_page,
                     sdk=version)


def drumline_page_of(name, value):
    """A drumline_page declaration, checked: its parameters in declaration order, each
    with its label, choices, default choice, role (0 own, 1 FX I, 2 FX II) and its
    code's shift and bits. Sends take the SDK's choices and the low bits, so a page
    whose own parameters are all at their defaults carries nothing past bit 6."""
    require(isinstance(value, dict) and {'parameters'} <= set(value) <= {'parameters', 'state_id'} and
            isinstance(value['parameters'], list) and 1 <= len(value['parameters']) <= 4,
            f'{name}: drumline_page declares 1-4 parameters and optionally a state_id')
    require(isinstance(value.get('state_id', name), str) and NAME.fullmatch(value.get('state_id', name)),
            f'{name}: drumline_page state_id is an extension ID')
    rows = []
    for p in value['parameters']:
        require(isinstance(p, dict) and isinstance(p.get('label'), str) and DRUMLINE_TEXT.fullmatch(p['label']),
                f'{name}: a drumline_page parameter has a label of 1-7 printable ASCII characters')
        if 'role' in p:
            require(set(p) == {'label', 'role'} and isinstance(p['role'], str) and p['role'] in DRUMLINE_ROLES,
                    f'{name}: a send parameter is {{"label", "role": "send1" or "send2"}}; the SDK gives its choices')
            rows.append(dict(label=p['label'], choices=list(DRUMLINE_SEND_CHOICES), default=0, role=DRUMLINE_ROLES[p['role']]))
            continue
        require({'label', 'choices'} <= set(p) <= {'label', 'choices', 'default'},
                f'{name}: a drumline_page parameter has a label, choices and optionally a default')
        choices = p['choices']
        require(isinstance(choices, list) and 2 <= len(choices) <= 32 and
                all(isinstance(c, str) and DRUMLINE_TEXT.fullmatch(c) for c in choices),
                f'{name}: a drumline_page parameter has 2-32 choices of 1-7 printable ASCII characters')
        default = p.get('default', 0)
        require(type(default) is int and 0 <= default < len(choices), f'{name}: a default is a choice index')
        rows.append(dict(label=p['label'], choices=list(choices), default=default, role=0))
    roles = [r['role'] for r in rows if r['role']]
    require(len(roles) == len(set(roles)), f'{name}: each send appears once')
    shift = 0
    for r in sorted(rows, key=lambda r: (r['role'] == 0, r['role'])):
        r['bits'] = max(1, (len(r['choices']) - 1).bit_length())
        r['shift'] = shift
        shift += r['bits']
    require(shift <= DRUMLINE_CODE_BITS, f'{name}: drumline_page parameters need at most {DRUMLINE_CODE_BITS} bits')
    # The owner tag's source: the ID unless state_id keeps saved pads across a rename.
    for r in rows:
        r['state_id'] = value.get('state_id', name)
    return rows


def drumline_tag(name):
    """The owner tag a drumline_page extension writes into a pad: FNV-1a of its ID,
    folded to 16 bits, never 0."""
    h = 0x811c9dc5
    for b in name.encode('ascii'):
        h = ((h ^ b) * 0x01000193) & 0xffffffff
    return ((h >> 16) ^ h) & 0xffff or 1


def generate_drumline_page(extension):
    """The page table its record names, in the extension's own object."""
    rows = extension.drumline_page
    quote = lambda text: '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'
    lines = ['#include "' + (ROOT / 'sdk/platform/opxy-1.2.1/drum/DrumlinePage.hpp').as_posix() + '"', 'namespace {']
    for i, r in enumerate(rows):
        lines.append('const char* const sdk_drumline_choices_%d[] = {%s};' % (i, ', '.join(quote(c) for c in r['choices'])))
    lines.append('const opxy::platform::DrumlinePageParameter sdk_drumline_parameters[] = {' + ', '.join(
        '{%s, sdk_drumline_choices_%d, %du, %du, %du, %du, %du}' % (
            quote(r['label']), i, len(r['choices']), r['default'], r['role'], r['shift'], r['bits'])
        for i, r in enumerate(rows)) + '};')
    lines += ['const opxy::platform::DrumlinePage sdk_drumline_page_table = {%du, &opxy::extensions::%s::drumline_processor, '
              'sdk_drumline_parameters, %du};' % (drumline_tag(rows[0]['state_id']), extension.id, len(rows)), '}', '']
    return '\n'.join(lines)


def check_settings_page(name, page):
    """A settings page in COM (settings_page): {"title", "rows": [{"label", "values", "default"} or
    {"label", "text"}]}, its text short lowercase (letters, digits, spaces,
    . + / -, not starting with a space), the default one of the values. An info
    row shows its text (empty for a separator or a heading) and is never edited;
    it is kept as a row with that one value."""
    def text(value, limit):
        return isinstance(value, str) and len(value) <= limit and SETTING_TEXT.fullmatch(value) is not None
    require(isinstance(page, dict) and set(page) == {'title', 'rows'} and
            text(page['title'], SETTING_LIMITS['title']),
            f'{name}: settings_page is a title (1-{SETTING_LIMITS["title"]} characters) and rows')
    rows = page['rows']
    require(isinstance(rows, list) and 0 < len(rows) <= SETTING_LIMITS['rows'],
            f'{name}: settings_page has 1-{SETTING_LIMITS["rows"]} rows')
    kept = []
    for row in rows:
        require(isinstance(row, dict) and set(row) in ({'label', 'values', 'default'}, {'label', 'text'}) and
                text(row['label'], SETTING_LIMITS['label']),
                f'{name}: a settings_page row is a label (1-{SETTING_LIMITS["label"]} characters) and values and a '
                'default, or a text')
        if 'text' in row:
            require(row['text'] == '' or text(row['text'], SETTING_LIMITS['text']),
                    f'{name}: {row["label"]} shows 0-{SETTING_LIMITS["text"]} characters')
            kept.append({'label': row['label'], 'values': [row['text']], 'default': row['text']})
            continue
        values = row['values']
        require(isinstance(values, list) and 2 <= len(values) <= SETTING_LIMITS['values'] and
                len(set(values)) == len(values) and all(text(v, SETTING_LIMITS['value']) for v in values),
                f'{name}: {row["label"]} has 2-{SETTING_LIMITS["values"]} distinct values of '
                f'1-{SETTING_LIMITS["value"]} characters')
        require(row['default'] in values, f'{name}: {row["label"]} defaults to one of its values')
        require(all(setting_key(r['label']) != setting_key(row['label']) for r in kept if len(r['values']) > 1),
                f'{name}: two rows save under {setting_key(row["label"])}; give them different labels')
        kept.append(dict(row, values=list(values)))
    return {'title': page['title'], 'rows': kept}


def setting_key(label):
    """The row suffix after the extension prefix: its label, other characters than
    letters and digits as _, so reordering rows keeps their values."""
    return re.sub(r'[^a-z0-9]', '_', label)


def saved_setting_key(name, label):
    """A length before the ID separates 'bar' + 'loop mode' from 'bar_loop' + 'mode'."""
    return f'ext{len(name)}_{name}_{setting_key(label)}'


def check_collection(extensions):
    """A build's extensions: distinct, within the limit, no claim held twice and no
    capability with a setting declared twice (both would write one site)."""
    require(len(extensions) <= MAX_EXTENSIONS, f'At most {MAX_EXTENSIONS} extensions')
    require(sum(e.settings_page is not None for e in extensions) <= SETTING_LIMITS['pages'],
            f'At most {SETTING_LIMITS["pages"]} extensions with a settings_page')
    ids, owners = set(), {}
    claims, actions = registry()
    action_owners = {}
    for e in extensions:
        require(e.id not in ids, 'Duplicate extension ID: ' + e.id)
        ids.add(e.id)
        for claim in e.claims:
            require(claim not in owners, f'{claims[claim]["label"]} has multiple owners: {owners.get(claim)}, {e.id}')
            owners[claim] = e.id
        # Each capability with a setting has one owner, whether or not the extension writes a
        # value (without one it chooses the default), as the builder's exclusiveUses has it.
        for name in (c for c in e.capabilities if c in capability_settings()):
            require(('setting', name) not in owners,
                    f'{name} is declared by two extensions: {owners.get(("setting", name))}, {e.id}')
            owners[('setting', name)] = e.id
        for action in e.actions:
            if actions[action].get('exclusive'):
                require(action not in action_owners, f'{action} has multiple owners: {action_owners.get(action)}, {e.id}')
                action_owners[action] = e.id
    require(sum(e.live_input for e in extensions) <= 1, 'Only one live input processor can be included')
    checkpoint_owners = [e.id for e in extensions if 'checkpoint' in e.actions]
    require(len(checkpoint_owners) <= 1, 'Checkpoint has multiple owners: ' + ', '.join(checkpoint_owners))
    processors = [e for e in extensions if e.master_processor is not None]
    ids = [e.master_processor.get('state_id', e.id) for e in processors]
    require(len(ids) == len(set(ids)), 'Master processor state IDs must be unique')
    assets = [Path(e.master_processor['artwork']).name for e in processors]
    require(len(assets) == len(set(assets)), 'Master processor assets must be unique')
    pages = [e.id for e in extensions if e.drumline_page is not None]
    require(len(pages) <= 1, f'{DRUMLINE_PAGE_LABEL} has multiple owners: ' + ', '.join(pages))
    studios = [e.id for e in extensions if e.sample_studio]
    require(len(studios) <= 1, 'Sample Studio has multiple owners: ' + ', '.join(studios))
    return extensions


def events():
    """The public events: the Hooks callbacks in HEADER, in order."""
    text = (ROOT / HEADER).read_text(encoding='utf-8')
    body = re.search(r'struct Hooks \{(.*?)\n\};', text, re.S)
    require(body, 'Missing Hooks in ' + HEADER)
    return list(dict.fromkeys(re.findall(r'constexpr Hooks with_(\w+)\(', body.group(1)))) + ['motion']


def check_profile(profile):
    """Every extension hook names the events it feeds, and every event has a site. A site the
    extensions share with another service (the queued key dispatch, which a note player's Shift
    buttons also need) is theirs through its `symbols`."""
    known, fed = set(events()), set()
    for patch in profile['patches']:
        if patch.get('service') in ('extensions', 'extension_settings') or 'extensions' in patch.get('symbols', {}):
            listed = patch.get('events')
            require(patch['kind'] == 'hook' and isinstance(listed, list) and listed and
                    len(set(listed)) == len(listed) and set(listed) <= known,
                    'An extension hook names the events it feeds: ' + str(patch.get('symbol')))
            fed |= set(listed)
        else:
            require('events' not in patch, 'Only extension hooks name events')
    require(fed == known, 'Events without a firmware site: ' + ', '.join(sorted(known - fed)))


# The actions served by the bar_loop service: a build links it only for an extension declaring one.
LOOP_ACTIONS = ('loop_bars', 'play_from')


def claim_condition(claim):
    """A claim's ClaimCondition (ExtensionRuntime.hpp)."""
    hold = lambda value: {'held': 'ClaimHold::held', 'released': 'ClaimHold::released'}.get(value, 'ClaimHold::any')
    pages = claim.get('pages', [])
    return '{{%s}, %du, %s, %s, %s, %s}' % (', '.join('%du' % p for p in pages) or '0', len(pages),
                                            hold(claim.get('shift')), hold(claim.get('record')),
                                            'true' if claim.get('withholds') else 'false', hold(claim.get('bar')))


def generate_collection(folder, extensions, control=False, samples=False, *, input_features=True):
    """The collection and the registry tables the runtime reads: each claim's
    key and conditions, and the claims that grant each action (0: any claim its
    holder owns)."""
    claims, actions = registry()
    # Action bits are registry IDs, including in a build without motion. Removing
    # an unused action would renumber later permissions such as checkpoint.
    claim_bit = {name: 1 << i for i, name in enumerate(claims)}
    table = lambda values: ', '.join(values) or '0'
    lines = ['#include "ExtensionRuntime.hpp"']
    pages = any(e.settings_page for e in extensions)
    if pages:
        lines.append('extern "C" const opxy::platform::SettingsBackend* sdk_settings_backend() __asm__("sdk_settings_backend");')
    checkpoint = any('checkpoint' in e.actions for e in extensions)
    # Bar loops and play-from: the bar_loop service's backend (ExtensionLoop.cpp).
    loops = any(set(e.actions) & set(LOOP_ACTIONS) for e in extensions)
    if loops:
        lines.append('extern "C" const opxy::platform::LoopBackend* sdk_loop_backend() __asm__("sdk_loop_backend");')
    if checkpoint:
        lines += ['#include "Checkpoint.hpp"']
        if samples:
            lines += ['#include "SampleMachines.hpp"']
        lines += ['namespace opxy { namespace platform { namespace checkpoint {',
                  'bool sample_engine(u32 engine) { ' + ('return sdk_sample_machine(engine) != nullptr;' if samples else '(void)engine; return false;') + ' }',
                  'const Support& support() {',
                  '    static const Support absent = {};',
                  *(['    if (const auto* s = sdk_checkpoint_control_support()) return *s;'] if control else []),
                  '    return absent;', '}', '}}}']
    for e in extensions:
        symbol = 'sdk_extension_' + e.id + '_entry'
        lines.append(f'extern "C" const opxy::platform::ExtensionRecord* {symbol}() __asm__("{symbol}");')
    lines += ['namespace opxy { namespace platform {', 'namespace {',
              'const ExtensionRecord* collection_records[' + str(max(1, len(extensions))) + '];',
              ]
    if pages:
        lines.append(f'const ExtensionSettings* collection_pages[{len(extensions)}];')
    quote = lambda text: '"' + text + '"'
    for e in extensions:
        if e.settings_page is None: continue
        rows = e.settings_page['rows']
        for r, row in enumerate(rows):
            lines.append('const char* const %s_values_%d[] = {%s};' % (e.id, r, ', '.join(map(quote, row['values']))))
        lines += ['const SettingRow %s_rows[] = {' % e.id] + [
            '    {%s, %s_values_%d, %d, %d, %s},' % (
                quote(row['label']), e.id, r, len(row['values']), row['values'].index(row['default']),
                quote(saved_setting_key(e.id, row['label'])) if len(row['values']) > 1 else 'nullptr')
            for r, row in enumerate(rows)] + [
            '};', 'const ExtensionSettings %s_settings = {%s, %s_rows, %d};' % (
                e.id, quote(e.settings_page['title']), e.id, len(rows))]
    lines += ['// ' + ', '.join(claims) if claims else '// no claims',
              'const u32 claim_keys[] = {' + table([str(c['key']) for c in claims.values()]) + '};',
              'const __UINT64_TYPE__ claim_chords[] = {' + table([
                  '0x%xull' % sum(1 << k for k in c.get('chords', [])) for c in claims.values()]) + '};',
              'const ClaimCondition claim_conditions[] = {' + (', '.join(
                  claim_condition(c) for c in claims.values()) or '{}') + '};',
              '// ' + ', '.join(actions) if actions else '// no actions',
              'const u32 action_claims[] = {' + table(
                  ['0x%xu' % (claim_bit[rule['requires']] if 'requires' in rule else 0) for rule in actions.values()]) + '};',
              *(['const ActionScope action_scopes[] = {' + table(
                  ['ActionScope::motion' if a.get('event') == 'motion' else 'ActionScope::claimed_control'
                   for a in actions.values()]) + '};'] if input_features else []),
              'const ExtensionRegistry registry_tables = {claim_keys, %d, action_claims, %d, claim_chords, claim_conditions%s%s};' % (
                  len(claims), len(actions), ', action_scopes' if input_features else '',
                  ', collection_pages, sdk_settings_backend' if pages else ''),
              '}',
              'const ExtensionRegistry& extension_registry() { return registry_tables; }',
              'const CheckpointBackend& extension_checkpoint_backend() {',
              '    static const CheckpointBackend absent = {};',
              *(['    if (const auto* b = sdk_checkpoint_backend()) return *b;'] if checkpoint else []),
              '    return absent;', '}',
              'const LoopBackend& extension_loop_backend() {',
              '    static const LoopBackend absent = {};',
              *(['    if (const auto* b = sdk_loop_backend()) return *b;'] if loops else []),
              '    return absent;', '}',
              'const ExtensionRecord* const* extension_collection(u32& count) {', '    count = 0;']
    for e in extensions:
        lines.append(f'    if (const auto* record = sdk_extension_{e.id}_entry()) {{')
        if pages:
            page = '&' + e.id + '_settings' if e.settings_page else 'nullptr'
            lines.append(f'        collection_pages[count] = {page};')
        lines += ['        collection_records[count++] = record;', '    }']
    lines += ['    return collection_records;', '}', '}}', '']
    target = folder / 'extension_collection.cpp'
    target.write_text('\n'.join(lines), encoding='utf-8')
    return target


def record_masks(extension):
    """An extension's claims, actions and the claims that let it edit notes, as its record has them
    (ExtensionRecord.hpp): bits in registry order."""
    claims, actions = registry()
    mask = lambda known, names: sum(1 << i for i, name in enumerate(known) if name in names)
    edit = extension.note_edit_claim or actions['edit_notes'].get('requires') if 'edit_notes' in extension.actions else None
    return mask(claims, extension.claims), mask(actions, extension.actions), mask(claims, [edit])


def generate_extension(folder, extension):
    """An extension's object: its code, its record, which its .xymod file has as its part's entry, and a
    build's accessor for it; an omitted browser object resolves that one to kit_absent."""
    target = folder / ('extension_' + extension.id + '.cpp')
    from .hook_points import bindings
    source = (extension.prototype or extension.root / 'extension.cpp').as_posix() if extension.linked else 'opxy/extension.hpp'
    extra = bindings(extension.id, extension.hooks, extend=not extension.prototype) if extension.hooks else ''
    if not extension.linked:  # a settings extension's file: no callbacks, only what its record asks for
        extra = 'namespace { constexpr opxy::extensions::Hooks subscribed_hooks; }\n'
    table = 'subscribed_hooks' if extra else 'opxy::extensions::' + extension.id + '::hooks'
    namespace = 'opxy::extensions::' + extension.id
    if extension.settings_page:
        extra += ('namespace { constexpr bool has_setting(const opxy::extensions::Hooks& hooks) { return hooks.setting != nullptr; } }\n'
                  f'static_assert(has_setting({table}), "A settings page requires a setting callback");\n')
    motion = ''
    if extension.motion:
        motion = ('namespace { constexpr bool has_motion(const opxy::extensions::MotionHooks& hooks) { return hooks.motion != nullptr; } }\n'
                  f'static_assert(has_motion({namespace}::motion_hooks), "Motion subscription requires a callback");\n')
    live = ''
    if extension.live_input:
        controls = f'&{namespace}::input_controls' if extension.live_input_controls else 'nullptr'
        prepare = (f'[](const opxy::live_input::Parameters& parameters) {{ {namespace}::prepare_input(parameters); }}'
                   if extension.live_input_controls else 'nullptr')
        if extension.live_input_controls:
            live = (f'static_assert(opxy::live_input::valid_controls({namespace}::input_controls), '
                    '"Live input controls exceed the choice or caption limits");\n')
        live += ('namespace { constexpr opxy::platform::LiveInput live_input_processor = {'
                 f'{controls}, []() {{ {namespace}::reset_input(); }}, {prepare}, '
                 f'[](opxy::i32* stereo) {{ {namespace}::process_input(stereo); }}}}; }}\n')
    master = ''
    if extension.master_processor is not None:
        master = '#include "' + generate_processor_panel(folder / ('panel_' + extension.id), extension).as_posix() + '"\n'
    page = generate_drumline_page(extension) if extension.drumline_page is not None else ''
    prefix = 'sdk_extension_' + extension.id
    record = 'extern "C" const opxy::platform::ExtensionRecord '
    fields = ', '.join(['opxy::platform::extension_kind', f'"{extension.id}"', *('0x%xu' % m for m in record_masks(extension)),
                        '&' + table, f'&{namespace}::motion_hooks' if extension.motion else 'nullptr',
                        '0x%xu' % sum(1 << i for i, name in enumerate(SITES) if name in extension.capabilities),
                        '&live_input_processor' if extension.live_input else 'nullptr',
                        '&master_registration' if master else 'nullptr',
                        'OPXY_MASTER_ASSET' if master else f'"{SAMPLE_STUDIO_ARTWORK}"' if extension.sample_studio else 'nullptr',
                        '&sdk_drumline_page_table' if page else 'nullptr',
                        *((f'&{namespace}::editor', f'&{namespace}::player') if extension.sample_studio else ('nullptr', 'nullptr')),
                        *(('1',) if 'multi_lfo' in extension.capabilities else ())])
    target.write_text('#include "' + source + '"\n#include "' +
                      (ROOT / 'sdk/platform/common/extension/ExtensionRecord.hpp').as_posix() + '"\n' + extra + motion + live + master + page +
                      f'{record}{prefix}_record __asm__("{prefix}_record");\n'
                      f'const opxy::platform::ExtensionRecord {prefix}_record = {{{fields}}};\n'
                      f'extern "C" const opxy::platform::ExtensionRecord* {prefix}_entry() __asm__("{prefix}_entry");\n'
                      f'const opxy::platform::ExtensionRecord* {prefix}_entry() {{ return &{prefix}_record; }}\n',
                      encoding='utf-8')
    return target


def metadata(extensions, origins):
    """The kit's extension entries: the site's text, claims and actions, and an origin
    (official, catalog or personal, as for machines) from `origins` by ID."""
    claims, _actions = registry()
    rows = [dict(id=e.id, origin=origins[e.id], claims=list(e.claims), actions=list(e.actions), **e.text,
                 claim_labels={c: claims[c]['label'] for c in e.claims}) for e in extensions]
    for e, row in zip(extensions, rows):
        # Every capability, a step capability (hot_code) included: the builder runs its step as sdk.py
        # build does (builder/hot_code.mjs).
        carried = list(e.capabilities)
        if carried:
            row['capabilities'] = carried
            # The builder shows each capability setting with the extension's value as its default.
            specs = capability_settings()
            chosen = {c: dict(specs[c], value=e.settings.get(c, specs[c]['default'])) for c in carried if c in specs}
            if chosen:
                row['settings'] = chosen
        if not e.linked:
            row['linked'] = False
        if e.live_input:
            row['live_input'] = True
        if e.motion:
            row['motion'] = True
        if e.settings_page:
            row['settingsPage'] = True
        if e.drumline_page is not None:
            # Exclusive, as a claim is: the builder lets one selected extension own it
            # (builder/core.mjs exclusiveUses).
            row['drumline_page'] = True
        if e.sample_studio:
            # Exclusive too; the builder installs its artwork.
            data = (e.root / SAMPLE_STUDIO_ARTWORK).read_bytes()
            row['sample_studio'] = dict(asset=SAMPLE_STUDIO_ARTWORK, artwork=base64.b64encode(data).decode('ascii'),
                                        sha256=hashlib.sha256(data).hexdigest())
        if e.master_processor is not None:
            data = validate_master_artwork(e.root / e.master_processor['artwork'])
            row['master_processor'] = dict(state_id=e.master_processor.get('state_id',e.id), asset=Path(e.master_processor['artwork']).name,
                artwork=base64.b64encode(data).decode('ascii'), sha256=hashlib.sha256(data).hexdigest())
        if e.sample_studio or e.master_processor is not None:
            from .loadable import budgets
            row['guiPageBytes'] = budgets.extension_gui_bytes(e)
    return rows


def validate_master_artwork(path, definition=None):
    """Standalone, authored path-only SVG, never stock content or external references."""
    import xml.etree.ElementTree as ET
    data = path.read_bytes()
    require(0 < len(data) <= 65536, 'Master processor SVG exceeds 64 KiB')
    from .svg_safety import validate_xml
    validate_xml(data)
    root = ET.fromstring(data)
    require(root.tag == '{http://www.w3.org/2000/svg}svg' and root.get('viewBox') == '0 0 480 222',
            'Master processor SVG needs the 480 x 222 viewport')
    from .svg_safety import validate_nodes
    for node in root.iter():node.tag=node.tag.removeprefix('{http://www.w3.org/2000/svg}')
    leaves=[n for n in root.iter() if n is not root]
    root.tag='g'
    validate_nodes(list(root.iter()))
    if definition is not None:
        from .native import check_bindings, check_palette
        by_id = {n.get('id'):n for n in leaves if n.get('id')}
        check_palette(by_id, check_bindings(by_id,definition['id'],definition['resources']['display']))
    return data


def generate_processor_panel(folder, extension):
    """A master processor's page and its registration, for its extension's object: one bounded GUI instance per
    processor, using the shared display binding."""
    from .adapters import generate_display
    from .definitions import control_positions
    from .native import display_ids, header_ids
    folder = Path(folder)
    folder.mkdir(exist_ok=True)
    e = extension
    data = document(e.root / 'extension.json')
    definition = document(e.root / 'definition.json')
    generate_display(folder, definition=definition, kind='master', namespace='opxy::extensions::' + e.id,
                     symbol_prefix='sdk_master_' + e.id, binding_namespace='master_binding_' + e.id)
    strings = lambda ids: ', '.join(f'"{i}"' for i in ids)
    rows = [f'{{"{p["id"]}", "{p["label"]}", {round(p["default"] * 0x7fffffff)}, {position}, '
            f'{len(p["mapping"]["labels"]) if p["mapping"]["kind"] == "enum" else 0}}}'
            for p, position in zip(definition['parameters'], control_positions(definition))]
    processor = 'filter' if 'master_filter' in data else 'processor'
    host = 'opxy::platform::master_processor'
    target = folder / 'panel.cpp'
    target.write_text(f'''#include "display_binding.cpp"
#include "{(ROOT / 'sdk/platform/common/extension/ExtensionRecord.hpp').as_posix()}"
#define OPXY_MASTER_PANEL_ID {e.id}
#define OPXY_MASTER_BINDING master_binding_{e.id}
#define OPXY_MASTER_ASSET "{Path(e.master_processor['artwork']).name}"
static const char* const master_display_ids[] = {{{strings(display_ids(e.id, definition['resources']['display']))}}};
static const char* const master_header_ids[] = {{{strings(header_ids(e.id))}}};
static const {host}::Parameter master_parameters[] = {{{', '.join(rows)}}};
const opxy::u32 master_parameter_count = {len(rows)};
#include "{(ROOT / 'sdk/platform/opxy-1.2.1/extension/MasterProcessorPanel.hpp').as_posix()}"
static const {host}::Display master_display = {{
    {host}::panels::{e.id}::frame, {host}::panels::{e.id}::reset_project, {host}::panels::{e.id}::parameter_reset}};
static const {host}::Registration master_registration = {{
    "{e.master_processor.get('state_id', e.id)}", &opxy::extensions::{e.id}::{processor}, master_parameters, master_parameter_count, &master_display}};
''', encoding='utf-8')
    return target
