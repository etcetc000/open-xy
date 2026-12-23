"""Open-XY adapters / sample."""
from pathlib import Path
from ..benchmark import append_callback
from ..definitions import STOCK_VOICES
from .common import Row, TEMPLATES, host_tables, level_values
from .registration import stock_labels


# Each optional sample service and the C entry points (prefix + suffix) its
# machine exports, in SampleMachines.hpp's SampleMachine order.
SAMPLE_SERVICES = (
    ('padSettings', (('_sample_defaults', 'opxy::PadSettings', ''),
                     ('_sample_assign', 'opxy::PadSettings', 'const opxy::SampleAssignment*'))),
    ('drumControls', (('_drum_control', 'void', 'opxy::PadSettings*, const opxy::DrumControl*'),
                      ('_drum_panel', 'void', 'opxy::PadSettings, const opxy::SampleRegion*, const opxy::i32*, opxy::DrumPanel*'))),
    ('sampleAnalysis', (('_analysis_words', 'opxy::u32', 'const opxy::SampleView*'),
                        ('_prepare_begin', 'opxy::u32', 'const opxy::SampleView*, opxy::u32*, opxy::u32'),
                        ('_prepare_step', 'opxy::u32', 'opxy::u32, opxy::u32*'),
                        ('_prepared', 'opxy::u32', 'opxy::SampleAnalysis*'))),
    ('sliceTiming', (('_slice_clock', 'void', 'const opxy::SampleSlice*, opxy::SampleSliceRate*'),)),
    ('sampleRefresh', (('_refresh', 'opxy::u32', 'const opxy::SampleAnalysis*, const opxy::SampleRefresh*, bool'),)),
)


def sample_callbacks(m):
    """The C entry points a sample machine exports for the services it declares."""
    resources = m.definition['resources']
    return [m.prefix + suffix for flag, entries in SAMPLE_SERVICES if resources.get(flag, 0) for suffix, *_ in entries]


def sample_refusal(prefix, stereo):
    """The inert voice object and refusal counter of a sample adapter below 256 voices."""
    source = (TEMPLATES / 'sample/sample_voice_refusal.cpp.in').read_text(encoding='utf-8')
    return source.replace('@PREFIX@', prefix).replace('@STEREO@', str(int(bool(stereo))))


def generate_sample_voice(directory, m, benchmark=False):
    from . import expand
    resources = m.definition['resources']
    values = dict(PREFIX=m.prefix, NAMESPACE=m.definition['id'], NAME=m.native_name,
                  LABELS=stock_labels(m), CAPACITY=resources['voiceCapacity'],
                  ANALYSIS=resources.get('sampleAnalysis', 0), STEREO=resources.get('stereoOutput', 0),
                  CHOKE=resources.get('chokeSameKey', 0), DRUM_KEYS=int(m.sample_page == 7),
                  PAD_SETTINGS=resources.get('padSettings', 0), DRUM_CONTROLS=resources.get('drumControls', 0),
                  # The drum page edits outer markers only; an engine with its own screen spans them.
                  OUTER_MARKERS=int(bool(resources.get('drumControls', 0)) or 'display' in resources),
                  REFRESH=resources.get('sampleRefresh', 0), SLICE_TIMING=resources.get('sliceTiming', 0))
    # Below stock's 256 a refused index gets a shared inert object, not null
    # (sample_voice_refusal.cpp.in); at 256 nothing is ever refused and the
    # adapter stays as it was.
    refusing = resources['voiceCapacity'] < STOCK_VOICES
    values['REFUSED'] = 'refused()' if refusing else 'nullptr'
    values['REFUSAL_DEFINITIONS'] = sample_refusal(m.prefix, values['STEREO']) if refusing else ''
    values.update(level_values(m))
    path = expand('sample_voice.cpp.in', values, Path(directory) / f'sample_voice_{m.prefix}.cpp')
    return append_callback(path, m) if benchmark else path


def sample_row(m):
    """A sample machine's row in the sample table (SampleMachines.hpp), or None for another kind."""
    if m.kind != 'sample':
        return None
    p, resources = m.prefix, m.definition['resources']
    declarations = [f'int {p}_ready() __asm__("{p}_ready");',
                    # The engine ID is an absolute symbol the linker supplies; the stock page is the machine's own.
                    f'extern const char {p}_engine_id[] __asm__("{p}_engine_id");']
    values = [p + '_engine_id', str(m.sample_page), p + '_ready']
    for flag, entries in SAMPLE_SERVICES:
        declared = bool(resources.get(flag, 0))
        if flag == 'sampleAnalysis':
            values.append(f'{resources.get(flag, 0)}u')
        for suffix, result, arguments in entries:
            if declared:
                declarations.append(f'{result} {p}{suffix}({arguments}) __asm__("{p}{suffix}");')
            values.append(p + suffix if declared else 'nullptr')
    return Row(tuple(declarations), '{' + ', '.join(values) + '}')


def generate_sample_callbacks(directory, machines):
    """For host checks: the sample table these machines' records build (sample_row)."""
    return host_tables(Path(directory) / 'sample_table.cpp', ('SampleMachines.hpp',),
                       [('opxy::platform::SampleMachine', 'sdk_sample_machines', 'sdk_sample_machine_count', sample_row)],
                       machines)
