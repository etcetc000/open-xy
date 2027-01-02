"""Check that a change to what mods and the loader share only adds to it, or raises the interface's major version."""
import argparse
import json
import re
import subprocess

from . import abi_types, rom_float
from .formats import require
from .loadable import descriptors, interface, xymod
from .loadable.eligible import PLAYER_REFUSED
from .native.units import LOADER_BASE_USERS


ABI_FILE, LAYOUT_FILE = 'sdk/abi/exports.json', 'sdk/abi/layout.json'
PUBLIC = 'sdk/include/opxy/'
PLATFORM = 'sdk/platform/opxy-1.2.1/'
RECORDS = {
    'ui/Frame.hpp': ('Point', 'Path', 'Node', 'Text', 'Frame'),
    'ui/ExtendedFrame.hpp': ('AffineNode', 'QuadraticCommand', 'QuadraticPath', 'CountedPath', 'ExtendedFrame'),
    'ui/ScreenInput.hpp': ('Envelope', 'Input'),
    'ui/ControlEvent.hpp': ('Event',),
    'track_control/TrackControl.hpp': ('InputNote', 'Entry', 'Note', 'Turn', 'Input', 'Overlay'),
    'time/Transport.hpp': ('Transport',),
    'synth/Synth.hpp': ('ShiftRow',),
}
# What a machine's part holds beside a synth's (LoadFile.hpp placeMachine): its MachineRecord, the records it
# registers with and the rows it names.
MACHINE_RECORDS = {
    'runtime/MachineRecord.hpp': ('MachineRecord',),
    'runtime/Registration.hpp': ('Record', 'Screen'),
    'display/Screen.hpp': ('Base',),
    'synth/SynthControls.hpp': ('SynthControls', 'SynthShift', 'LegacyCaption'),
    'synth/Lfo.hpp': ('LfoMachine',),
    'synth/TrackStage.hpp': ('Stage',),
    'track/TrackControl.hpp': ('ControlMachine',),
    'project/ProjectCompanion.hpp': ('CompanionMachine',),
    'sample/SampleMachines.hpp': ('SampleMachine',),
    'player/Players.hpp': ('PlayerEntry', 'PlayerSavedMore'),
    'drum/DrumMachines.hpp': ('DrumMachine',),
    'drum/DrumModelEdit.hpp': ('DrumModelEdit',),
    'drum/DrumKitControls.hpp': ('DrumKit',),
    'drum/DrumSend.hpp': ('DrumSendKit',),
    'audio/AudioOwner.hpp': ('Owner',),
    'telemetry/Protocol.hpp': ('Bank',),
    'telemetry/AudioTransportNative.hpp': ('Snapshot',),
}
# What an extension's part holds: its ExtensionRecord, its subscriptions and what each callback is given.
EXTENSION_RECORDS = {
    'sdk/platform/common/extension/ExtensionRecord.hpp': ('LiveInput', 'Parameter', 'Display', 'Registration', 'ExtensionRecord'),
    PLATFORM + 'drum/DrumlinePage.hpp': ('DrumlinePageParameter', 'DrumlinePage'),
    PUBLIC + 'extension/DrumlinePage.hpp': ('Choices', 'Voice', 'Processor'),
    PUBLIC + 'extension/MasterProcessor.hpp': ('Processor',),
    PUBLIC + 'extension/SampleStudio.hpp': ('Editor', 'Player', 'Borrowed'),
    PUBLIC + 'sample_engine/SampleEngine.hpp': ('SampleRegion',),
    PUBLIC + 'sampling/SampleView.hpp': ('SampleView',),
    PUBLIC + 'extension/LiveInput.hpp': ('Row', 'Performance', 'Controls', 'Parameters'),
    PUBLIC + 'extension/Extension.hpp': ('RecordingContext', 'Context', 'SequencerTrack', 'Sequencer', 'BarLoop', 'LiveNote', 'NoteOff', 'Tick', 'Note', 'Control', 'Actions',
                                         'InputActivity', 'Hooks', 'Motion', 'InputMonitor', 'MotionActions', 'InputMonitorText',
                                         'MotionHooks'),
}
# What may get fields at its end in a new minor version: a structure, an enumeration (enumerators) or an entry list.
# A mod's own record, and each table the base reads that the record points to, the base copies as far as the mod's minor
# version goes, the rest zero (LoadFile.hpp placedTable): SIZES names the list of sizes of each.
SIZES = {
    'runtime/MachineRecord.hpp MachineRecord': 'kMachineSizes',
    'sdk/platform/common/extension/ExtensionRecord.hpp ExtensionRecord': 'kExtensionSizes',
    'synth/SynthControls.hpp SynthControls': 'kSynthControlsSizes',
    'synth/Lfo.hpp LfoMachine': 'kLfoMachineSizes',
    'sample/SampleMachines.hpp SampleMachine': 'kSampleMachineSizes',
    'drum/DrumMachines.hpp DrumMachine': 'kDrumMachineSizes',
    'drum/DrumModelEdit.hpp DrumModelEdit': 'kDrumModelEditSizes',
    'drum/DrumKitControls.hpp DrumKit': 'kDrumKitSizes',
    'drum/DrumSend.hpp DrumSendKit': 'kDrumSendKitSizes',
    'synth/TrackStage.hpp Stage': 'kStageSizes',
    'audio/AudioOwner.hpp Owner': 'kOwnerSizes',
    'track/TrackControl.hpp ControlMachine': 'kControlMachineSizes',
    PLATFORM + 'player/Players.hpp Player': 'kPlayerSizes',
    PLATFORM + 'player/Players.hpp PlayerShift': 'kPlayerShiftSizes',
    PLATFORM + 'player/Players.hpp PlayerGlobal': 'kPlayerGlobalSizes',
    PUBLIC + 'extension/Extension.hpp Hooks': 'kHooksSizes',
    PUBLIC + 'extension/Extension.hpp MotionHooks': 'kMotionHooksSizes',
    'sdk/platform/common/extension/ExtensionRecord.hpp LiveInput': 'kLiveInputSizes',
    'sdk/platform/common/extension/ExtensionRecord.hpp Registration': 'kRegistrationSizes',
    PLATFORM + 'drum/DrumlinePage.hpp DrumlinePage': 'kDrumlinePageSizes',
    PUBLIC + 'extension/SampleStudio.hpp Editor': 'kEditorSizes',
    PUBLIC + 'extension/SampleStudio.hpp Player': 'kStudioPlayerSizes',
}
# The structures the base allocates and fills itself before it hands them to a mod, which reads the fields it knows:
# {name: where the base keeps it}. A mod that holds an older, shorter one and passes it to an export is safe only while
# the export leaves the fields added after it alone (for the reviewer).
BASE_FILLED = {
    'ui/ScreenInput.hpp Input': 'loadable/LoadPages.hpp display_input, display/ScreenDrawing.hpp display_input',
    'track_control/TrackControl.hpp Input': 'track/TrackControl.cpp input, filled before each call',
    'track_control/TrackControl.hpp Overlay': 'track/TrackControl.cpp overlay, whose outputs it clears before each call',
    PUBLIC + 'extension/Extension.hpp Control': 'common/extension/ExtensionRuntime.cpp dispatch, supplied by ExtensionStock.cpp',
    PUBLIC + 'extension/Extension.hpp Actions': 'common/extension/ExtensionRuntime.cpp actions',
    PUBLIC + 'extension/Extension.hpp Context': 'common/extension/ExtensionRuntime.cpp current',
}
ENTRY_TABLES = ('ENTRIES', 'GUI_ENTRIES', 'CONTROL_ENTRIES')
# The enumerations that may get enumerators at their end. A mod writes these and the base reads them, so an older mod
# never writes the new ones:
WRITTEN_ENUMS = {
    PUBLIC + 'parameters/ParameterDescriptor.hpp enum Caption', PUBLIC + 'parameters/ParameterDescriptor.hpp enum Mapping',
    PUBLIC + 'ui/Frame.hpp enum Paint', PUBLIC + 'ui/ExtendedFrame.hpp enum PathVerb',
    PLATFORM + 'synth/SynthControls.hpp enum LegacyStyle', PLATFORM + 'telemetry/Protocol.hpp enum Mode',
    PUBLIC + 'player/Player.hpp enum UpdateMode', PUBLIC + 'extension/Extension.hpp enum CheckpointCommand',
}
# The base hands these to a mod, which an older mod meets values it doesn't know of: each may grow only while its
# declaration says, just before it, what a mod reads an unknown value as (UNKNOWN_NOTE, docs/loadable-standard.md).
HANDED_ENUMS = {
    PUBLIC + 'player/Player.hpp enum NoteSource', PUBLIC + 'player/Player.hpp enum InstrumentKind',
    PUBLIC + 'extension/Extension.hpp enum CheckpointResult',
}
UNKNOWN_NOTE = 'A mod reads a value it doesn\'t know as'
GROWS = {*SIZES, *BASE_FILLED, *ENTRY_TABLES, *WRITTEN_ENUMS, *HANDED_ENUMS}


def unknown_noted(name):
    """Whether the enumeration `name` (an entry's name) says, in the comment just before it, what a mod reads an unknown
    value as."""
    path, _, declared = name.partition(' enum ')
    text = source(path)
    at = re.search(rf'\benum\s+(?:class\s+)?{re.escape(declared.rpartition("::")[2])}\b', text)
    return bool(at) and UNKNOWN_NOTE in '\n'.join(text[:at.start()].splitlines()[-6:])
# The compiler's own routines and C's, whose arguments are fixed, and the boot ROM's versions of such (romFloat).
COMPILER = ('___udivsi3', '___umodsi3', '___divsi3', '___modsi3', '___muldi3', '_memset', '_memcpy',
            *map(rom_float.entry, rom_float.ROUTINES))


def source(path):
    return (xymod.ROOT / path).read_text(encoding='utf-8')


def code(path):
    """A file's text without its comments and preprocessor lines."""
    return re.sub(r'^\s*#(?:[^\n]*\\\n)*[^\n]*', '', re.sub(r'//[^\n]*|/\*.*?\*/', '', source(path), flags=re.S), flags=re.M)


def tokens(text):
    return re.findall(r'[A-Za-z_][A-Za-z_0-9]*|[0-9]+|[^\s]', text)


def record(text, name):
    """The body of a named aggregate, including interior unions."""
    begin = re.search(rf'\bstruct\s+{name}\s*{{', text)
    require(begin is not None, f'Missing loadable ABI record {name}')
    depth = 1
    for i in range(begin.end(), len(text)):
        depth += (text[i] == '{') - (text[i] == '}')
        if not depth:
            return text[begin.end():i]
    raise ValueError(f'Unterminated loadable ABI record {name}')


def declarations(text, pattern):
    """Keep these definitions in one shape record, independent of whitespace and comments."""
    found = re.findall(pattern, text, flags=re.M)
    require(found, f'Missing loadable ABI declarations matching {pattern}')
    return [tokens(declaration) for declaration in found]


def declared(name, headers):
    """Each declaration of a plain C export: of another name bound to it, else of its own."""
    def before(at):
        return headers[max(headers.rfind(mark, 0, at.start()) for mark in ';{}"') + 1:at.start()]
    for at in re.finditer(rf'__asm__\s*\(\s*"{name}"\s*\)', headers):
        yield before(at)
    for at in re.finditer(rf'\b{name[1:]}\s*(\([^()]*\))\s*;', headers):
        # A type stands before a declaration's name, not an expression.
        if '&&' not in before(at) and re.fullmatch(r'\s*(?!(?:return|else)\b)[\w:]+(?:\s+[\w:]+)*[\s*&]+', before(at)):
            yield f'{before(at)}{name[1:]}{at[1]}'


def signature(name, headers):
    """What a plain C export takes and gives, without its parameters' names, which its symbol does not say."""
    found = next(declared(name, headers), None)
    require(found is not None, f'{name}: declare this export in an SDK header, so that its arguments can be recorded')
    text = re.sub(r'\b(?:extern|inline)\b|\w+::', '', found)
    return ' '.join(tokens(re.sub(r'(?<=[\w*& ])([ *&])\s*\w+\s*(?=[,)])', r'\1', text)))


# Where the headers are whose definitions a mod can reach.
HEADERS = ('sdk/include/opxy', 'sdk/platform/opxy-1.2.1', 'sdk/platform/common')


def first_branches(path):
    """A file's code without comments and preprocessor lines, of each #if only its first branch: what the headers define
    for the same name in another branch is another build's."""
    text = re.sub(r'//[^\n]*|/\*.*?\*/', '', source(path), flags=re.S)
    text = re.sub(r'\\\n', ' ', text)
    lines, dropping = [], []
    for line in text.split('\n'):
        directive = re.match(r'\s*#\s*(\w+)', line)
        word = directive[1] if directive else ''
        if word in ('if', 'ifdef', 'ifndef'):
            dropping.append(False)
        elif word in ('elif', 'else') and dropping:
            dropping[-1] = True
        elif word == 'endif' and dropping:
            dropping.pop()
        elif not directive and not any(dropping):
            lines.append(line)
    return '\n'.join(lines)


def header_files():
    """{path: its code} of every SDK header."""
    return {path.relative_to(xymod.ROOT).as_posix(): first_branches(path.relative_to(xymod.ROOT).as_posix())
            for folder in HEADERS for path in sorted((xymod.ROOT / folder).rglob('*.hpp'))}


def entry(d):
    """The name a reached definition is recorded under."""
    label = {'aggregate': '', 'enum': 'enum ', 'alias': 'using ', 'constant': 'const ', 'enumerator': 'enumerator '}[d.kind]
    inner = [s[1:] for s in d.scope if s.startswith('+')]
    return f'{d.path} {label}{"::".join((*inner, d.name))}'


def mangled_name(symbol):
    """The scope and name of a C++ symbol's function (Itanium ABI), e.g. ('opxy', 'platform'), 'player_row'."""
    text = symbol[3:] if symbol.startswith('__Z') else symbol[2:]
    nested = text.startswith('N')
    text = text[1:].lstrip('KV') if nested else text
    parts = []
    while text and text[0].isdigit():
        size = int(re.match(r'\d+', text)[0])
        digits = len(str(size))
        parts.append(text[digits:digits + size])
        text = text[digits + size:]
        if not nested:
            break
    return tuple(parts[:-1]), parts[-1]


def export_declaration(name, files):
    """(path, scope, text) of an export's declaration in the headers."""
    if name.startswith('__Z'):
        scope, function = mangled_name(name)
        for path, text in files.items():
            for at in re.finditer(rf'\b{function}\s*\(', text):
                start = max(text.rfind(mark, 0, at.start()) for mark in ';{}') + 1
                head = text[start:at.start()]
                if not re.fullmatch(r'\s*(?:(?:extern|inline|static|virtual|const|volatile|unsigned|struct)\s+)*[\w:<>]+(?:\s+[\w:<>]+)*[\s*&]+',
                                    head) or re.search(r'\b(?:return|else|if|while)\b|=', head):
                    continue
                here = abi_types.bare(abi_types.scope_at(text, at.start()))
                if here[-len(scope):] != scope and here != scope:
                    continue
                close = abi_types.matching(abi_types.tokens(text[at.end() - 1:]), 0, '(', ')')
                parameters = abi_types.tokens(text[at.end() - 1:])[1:close]
                return path, abi_types.scope_at(text, at.start()), abi_types.tokens(head), parameters
        raise ValueError(f'{name}: declare this export in an SDK header, so that what it gives can be recorded')
    for path, text in files.items():
        found = next(declared(name, text), None)
        if found is not None:
            at = text.find(found.strip()[:40]) if found.strip() else 0
            toks = abi_types.tokens(found)
            if '(' in toks:
                open_ = toks.index('(')
                close = abi_types.matching(toks, open_, '(', ')')
                return path, abi_types.scope_at(text, max(at, 0)), toks[:open_ - 1], toks[open_ + 1:close]
            return path, abi_types.scope_at(text, max(at, 0)), toks, None
    raise ValueError(f'{name}: declare this export in an SDK header, so that its arguments can be recorded')


def reached(files, roots, exports):
    """{entry: text} of every definition that the roots (path, name) and the exports reach, but the roots."""
    headers = abi_types.Headers(files)
    queue, own = [], set()
    for path, name in roots:
        found = [d for d in headers.by_name.get(name, ()) if d.path == path]
        require(found, f'Missing loadable ABI record {name} in {path}')
        for d in found:
            own.add(entry(d))
            queue.append((d, *abi_types.uses(d)))
    for name in exports:
        path, scope, result, parameters = export_declaration(name, files)
        d = abi_types.Definition('export', name, path, scope, [])
        types, values = abi_types.declarator_types(result if parameters is None else [*result, '_'], True)
        more_types, more_values = abi_types.parameter_types(parameters or [])
        types, values = types + more_types, values + more_values
        queue.append((d, types, values, set()))
    found, unresolved = abi_types.walk(headers, queue)
    require(not unresolved, 'What mods and the loader share uses names that no SDK header defines: ' +
            ', '.join(f'{name} (in {where})' for name, where in unresolved) +
            '. Define them in a header, or name a type only ever passed by pointer in tooling/abi_types.py OPAQUE')
    layout = {}
    for d in found.values():
        key = entry(d)
        if key not in own:
            layout[key] = f'{layout[key]} | {d.text}' if key in layout else d.text
    return dict(sorted(layout.items()))


def snapshot():
    """{name: its declaration}, for all that a mod and the loader must agree on but the list of exports: the structures,
    callbacks and exports, and every definition they reach."""
    types = code(PUBLIC + 'core/Types.hpp') + code(PUBLIC + 'hardware/Limits.hpp')
    control = code(PUBLIC + 'track_control/TrackControl.hpp')
    voices = code(PLATFORM + 'loadable/LoadedVoices.hpp')
    pages, rows = code(PLATFORM + 'loadable/LoadPages.hpp'), code(PLATFORM + 'loadable/LoadRows.hpp')
    layout = {f'{file} {name}': ' '.join(tokens(record(code(folder + file), name)))
              for folder, group in ((PUBLIC, RECORDS), (PLATFORM, MACHINE_RECORDS), ('', EXTENSION_RECORDS))
              for file, names in group.items() for name in names}
    layout.update({f'LoadedVoices.hpp {name}': ' '.join(tokens(record(voices, name))) for name in ('Audio', 'Shape')})
    for found in (declarations(types, r'^(using .+?;|const unsigned (?:page_controls|parameter_slots) = .+?;)'),
                  declarations(control, r'^(const u32 \w+_capacity = .+?;|const u32 (?:all_tracks|track_parameters|display_words) = .+?;)'),
                  declarations(code(PUBLIC + 'synth/Synth.hpp'), r'^(const u32 shift_entries = .+?;)'),
                  declarations(voices, r'^(using (?:Note|Render) = .+?;)'),
                  declarations(pages, r'^(using Display(?:Reset|Render) = .+?;)'),
                  declarations(record(rows, 'LoadedControl'), r'^\s*((?:void|u32) \(\*(?:reset|control|save|load)\)[^;]+;)')):
        for declaration in found:
            name, _, value = ' '.join(declaration).partition(' = ')
            layout[name] = value
    for name in ('DESC_HEAD', 'DESC_TAIL', 'DESC_MORE', 'DISPLAY', 'PARAMETER', 'REQUEST', 'CONTROL', 'SHIFT', 'VOICE', 'CAPTION'):
        layout[f'format {name}'] = getattr(xymod if name == 'REQUEST' else descriptors, name).format
    layout.update({f'display flag {name}': str(bit) for name, bit in descriptors.DISPLAY_FLAGS.items()})
    layout.update({name: ' '.join(getattr(xymod, name)) for name in ENTRY_TABLES})
    headers = ''.join(code(path.relative_to(xymod.ROOT)) for folder in (PUBLIC, PLATFORM)
                      for path in sorted((xymod.ROOT / folder).rglob('*.hpp')))
    plain = [name for name in xymod.EXPORT_NAMES if not name.startswith(('stock_', '__Z')) and name not in COMPILER]
    layout.update({name: signature(name, headers) for name in plain})
    files = header_files()
    roots = [(folder + file, name) for folder, group in ((PUBLIC, RECORDS), (PLATFORM, MACHINE_RECORDS), ('', EXTENSION_RECORDS))
             for file, names in group.items() for name in names]
    roots += [(PLATFORM + 'loadable/LoadedVoices.hpp', name) for name in ('Audio', 'Shape', 'Note', 'Render')]
    roots += [(PLATFORM + 'loadable/LoadPages.hpp', name) for name in ('DisplayReset', 'DisplayRender')]
    # A C++ export's symbol says its arguments' types by name but not what it gives: record its declaration too.
    cxx = [name for name in xymod.EXPORT_NAMES if name.startswith('__Z')]
    for name in cxx:
        path, scope, result, parameters = export_declaration(name, files)
        result = [r for r in result if r not in ('static', 'inline', 'extern')]
        layout[name] = f"{' '.join(result)} ( {abi_types.unnamed(parameters)} )"
    layout.update(reached(files, roots, [*plain, *cxx]))
    return layout


def extension_growth(name, old, new):
    """A constructor or a with_* helper may change when a field is appended.
    Keep every storage declaration, including the names, order and function signatures.
    Only remove inline constexpr constructors and copy helpers on these three records.
    """
    owner = name.split()[-1]
    if owner not in ('Hooks', 'Actions', 'Control') or name != PUBLIC + 'extension/Extension.hpp ' + owner:
        return False
    helper = re.compile(rf'\bconstexpr {owner} (?:with_\w+ )?\( [^;{{}}]*?\) (?:const )?(?:: [^;{{}}]*? )?'
                        r'\{ [^{}]*?\}')
    # Methods follow the data. Only accept inline helpers after the first one.
    before, after = (text.partition(' constexpr ') for text in (old, new))
    return (all(sep and fields.endswith(' ;') and not helper.sub('', 'constexpr ' + methods).strip()
                for fields, sep, methods in (before, after))
            and after[0].startswith(before[0] + ' ') and 'virtual' not in after[0].split())


def longer(old, new):
    """Whether `new` is `old` with more at its end, word by word: for an enumeration, more enumerators before its end."""
    if old.endswith('}') and new.endswith('}'):  # an enumeration's body
        old, new = old[:-1].rstrip().rstrip(','), new[:-1].rstrip().rstrip(',')
        return new != old and new.split()[:len(old.split())] == old.split() and new.split()[len(old.split())] == ','
    return new != old and new.split()[:len(old.split())] == old.split()


def held_whole(name, layout):
    """The recorded structures that hold the structure `name` (an entry's name) whole, not behind a pointer."""
    struct = name.rpartition(' ')[2].rpartition('::')[2]
    pattern = re.compile(rf'(?<![\w:]){re.escape(struct)} (?:const )?[A-Za-z_]\w* (?:;|\[|,)')
    return sorted(other for other, text in layout.items() if other != name and pattern.search(text))


def compare(old_exports, exports, old, new):
    """(what is added, what no longer fits a mod built before, the records that grew), each as text for a person."""
    added = [f'export {name}' for name in exports[len(old_exports):]]
    broken = [f'export {i}, {name}, moved or went: keep every old one in its place and add new ones at the end of the list'
              for i, name in enumerate(old_exports) if exports[i:i + 1] != [name]][:1]
    grew = []
    for name, text in new.items():
        unnoted = name in HANDED_ENUMS and not unknown_noted(name)
        if name not in old:
            added.append(name)
        elif (name in GROWS and not unnoted and (longer(old[name], text) or extension_growth(name, old[name], text))
              and not (held := held_whole(name, new))):
            added.append(f'{name}, longer')
            grew.append(name)
        elif text != old[name]:
            if unnoted and longer(old[name], text):
                advice = f': say just before it what a mod reads an unknown value as ("{UNKNOWN_NOTE} ...")'
            elif name in GROWS and longer(old[name], text):
                advice = f': {", ".join(held)} holds it whole, so it can\'t grow'
            elif name in GROWS:
                advice = ': only add at its end'
            elif ' enum ' in name:
                advice = ': an enumeration may grow only if WRITTEN_ENUMS or HANDED_ENUMS (tooling/loadable_abi.py) names it'
            elif name.partition(' ')[0].endswith('.hpp') or name.startswith('sdk/'):
                advice = (': keep it, and put new data behind a new pointer at the end of a record or table that may grow '
                          '(tooling/loadable_abi.py SIZES); a synth\'s new callback is a new entry at the end of ENTRIES')
            else:
                advice = ''
            broken.append(f'{name} changed{advice}')
    return added, broken + [f'{name} went: keep it' for name in old if name not in new], grew


def shown(name, exports):
    """Whether a file shows by itself if it uses this addition (compare's): an export, or its own declaration; or a table
    whose size the loader keeps by minor version. Not a new structure: a base may reach it from a record it had."""
    return name.startswith('export ') or name in exports or name.removesuffix(', longer') in SIZES and name.endswith(', longer')


def verify_options(minors, users, refused):
    """Check that MINORS_FILE has what every loader base links (native.LOADER_BASE_USERS) and the player options that are
    refused a package (eligible.PLAYER_REFUSED), so that a change to either is a minor version's."""
    file = interface.MINORS_FILE
    named = lambda key: {name for entry in minors for name in entry.get(key, ())}
    links, left = named('links'), named('refuses') - named('accepts')
    for wrong, text in ((links - {*users}, '{} went from LOADER_BASE_USERS: a mod may need it, so keep it or raise the major version'),
                        ({*users} - links, 'list in "links" of the new minor version what every loader base links since it: {}'),
                        (left - {*refused}, 'list in "accepts" of the new minor version the player options no longer refused: {}'),
                        ({*refused} - left, 'list in the first entry\'s "refuses" the player options refused a package: {}')):
        require(not wrong, f'{file}: {text.format(", ".join(sorted(wrong)))}')


def verify_shown(entries, names):
    """Check that none of these entries of MINORS_FILE is `detectable` beside an addition that a file does not show by
    itself (`names`), unless a `shown` names what does. Which of several new versions one came with is not known."""
    hidden = [name for name in names if not any(name in entry.get('shown', {}) for entry in entries)]
    require(not hidden or not any(entry.get('detectable') for entry in entries),
            f'A file does not show whether it uses {", ".join(hidden)}: leave "detectable" out of the new entry in '
            f'{interface.MINORS_FILE}, or name in its "shown" what in the file does')


def verify_minors(document, minors, previous=None, added=(), users=None, refused=()):
    """Check MINORS_FILE, from which a file's version is computed (tooling/loadable/interface.py): an entry per minor
    version, the last with every export, the target branch's (`previous`) unchanged, and `detectable` only for a
    minor version whose additions (`added`, `links` and `accepts`) a file all shows, by themselves or by what the
    entry's `shown` names. `users`, `refused`: what verify_options checks."""
    file, (major, minor), count = interface.MINORS_FILE, document['abi'], len(document['exports'])
    require(len(minors) == minor + 1 and minors[-1]['exports'] == count,
            f'{file} needs an entry for each minor version from {major}.0 to {major}.{minor}, the last with "exports": {count}. '
            'Add "detectable": true to a new one if all it adds is exports, longer tables, sections and manifest fields, '
            'and list in "served" the older exports whose service every base now links')
    if users is not None:
        verify_options(minors, users, refused)
    require(all(a['exports'] <= b['exports'] for a, b in zip(minors, minors[1:])), f'{file}: the exports of a minor version went down')
    for index, (before, entry) in enumerate(zip(minors, minors[1:]), 1):
        unknown = [name for name in entry.get('served', ()) if name not in document['exports'][:before['exports']]]
        require(not unknown, f'{file}: "served" is for exports of an earlier version, not {", ".join(unknown)}')
        shows = {*entry.get('served', ()), *entry.get('package', ()), *document['exports'][before['exports']:entry['exports']]}
        # All extension files carry Hooks, even if none of their callbacks subscribe.
        # A larger table makes its version observable for the arguments the base supplies.
        if index in interface.table_versions('kHooksSizes') and 'kHooksSizes' in interface.table_lists('extension'):
            shows.add('extension hooks')
        for name, by in entry.get('shown', {}).items():
            require(by and shows.issuperset(by), f'{file}: "shown" must name what shows {name} in a file: a new export, or '
                                                 'something in "served" or "package" of the same entry')
        verify_shown([entry], dict.fromkeys([*entry.get('links', ()), *entry.get('accepts', ())]))
    if previous is None:
        return
    # A new option that is refused a package changes no base, so the first entry's `refuses` may get longer.
    older = [{key: value for key, value in entry.items() if key != 'refuses'} for entry in minors[:len(previous)]]
    require(older == [{key: value for key, value in entry.items() if key != 'refuses'} for entry in previous] and
            all({*was.get('refuses', ())} <= {*now.get('refuses', ())} for was, now in zip(previous, minors)),
            f'{file}: keep the entries of the versions before as they are')
    verify_shown(minors[len(previous):], [name for name in added if not shown(name, document['exports'])])


def verify(document, recorded, observed, previous=None, sizes='', minors=(), previous_minors=None, users=None, refused=()):
    """`previous`: the target branch's (exports.json, layout.json or None). `sizes`: the source of the lists in SIZES.
    `minors`: MINORS_FILE, and the target branch's or None. `users`, `refused`: verify_options."""
    changed = sorted(name for name in {*recorded, *observed} if recorded.get(name) != observed.get(name))
    require(not changed, f'What mods and the loader share changed: {", ".join(changed)}. If you meant it, run '
                         f'`python -m tooling.loadable_abi --record` and raise "abi" in {ABI_FILE}: the minor version if you '
                         'only added, the major if a mod built before no longer fits')
    if previous is None:
        return verify_minors(document, minors, users=users, refused=refused)
    before, layout = previous
    (major, minor), was = document['abi'], tuple(before['abi'])
    version = '.'.join(map(str, was))
    require((major, minor) >= was, f'The interface version in {ABI_FILE} went back from {version}')
    if major > was[0]:
        return verify_minors(document, minors, users=users, refused=refused)
    added, broken, grew = compare(before['exports'], document['exports'], layout or observed, observed)
    require(not broken, f'Mods built for interface {version} would break:\n- ' + '\n- '.join(broken) +
            f'\nIf it can\'t be avoided, raise the major version ("abi" in {ABI_FILE}) to {major + 1}.0; every mod must then be built again.')
    require(not added or minor > was[1], f'Added to interface {version}: {", ".join(added)}. '
                                         f'Raise "abi" in {ABI_FILE} to {major}.{was[1] + 1}')
    for name in grew:
        listed = re.search(rf'\b{SIZES[name]}\[\] = \{{([^;]*)\}};', sizes) if name in SIZES else None
        earlier = listed and any(int(m) <= was[1] for m, _bytes in re.findall(r'\{(\d+), (\d+)u?\}', listed[1]))
        require(name not in SIZES or (listed and re.search(rf'\{{{minor},', listed[1]) and earlier),
                f'{name} grew: keep its size for {version} in {SIZES.get(name)} (LoadFile.hpp) as a number, '
                f'{{<its first minor>, <bytes>}}, and add {{{minor}, sizeof(...)}} after it')
    verify_minors(document, minors, previous_minors, added, users, refused)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', help='Git revision to compare with: what mods in use were built for')
    parser.add_argument('--record', action='store_true', help=f'Write the current declarations to {LAYOUT_FILE}')
    args = parser.parse_args()
    observed = snapshot()
    if args.record:
        (xymod.ROOT / LAYOUT_FILE).write_text(json.dumps(observed, indent=1) + '\n', encoding='utf-8')
        return
    previous = [None, None, None]
    for i, path in enumerate((ABI_FILE, LAYOUT_FILE, interface.MINORS_FILE) if args.base else ()):
        result = subprocess.run(['git', 'show', f'{args.base}:{path}'], cwd=xymod.ROOT, text=True, capture_output=True)
        # The PR that introduces a file has nothing to compare it with.
        if result.returncode and not any(message in result.stderr for message in ('does not exist in', 'exists on disk, but not in')):
            raise ValueError(result.stderr.strip())
        if not result.returncode:
            previous[i] = json.loads(result.stdout)
    verify(json.loads(source(ABI_FILE)), json.loads(source(LAYOUT_FILE)), observed, previous[:2] if previous[0] else None,
           code(PLATFORM + 'loadable/LoadFile.hpp'), interface.MINORS, previous[2], LOADER_BASE_USERS, PLAYER_REFUSED)


if __name__ == '__main__':
    main()
