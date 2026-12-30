"""Private instrument registration for the native Drum Synth extension.

The device still needs a numbered instrument for track assignment and saved sounds.
Only the extension supplies this registration. None of the OS bindings are read
from a machine or an untrusted list of artwork paths.
"""
from . import platform_files
from .definition_v2 import read
from .formats import require
from .machines.model import Machine
from .pipeline import document

FILES = ('extension.cpp', 'definition.json', 'core.h', 'timing.h', 'repeat.h', 'release.h', 'delay.h',
         'display.h', 'display.cpp',
         'envelope.h', 'envelope.cpp', 'envelope.svg.fragment')
MODELS = ('kick', 'snare', 'hihat', 'shaker', 'clap', 'congas', 'fm', 'pitch', 'tambourine', 'resonator')


def instrument(root, data, version):
    """Check the extension's fixed slots before adding the platform-owned controls and screens."""
    require(version[0] == 2 and data['id'] == 'drumsynth' and data['drum_synth'] == {} and
            not data['claims'] and not data['actions'] and
            set(data) <= {'id', 'sdk', 'name', 'description', 'note', 'claims', 'actions', 'drum_synth'},
            'drum_synth is a dedicated SDK 2 extension with ID drumsynth and no controller hooks')
    require(not (root / 'machine.json').exists(), 'Drum Synth is an extension only')
    for name in FILES:
        path = root / name
        require(path.is_file() and path.resolve() == path, 'Missing or redirected Drum Synth file: ' + name)
    d = read(root / 'definition.json', 'synth', sdk=version)
    require(d['schema'] == 2 and d['id'] == data['id'] and 'shift' not in d and 'hidePages' not in d,
            'Drum Synth needs its schema 2 instrument definition')
    p, r = d['parameters'], d['resources']
    require([control['id'] for control in p] == ['model', 'random', 'param1', 'param2', 'rndpitch'] and
            p[0].get('choiceIds') == [f'{model}{i}' for model in MODELS for i in range(1, 7)] and
            p[4].get('control') == 1 and p[4].get('choiceIds') == ['off', 'on'] and p[4]['default'] in (0, 1) and
            all(not c.get('absent') for c in p) and
            all(c['mapping'] == dict(kind='linear', minimum=0, maximum=1) for c in p[1:4]),
            'Keep the Drum Synth control slots, model order and random pitch toggle')
    require(r == dict(voiceBytes=896, voiceAlignment=4, voiceCapacity=27, sharedBytes=0,
                      outputPeakQ31=1073741824, releaseCallback=1,
                      display=dict(stateBytes=40, stateAlignment=4, paths=0, points=0, nodes=62, texts=1, palette=1)),
            'The Drum Synth voice and screen layout is fixed')
    layout = document(platform_files.PLATFORM / 'synth/DrumSynth.json')
    r['display']['artwork'] = layout['artwork']
    r['envelopeDisplay'] = layout['envelopeDisplay']
    p[0]['pressStep'] = 6
    p[4].update(toggle=True, label='rnd+ptch')
    return Machine(id=d['id'], name=d['name'], title=data['name'], description=data['description'],
                   root=root, sdk=version, kind='synth', manifest_kind='synth', display='drawing',
                   sources=(), includes=(), definition=d, identity=dict(engine=None, page=None),
                   preset_defaults=dict(amp=dict(attack=0, decay=0, sustain=0, release=16384)), drum_synth=True)
