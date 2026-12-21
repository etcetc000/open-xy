"""Small SDK-owned ports, assembled beside the unchanged legacy fixtures."""
import json
import shutil

from machine_fixtures import FOLDER
from tooling.definition_v2 import upgrade
from tooling.machines import machine_at

PORTS = ('probefloat', 'probekit25', 'probefxpage', 'probeplayer', 'probesample', 'probeaux')


def port(directory, name):
    if name == 'probeaux':
        return controller(directory)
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


def controller(directory):
    """Use an existing v2 screen with a silent voice and a typed Aux callback."""
    base = directory / 'aux-template'
    base.mkdir()
    root = port(base, 'probefloat').root.rename(directory / 'probeaux')
    panel = root / 'panel.svg.fragment'
    panel.write_text(panel.read_text(encoding='utf-8').replace('probefloat_', 'probeaux_'), encoding='utf-8')
    for path in (*root.glob('*.cpp'), *root.glob('*.h')):
        text = path.read_text(encoding='utf-8').replace('namespace probefloat', 'namespace probeaux')
        path.write_text(text, encoding='utf-8')
    manifest = root / 'machine.json'
    value = json.loads(manifest.read_bytes())
    value.update(kind='controller', description='Test fixture for an Aux controller.')
    manifest.write_text(json.dumps(value), encoding='utf-8')
    path = root / 'definition.json'
    definition = json.loads(path.read_bytes())
    definition.update(id='probeaux', name='Aux probe')
    definition['resources']['trackControl'] = dict(stateBytes=4, stateAlignment=4, unique=True, aux=['externalCv'], writes=['modulate'])
    path.write_text(json.dumps(definition), encoding='utf-8')
    (root / 'engine.cpp').write_text("""#include "core.h"
namespace probeaux {
inline void initialize(Voice&, Shared&, opxy::u32) {}
inline void start(Voice&, Shared&, opxy::u32) {}
inline void destroy(Voice&, Shared&, opxy::u32) {}
inline void render(Voice&, Shared&, opxy::u32, opxy::Output output, opxy::Parameters, opxy::Pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
}
}
""", encoding='utf-8')
    (root / 'control.cpp').write_text("""#include <opxy/track_control/TrackControl.hpp>
namespace probeaux {
struct ControlState { opxy::u32 ticks; };
void control_reset(ControlState& state) { state.ticks = 0; }
void control(ControlState& state, const opxy::track_control::Input& input, opxy::track_control::Overlay& overlay) {
    using namespace opxy::hardware;
    if (input.track().isAux() && !input.isMuted()) {
        const InstrumentTrack track{InstrumentTrack::Id::Track5};
        overlay.add(track, TrackParameter::FilterCutoff, input.value(track, TrackParameter::FilterCutoff));
        ++state.ticks;
    }
}
}
""", encoding='utf-8')
    return machine_at(root)
