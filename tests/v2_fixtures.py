"""Small SDK-owned ports, assembled beside the unchanged legacy fixtures."""
import json
import shutil

from machine_fixtures import FOLDER
from tooling.definition_v2 import upgrade
from tooling.machines import machine_at

PORTS = ('probefloat', 'probekit25', 'probefxpage', 'probeplayer', 'probesample')


def port(directory, name):
    root = shutil.copytree(FOLDER / name, directory / name)
    manifest = root / 'machine.json'
    declaration = json.loads(manifest.read_text(encoding='utf-8'))
    declaration['sdk'] = '^2.0'
    if name == 'probefloat':
        declaration['experimental'] = ['romFloat']
    if name == 'probesample':
        del declaration['identity']
        declaration['base'] = 'drumSampler'
    manifest.write_text(json.dumps(declaration), encoding='utf-8')
    path = root / 'definition.json'
    definition = upgrade(json.loads(path.read_text(encoding='utf-8')))
    if name == 'probeplayer':
        definition['resources']['trackInstrument'] = 1
    if name == 'probesample':
        definition.update(id='secondsample', name='Second Sample')
    path.write_text(json.dumps(definition), encoding='utf-8')
    if name == 'probesample':
        path = root / 'sample.cpp'
        source = path.read_text(encoding='utf-8').replace('opxy::prepare_', 'opxy::PrepareStatus::prepare_')
        source = source.replace('namespace probesample', 'namespace secondsample')
        path.write_text(source, encoding='utf-8')
    else:
        path = root / 'display.cpp'
        source = path.read_text(encoding='utf-8')
        before, after = {
            'probefloat': ('Input', 'SynthScreenInput'),
            'probekit25': ('Input', 'KitScreenInput'),
            'probefxpage': ('AudioInput', 'EffectScreenInput'),
            'probeplayer': ('EncoderInput', 'PlayerScreenInput'),
        }[name]
        source = source.replace('opxy::draw::' + before, 'opxy::' + after)
        for i in range(4):
            source = source.replace(f'input.parameters[{i}]', f'input.position({i})')
        source = source.replace('input.reduced_motion', 'input.reducedMotion()').replace('input.elapsed', 'input.elapsed()')
        source = source.replace('input.audio_count', 'input.audio.words.size()').replace('input.audio_words', 'input.audio.words')
        source = source.replace('player::DrumInstrument', 'player::InstrumentKind::DrumInstrument')
        for paint in ('stroke', 'fill_and_stroke', 'rgba_fill'):
            source = source.replace(', ' + paint + ');', ', Paint::' + paint + ');')
        path.write_text(source, encoding='utf-8')
    return machine_at(root)
