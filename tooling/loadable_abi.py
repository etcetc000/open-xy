"""Check that a change to what mods and the loader share only adds to it, or raises the interface's major version."""
import argparse
import json
import re
import subprocess

from . import rom_float
from .formats import require
from .loadable import descriptors, xymod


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
    'player/Players.hpp': ('PlayerEntry',),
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
    PUBLIC + 'extension/Extension.hpp': ('RecordingContext', 'Context', 'LiveNote', 'NoteOff', 'Tick', 'Note', 'Control', 'Actions',
                                         'InputActivity', 'Hooks', 'Motion', 'InputMonitor', 'MotionActions', 'InputMonitorText',
                                         'MotionHooks'),
}
# These may get fields at their end in a new minor version. The loader reads a mod's own record as far as the mod's
# minor version goes (SIZES: its list of sizes, LoadFile.hpp placedRecord). It hands the others to a mod, which looks at
# the fields it knows. A mod can hold one of those itself and pass it to an export, which must then leave the fields added
# after the export alone.
SIZES = {'runtime/MachineRecord.hpp MachineRecord': 'kMachineSizes',
         'sdk/platform/common/extension/ExtensionRecord.hpp ExtensionRecord': 'kExtensionSizes'}
ENTRY_TABLES = ('ENTRIES', 'GUI_ENTRIES', 'CONTROL_ENTRIES')
GROWS = {*SIZES, 'ui/ScreenInput.hpp Input', PUBLIC + 'extension/Extension.hpp Context', *ENTRY_TABLES}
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


def snapshot():
    """{name: its declaration}, for all that a mod and the loader must agree on but the list of exports."""
    draw = code(PUBLIC + 'ui/Frame.hpp')
    types = code(PUBLIC + 'core/Types.hpp') + code(PUBLIC + 'hardware/Limits.hpp')
    control = code(PUBLIC + 'track_control/TrackControl.hpp')
    voices = code(PLATFORM + 'loadable/LoadedVoices.hpp')
    pages, rows = code(PLATFORM + 'loadable/LoadPages.hpp'), code(PLATFORM + 'loadable/LoadRows.hpp')
    layout = {f'{file} {name}': ' '.join(tokens(record(code(folder + file), name)))
              for folder, group in ((PUBLIC, RECORDS), (PLATFORM, MACHINE_RECORDS), ('', EXTENSION_RECORDS))
              for file, names in group.items() for name in names}
    layout.update({f'LoadedVoices.hpp {name}': ' '.join(tokens(record(voices, name))) for name in ('Audio', 'Shape')})
    for found in (declarations(types, r'^(using .+?;|const unsigned (?:page_controls|parameter_slots) = .+?;)'),
                  declarations(draw, r'^(const u32 text_capacity .+?;|enum Paint\s*:\s*u32\s*\{[^}]+\};)'),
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
    layout.update({name: signature(name, headers) for name in xymod.EXPORT_NAMES
                   if not name.startswith(('stock_', '__Z')) and name not in COMPILER})
    return layout


def compare(old_exports, exports, old, new):
    """(what is added, what no longer fits a mod built before, the records that grew), each as text for a person."""
    added = [f'export {name}' for name in exports[len(old_exports):]]
    broken = [f'export {i}, {name}, moved or went: keep every old one in its place and add new ones at the end of the list'
              for i, name in enumerate(old_exports) if exports[i:i + 1] != [name]][:1]
    grew = []
    for name, text in new.items():
        if name not in old:
            added.append(name)
        elif text != old[name] and name in GROWS and text.startswith(old[name]):
            added.append(f'{name}, longer')
            grew.append(name)
        elif text != old[name]:
            broken.append(f'{name} changed' + (': only add fields at its end' if name in GROWS else
                                               ': keep it, and put new data behind a new pointer at the end of the main record'
                                               if name.partition(' ')[0].endswith('.hpp') else ''))
    return added, broken + [f'{name} went: keep it' for name in old if name not in new], grew


def verify(document, recorded, observed, previous=None, sizes=''):
    """`previous`: the target branch's (exports.json, layout.json or None). `sizes`: the source of the lists in SIZES."""
    changed = sorted(name for name in {*recorded, *observed} if recorded.get(name) != observed.get(name))
    require(not changed, f'What mods and the loader share changed: {", ".join(changed)}. If you meant it, run '
                         f'`python -m tooling.loadable_abi --record` and raise "abi" in {ABI_FILE}: the minor version if you '
                         'only added, the major if a mod built before no longer fits')
    if previous is None:
        return
    before, layout = previous
    (major, minor), was = document['abi'], tuple(before['abi'])
    version = '.'.join(map(str, was))
    require((major, minor) >= was, f'The interface version in {ABI_FILE} went back from {version}')
    if major > was[0]:
        return
    added, broken, grew = compare(before['exports'], document['exports'], layout or observed, observed)
    require(not broken, f'Mods built for interface {version} would break:\n- ' + '\n- '.join(broken) +
            f'\nIf it can\'t be avoided, raise the major version ("abi" in {ABI_FILE}) to {major + 1}.0; every mod must then be built again.')
    require(not added or minor > was[1], f'Added to interface {version}: {", ".join(added)}. '
                                         f'Raise "abi" in {ABI_FILE} to {major}.{was[1] + 1}')
    for name in grew:
        require(name not in SIZES or re.search(rf'\b{SIZES[name]}\[\] = \{{[^;]*\{{{minor},', sizes),
                f'{name} grew: add {{{minor}, its new size}} to {SIZES.get(name)} (LoadFile.hpp), and give the size before it '
                'as the offset of the first new field')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', help='Git revision to compare with: what mods in use were built for')
    parser.add_argument('--record', action='store_true', help=f'Write the current declarations to {LAYOUT_FILE}')
    args = parser.parse_args()
    observed = snapshot()
    if args.record:
        (xymod.ROOT / LAYOUT_FILE).write_text(json.dumps(observed, indent=1) + '\n', encoding='utf-8')
        return
    previous = [None, None]
    for i, path in enumerate((ABI_FILE, LAYOUT_FILE) if args.base else ()):
        result = subprocess.run(['git', 'show', f'{args.base}:{path}'], cwd=xymod.ROOT, text=True, capture_output=True)
        # The PR that introduces a file has nothing to compare it with.
        if result.returncode and not any(message in result.stderr for message in ('does not exist in', 'exists on disk, but not in')):
            raise ValueError(result.stderr.strip())
        if not result.returncode:
            previous[i] = json.loads(result.stdout)
    verify(json.loads(source(ABI_FILE)), json.loads(source(LAYOUT_FILE)), observed, previous if previous[0] else None,
           code(PLATFORM + 'loadable/LoadFile.hpp'))


if __name__ == '__main__':
    main()
