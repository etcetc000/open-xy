"""Generate the SDK fixed-point microbenchmarks or read a completed SDK sweep. Never accesses a device."""
import argparse
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from tooling.benchmark import decode  # noqa: E402
from tooling.formats import require  # noqa: E402
from tooling.profile_report import package_data  # noqa: E402

# Each render feeds the result back into the next input. The reference keeps the same
# phase increment, output store and state update, without a utility call.
CASES = {
    'costref': ('', 'word'),
    'costxor': ('opxy::dsp::XorShift32 xs{word};', 'xs.nextU32()'),
    'costlcg': ('opxy::dsp::Lcg32 lcg{word};', 'lcg.nextU32()'),
    'costwhite': ('opxy::dsp::WhiteNoise white{{word}};', 'white.nextQ31()'),
    'costsine': ('', 'opxy::math::sinQ31(word)'),
    'costsmall': ('', 'opxy::math::sinQ15(word)'),
    'costpara': ('', 'opxy::math::sinParabolicQ31(word)'),
    'costcurve': ('', 'opxy::math::sinParabolicQ15(word)'),
    'costexp': ('', 'opxy::math::exp2Q16(static_cast<opxy::i32>(word >> 12) - 524288)'),
}


def generate(out):
    base = HERE / 'fixtures/machines/probesynth'
    out.mkdir(parents=True)
    for name, (setup, expression) in CASES.items():
        folder = out / name
        folder.mkdir()
        machine = json.loads((base / 'machine.json').read_bytes())
        del machine['identity']
        machine['sdk'] = '1.5'
        definition = json.loads((base / 'definition.json').read_bytes())
        definition.update(id=name, name=name.capitalize())
        for file, data in (('machine.json', machine), ('definition.json', definition)):
            (folder / file).write_bytes(json.dumps(data).encode())
        for file in ('core.h', 'display.h', 'display.cpp', 'panel.svg.fragment'):
            (folder / file).write_bytes((base / file).read_bytes().replace(b'probesynth', name.encode()))
        original = (base / 'engine.cpp').read_text(encoding='utf-8').replace('probesynth', name)
        body = '#include <opxy/math/Oscillator.hpp>\n#include <opxy/math/Exp.hpp>\n#include <opxy/dsp/Noise.hpp>\n'
        body += original[:original.index('    const opxy::i32 half')]
        body += '''    opxy::u32 state = voice.phase + parameters[0] + 1u;
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        const opxy::u32 word = state + pitch[i];
'''
        if setup:
            body += '        ' + setup + '\n'
        body += '        state = static_cast<opxy::u32>(' + expression + ');\n'
        body += '''        output[i] = static_cast<opxy::i32>(state & 65535u) - 32768;
    }
    voice.phase = state;
}
}
'''
        (folder / 'engine.cpp').write_bytes(body.encode())
    manifest = dict(schema=1, machines=[dict(path=name) for name in CASES], extensions=[])
    (out / 'collection.json').write_bytes(json.dumps(manifest, indent=2).encode())


def read_costs(package, capture):
    _, report, identity = package_data(package)
    cases = report['benchmark_cases']
    data = json.loads(capture.read_bytes())
    require(data.get('complete') and not data.get('errors'), 'Expected a complete, error-free sweep')
    require(data.get('mode') == 'benchmark' and data.get('package') == identity and
            data.get('expected_cases') == cases, 'Expected a sweep of this exact package')
    per_sample = {}
    for item in decode(data, cases):
        case = item['machine']
        if case.get('kind') != 'mix' or len(case['mix']) != 1:
            continue
        name = case['mix'][0]['name']
        if name not in CASES:
            continue
        metric = item['metrics'][case['metric']]
        require(not item['insufficient_voice_activity'] and not metric['maximum_clipped'] and
                0 < metric['encoded_average'] < 65535, 'Invalid probe timing for ' + name)
        require(name not in per_sample and case['notes'] == 2, 'Use one standard mixed workload')
        per_sample[name] = metric['approximate_average_cycles'] / (case['notes'] * 64)
    require(per_sample.keys() == CASES.keys(), 'Missing probes. Include the mixed workload')
    return {name: cost - per_sample['costref'] for name, cost in per_sample.items()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--generate', type=Path, metavar='NEW_FOLDER')
    mode.add_argument('--read', type=Path, nargs=2, metavar=('PACKAGE', 'CAPTURE'))
    args = parser.parse_args()
    if args.generate:
        generate(args.generate)
    else:
        for key, value in read_costs(*args.read).items():
            print(f'{key:12} {value:6.2f} incremental cycles per sample')
