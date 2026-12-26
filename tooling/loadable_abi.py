"""Check that changes to the modules' wire layout use a new runtime interface version."""
import argparse
import hashlib
import json
import re
import subprocess

from .formats import require
from .loadable import descriptors, xymod


ABI_FILE = 'sdk/abi/exports.json'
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
    'player/Players.hpp': ('PlayerEntry', 'Player', 'PlayerSaved', 'PlayerSavedMore'),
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


def source(path):
    return (xymod.ROOT / path).read_text(encoding='utf-8')


def code(path):
    return re.sub(r'//[^\n]*|/\*.*?\*/', '', source(path), flags=re.S)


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


def export_calls(names):
    """How the SDK's headers declare each export with a C name: its result and arguments. A C++ name carries its
    arguments, and a stock_ name is an address."""
    names = [n.removeprefix('_') if n.startswith(('_sdk_', '_opxy_')) else n for n in names]
    names = [n for n in names if n.startswith(('sdk_', 'opxy_'))]
    found = {name: set() for name in names}
    for path in sorted((xymod.ROOT / 'sdk').rglob('*.hpp')):
        text = path.read_text(encoding='utf-8')
        here = [name for name in names if name in text]
        if not here:
            continue
        text = re.sub(r'//[^\n]*|/\*.*?\*/|^\s*#[^\n]*', '', text, flags=re.S | re.M)
        for statement in re.split(r'[;{}]', text):
            for name in here:
                # A declaration: a type, then the name, or another name bound to it.
                named = re.match(rf'\s*(?!return\b|else\b)(?:extern\s*"C"\s*)?[\w:]+(?:\s+[\w:]+)*[\s*&]+{name}\s*\([^()]*\)\s*(?:__asm__\s*\([^()]*\)\s*)?$', statement)
                if named and '&&' not in statement or re.search(rf'__asm__\("_?{name}"\)', statement):
                    found[name].add(' '.join(tokens(statement)))
    return {name: sorted(declared) for name, declared in found.items()}


def snapshot():
    drawing_js = code('sdk/browser/display.mjs')
    drawing_table = re.search(r'\bconst INPUT_BYTES = \{([^}]+)\}', drawing_js)
    require(drawing_table is not None, 'Missing browser drawing ABI input sizes')
    drawing = {int(v): int(n) for v, n in re.findall(r'(\d+)\s*:\s*(\d+)', drawing_table[1])}
    require(drawing, 'Empty browser drawing ABI input sizes')
    draw = code(PUBLIC + 'ui/Frame.hpp')
    types = code(PUBLIC + 'core/Types.hpp') + code(PUBLIC + 'hardware/Limits.hpp')
    control = code(PUBLIC + 'track_control/TrackControl.hpp')
    voices = code(PLATFORM + 'loadable/LoadedVoices.hpp')
    pages, rows = code(PLATFORM + 'loadable/LoadPages.hpp'), code(PLATFORM + 'loadable/LoadRows.hpp')
    formats = ('DESC_HEAD', 'DESC_TAIL', 'DESC_MORE', 'DISPLAY', 'PARAMETER', 'REQUEST', 'CONTROL', 'SHIFT', 'VOICE', 'CAPTION')
    shape = {
        'drawing': [max(drawing), drawing[max(drawing)]],
        'records': {file: {name: tokens(record(code(PUBLIC + file), name)) for name in names}
                    for file, names in RECORDS.items()},
        'machineRecords': {file: {name: tokens(record(code(PLATFORM + file), name)) for name in names}
                           for file, names in MACHINE_RECORDS.items()},
        'extensionRecords': {file: {name: tokens(record(code(file), name)) for name in names}
                             for file, names in EXTENSION_RECORDS.items()},
        'types': declarations(types, r'^(using .+?;|const unsigned (?:page_controls|parameter_slots) = .+?;)'),
        'drawConstants': declarations(draw, r'^(const u32 text_capacity .+?;|enum Paint\s*:\s*u32\s*\{[^}]+\};)'),
        'trackConstants': declarations(control, r'^(const u32 \w+_capacity = .+?;|const u32 (?:all_tracks|track_parameters|display_words) = .+?;)'),
        'shiftEntries': declarations(code(PUBLIC + 'synth/Synth.hpp'), r'^(const u32 shift_entries = .+?;)'),
        'exportCalls': export_calls(xymod.EXPORT_NAMES),
        'voiceAudio': tokens(record(voices, 'Audio')),
        'voiceShape': tokens(record(voices, 'Shape')),
        'voiceCallbacks': declarations(voices, r'^(using (?:Note|Render) = .+?;)'),
        'displayCallbacks': declarations(pages, r'^(using Display(?:Reset|Render) = .+?;)'),
        'trackCallbacks': declarations(record(rows, 'LoadedControl'),
                                       r'^\s*((?:void|u32) \(\*(?:reset|control|save|load)\)[^;]+;)'),
        'formats': {name: getattr(xymod if name == 'REQUEST' else descriptors, name).format for name in formats},
        'displayFlags': descriptors.DISPLAY_FLAGS,
        'entries': [xymod.ENTRIES, xymod.GUI_ENTRIES, xymod.CONTROL_ENTRIES],
        'exports': xymod.EXPORT_NAMES,
    }
    encoded = json.dumps(shape, separators=(',', ':'), sort_keys=True).encode('ascii')
    return {'drawing_abi': max(drawing), 'sha256': hashlib.sha256(encoded).hexdigest()}


def verify(document, observed, previous=None):
    version = '.'.join(map(str, document['abi']))
    require(document.get('layouts', {}).get(version) == observed,
            f'Loadable interface {version} layout changed. Bump the interface and record the new layout.')
    if previous:
        require(tuple(document['abi']) >= tuple(previous['abi']), 'Loadable interface versions cannot go backwards')
        for old, shape in previous.get('layouts', {}).items():
            require(document['layouts'].get(old) == shape,
                    f'Loadable interface {old} already has a recorded layout. Bump the interface for changes.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', help='Compared Git revision, whose recorded ABI layouts cannot be changed')
    parser.add_argument('--show', action='store_true', help='Print the current layout to record after a version bump')
    args = parser.parse_args()
    observed = snapshot()
    if args.show:
        print(json.dumps(observed))
        return
    document = json.loads(source(ABI_FILE))
    previous = None
    if args.base:
        result = subprocess.run(['git', 'show', f'{args.base}:{ABI_FILE}'], cwd=xymod.ROOT,
                                text=True, capture_output=True)
        # The first loader PR introduces the entire ABI file.
        if result.returncode and not any(message in result.stderr for message in ('does not exist in', 'exists on disk, but not in')):
            raise ValueError(result.stderr.strip())
        if not result.returncode:
            previous = json.loads(result.stdout)
    verify(document, observed, previous)


if __name__ == '__main__':
    main()
