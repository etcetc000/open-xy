"""Generate diagnostic workloads from the same collection as the firmware."""
from contextlib import contextmanager
from contextvars import ContextVar
from pathlib import Path
import re
import struct

from . import track_stage
from .cpu import control_defaults, sweep
from .definitions import shift_parameters
from .pipeline import ROOT
from .formats import require
from .machines import record_order

# The effect, sample and drum workloads time each block with interrupts masked (v2, v2
# and v3); their earlier IDs timed it with interrupts enabled (cpu_measurement.EARLIER).
METHODS = {'synth': ('opxy-synth-c8-v1', 5), 'effect': ('opxy-effect-callback-v2', 7),
           'sample': ('opxy-sample-callback-v2', 3), 'drum': ('opxy-drum-callback-v3', 3)}
# A sweep build's extra synth runs: the stock workload, one control at a time.
SWEEP = 'opxy-synth-c8-sweep-v1'
# A synth's track stage, after its synth runs: the stage callback alone on a state of its
# own (track_stage_voice.cpp.in), reported at the callback metric effects use.
STAGE, STAGE_METRIC = 'opxy-synth-stage-v1', 7
# A profiling build's mixed workload (BenchmarkMix.hpp), after every machine's runs: each
# of the build's first MIX_SYNTHS synths alone, then groups of each of MIX_SIZES, MIX_NOTES
# held notes per synth, their renders timed together per block. A report's whole goes to
# record MIX_METRIC, each member's share to MIX_FIRST_METRIC + its place in the group.
MIX = 'opxy-synth-mix-v1'
MIX_NOTES, MIX_PARTS, MIX_SYNTHS, MIX_METRIC, MIX_FIRST_METRIC = 2, 5, 24, 3, 10
MIX_SIZES = (3, 5)
# In a build with the on-chip loader (l2_loader) every group runs twice, its members loaded into L2 for each pass: with
# the loader's first-fit placement, then its cache-aware placement (L2Loader.hpp spread_place). Each such report also
# carries counts (BenchmarkMix.hpp count_at): the pass at MIX_PASS_METRIC (1, 2), the bytes the placement left free at
# MIX_PADDING_METRIC, its fallbacks to first fit at MIX_FALLBACK_METRIC, and per member its code location at
# MIX_WHERE_METRIC + place (MIX_WHERE) and its entry's place modulo 4 KiB plus one at MIX_PHASE_METRIC + place.
MIX_PLACEMENTS = ('first-fit', 'cache-aware')
MIX_PASS_METRIC, MIX_PADDING_METRIC, MIX_FALLBACK_METRIC, MIX_PHASE_METRIC, MIX_WHERE_METRIC = 0, 1, 2, 4, 15
MIX_WHERE = {1: 'L2', 2: 'DDR (no blob)', 3: 'DDR (did not fit)', 4: 'DDR (loader busy)', 5: 'DDR (not loaded)'}

STOCK = [('prism', 18), ('simple', 32), ('hardsync', 19), ('dissolve', 20),
         ('axis', 22), ('organ', 6), ('epiano', 7), ('wavetable', 31), ('chord', 13)]


def loaded(m):
    return getattr(m, 'loadable', False)


def benchmarked(machines, preload=False):
    """The machines with benchmark runs, in run order: every built-in one in the order of
    its records (by kind, then ID: machines.record_order), then, in a build that preloads
    them (--loadable-preload), each loaded synth in bytewise ID order, which the
    runtime gives the benchmark (benchmark.hpp sdk_benchmark_loaded)."""
    built = [m for m in record_order([m for m in machines if not loaded(m)]) if m.kind in METHODS]
    filed = sorted((m for m in machines if loaded(m) and m.kind == 'synth'), key=lambda m: m.loadable)
    return built + (filed if preload else [])


# A drum run's levels, in the order the workload plays them: every control of the voice.
DRUM_LEVELS = (64, 0, 127)


_PROBES = ContextVar('drum_probes', default=())


@contextmanager
def drum_probes(specs, machines, profiling):
    """Additional *fixed* stress cases for comparisons. The normal adaptive runs stay intact."""
    require(isinstance(specs, list) and len(specs) <= 16 and (not specs or profiling),
            'Use up to 16 drum probes with profiling on')
    probes = []
    for text in specs:
        require(isinstance(text, str) and re.fullmatch(r'[a-z][a-z0-9_]*:[0-9]{1,3}:(0|64|127)', text),
                'Expected --drum-probe kit:model:level (0, 64 or 127)')
        name, model, level = text.split(':')
        key = (name, int(model), int(level))
        require(key not in probes and any(m.id == name and m.kind == 'drum' and
                key[1] < m.definition['resources']['modelCount'] for m in machines),
                'Duplicate or unavailable drum probe: ' + text)
        probes.append(key)
    token = _PROBES.set(tuple(probes))
    try:
        yield
    finally:
        _PROBES.reset(token)


def probe_manifest():
    probes = [f'{kit}:{model}:{level}' for kit, model, level in _PROBES.get()]
    return {'drum_probes': probes} if probes else {}


def fixed_runs(m):
    return [(model, level) for kit, model, level in _PROBES.get() if kit == m.id]


def drum_cases(m):
    """A kit's runs in order, each a report: the kit's own keys at full polyphony; one
    voice of every model at each level; retriggers on one key (the same-key choke) with
    the heaviest of those; and full polyphony of it. Those play the kit as it starts, the
    track's M3 off; the last repeats full polyphony of the heaviest with M3 on, the
    ladder on every voice (benchmark_drum.cpp.in)."""
    count = m.definition['resources']['modelCount']
    voices = max(m.definition['resources']['voiceCapacity'], 2)
    runs = [dict(run='kit', voices=voices)]
    for model in range(count):
        for level in DRUM_LEVELS:
            runs.append(dict(run='voice', voices=1, model=model, level=level))
    runs += [dict(run='choke', voices=2), dict(run='ceiling', voices=voices), dict(run='filter', voices=voices)]
    for model, level in fixed_runs(m):
        for filtered in (False, True):
            runs.append(dict(run='fixed', voices=voices, model=model, level=level, filtered=filtered))
    return runs


def sweep_settings(m):
    """A synth's swept settings in run order, as (control, its label, Q31 value, the
    option's name for a list control, else None): each control through its positions
    (cpu.sweep, as the host estimate times them); the firmware runs each with the other
    controls at their defaults (cpu.control_defaults)."""
    result = []
    for control, p in enumerate(m.definition['parameters']):
        options = p['mapping']['labels'] if p['mapping']['kind'] == 'enum' else None
        result += [(control, p['label'], value, options[i] if options else None)
                   for i, value in enumerate(sweep(p))]
    return result


def mix_sizes(count):
    """The mixed workload's group sizes for `count` synths (BenchmarkMix.hpp sizes): each
    of MIX_SIZES, or `count` when it is fewer, ascending and distinct."""
    return list(dict.fromkeys(min(size, count) for size in MIX_SIZES))


def mix_groups(count):
    """The mixed workload's groups for `count` synths, in report order, each a tuple of
    places in record order (BenchmarkMix.hpp group): every synth alone, then for each size
    the next synths in record order, wrapping round to the first, until every synth has
    been in a group of that size. None below two synths."""
    if count < 2:
        return []
    groups = [(place,) for place in range(count)]
    for size in mix_sizes(count):
        groups += [tuple((index * size + k) % count for k in range(size)) for index in range(-(-count // size))]
    return groups


def mix_synths(machines, preload=False):
    """The synths the mixed workload plays, in run order (benchmarked: built in by record, then
    loaded ones with `preload`): the first MIX_SYNTHS."""
    return [m for m in benchmarked(machines, preload) if m.kind == 'synth'][:MIX_SYNTHS]


def mix_cases(machines, loader=False, preload=False):
    """The mixed workload's reports in order (mix_groups), each naming its members and
    the record each one's share is at; with the on-chip loader (`loader`), every group
    once per placement (MIX_PLACEMENTS), each pass in turn. A loaded member is marked."""
    synths = mix_synths(machines, preload)
    result = []
    for placement in (MIX_PLACEMENTS if loader else (None,)):
        for group in mix_groups(len(synths)):
            members = [synths[place] for place in group]
            name = ('mixed: ' if placement is None else f'mixed ({placement}): ') + '+'.join(m.id for m in members)
            result.append(dict(name=name, source='mix', kind='mix', benchmark=MIX, metric=MIX_METRIC, notes=MIX_NOTES,
                               **({'placement': placement} if placement else {}),
                               mix=[dict(name=m.id, metric=MIX_FIRST_METRIC + i, **({'loaded': True} if loaded(m) else {}))
                                    for i, m in enumerate(members)]))
    return result


def mix_unit(folder, loader=False, engine_records=None):
    """A profiling build's benchmark unit: Benchmark.cpp with its mixed workload
    (BenchmarkMix.hpp), which finds each synth's factory in stock's engine records; with
    the on-chip loader (`loader`), it loads each group into L2 (OPXY_BENCHMARK_L2)."""
    from .stock_tables import ENGINE_COUNT, ENGINE_RECORDS
    records = ENGINE_RECORDS if engine_records is None else engine_records
    path = Path(folder) / 'benchmark_mix.cpp'
    path.write_text('// Generated: the diagnostic runner with the mixed workload (tooling/benchmark.py mix_unit).\n'
                    f'#define OPXY_BENCHMARK_MIX 1\n#define OPXY_ENGINE_RECORDS {records:#x}\n'
                    f'#define OPXY_ENGINE_LIMIT {ENGINE_COUNT}\n' +
                    ('#define OPXY_BENCHMARK_L2 1\n' if loader else '') + '#include "Benchmark.cpp"\n',
                    encoding='utf-8', newline='\n')
    return path


def cases(machines, sweep=False, mix=False, loader=False, preload=False):
    """The reports a run sends, in order: stock's nine, then each machine's (benchmarked); in
    a sweep build a synth's swept settings follow its standard run, then one run with every
    control at the position that ran heaviest (combined_positions); a synth with a track
    stage then runs its stage. A loaded synth (with `preload`) has its standard run only,
    marked loaded: its file has no sweep. A build with the mixed workload (`mix`) ends with
    its reports (mix_cases; `loader`: the build has the on-chip loader)."""
    result = [dict(name=name, engine=engine, source='stock') for name, engine in STOCK]
    for m in benchmarked(machines, preload):
        case = dict(name=m.id, engine=m.identity.get('engine', m.identity.get('effect')), source='sdk',
                    kind=m.kind, benchmark=METHODS[m.kind][0], metric=METHODS[m.kind][1])
        if m.kind == 'drum':
            result += [dict(case, drum=run) for run in drum_cases(m)]
            continue
        if loaded(m):
            result.append(dict(case, loaded=True))
            continue
        result.append(case)
        swept = sweep_settings(m) if sweep and m.kind == 'synth' else []
        if swept:
            result += [dict(case, benchmark=SWEEP, setting=dict(control=control, label=label, value=value,
                                                                **({'option': option} if option else {})))
                       for control, label, value, option in swept]
            result.append(dict(case, benchmark=SWEEP, combined=True))
        if track_stage.track_stage(m) is not None:
            result.append(dict(case, benchmark=STAGE, metric=STAGE_METRIC, stage=True))
    return result + (mix_cases(machines, loader, preload) if mix else [])


def position(setting):
    """A swept setting as people read it: the control's label and its position, or the
    option's name for a list control."""
    if setting.get('option'):
        return f"{setting['label']} {setting['option']}"
    return f"{setting['label']} {100 * setting['value'] / 0x7fffffff:.1f}%"


def combined_label(positions):
    """The combined run as people read it: the positions its capture's reports point to."""
    return 'combined (as read from the reports): ' + ', '.join(map(position, positions))


def drum_label(run):
    """A drum run as people read it."""
    if run['run'] == 'fixed':
        return (f"model {run['model']} at {run['level']}, {run['voices']} voices" +
                (', M3 on (ladder)' if run['filtered'] else ''))
    if run['run'] == 'voice':
        return f"model {run['model']} at {run['level']}"
    return {'kit': f"the kit's keys, {run['voices']} voices", 'choke': 'same-key retriggers, the heaviest model',
            'ceiling': f"the heaviest model, {run['voices']} voices",
            'filter': f"the heaviest model, {run['voices']} voices, M3 on (ladder)"}[run['run']]


def case_label(case):
    """What a case ran, as people read it: a swept setting, the combined run, a synth's
    midpoint run, a callback's defaults or a mixed workload's group."""
    if case.get('kind') == 'mix':
        return mix_label(case)
    if case.get('drum'):
        return drum_label(case['drum'])
    if case.get('setting'):
        return position(case['setting'])
    if case.get('combined'):
        return 'combined'
    if case.get('stage'):
        return 'track stage'
    return 'midpoint (stock)' if case.get('kind', 'synth') == 'synth' else 'defaults'


def mix_label(case):
    """A mixed workload's group as people read it."""
    if len(case['mix']) == 1:
        return f"1 synth alone, {case['notes']} notes"
    return f"{len(case['mix'])} synths together, {case['notes']} notes each"


def mix_stages(case):
    """A mixed workload report's records as people read them: {metric: label}, the
    whole and each member's share."""
    return {case['metric']: 'total', **{p['metric']: p['name'] for p in case['mix']}}


def mix_results(decoded):
    """The mixed workload's reports among decoded ones (decode), as results.json lists
    them: each group's members, its whole block's mean and worst block, and each member's
    share of them beside that member's own alone in the same harness, when it ran.
    A report whose run could not be measured (a member not registered now, or silence)
    has no figures."""
    def figures(metric):
        return dict(mean_budget_percent=round(metric['average_budget_percent'], 6),
                    worst_block_budget_percent=round(metric['maximum_budget_percent'], 6),
                    worst_block_clipped=metric['maximum_clipped'])
    groups, alone = [], {}
    for item in decoded:
        case = item['machine']
        if case.get('kind') != 'mix':
            continue
        metrics = item['metrics']
        measured = not item['insufficient_voice_activity'] and metrics[case['metric']]['encoded_average'] > 0
        group = dict(name=case['name'], benchmark=case['benchmark'], notes=case['notes'],
                     members=[p['name'] for p in case['mix']], measured=measured,
                     **({'placement': case['placement']} if 'placement' in case else {}))
        if measured:
            group['total'] = figures(metrics[case['metric']])
            group['shares'] = {p['name']: figures(metrics[p['metric']]) for p in case['mix']}
            if 'placement' in case:
                # The loader's counts (BenchmarkMix.hpp count_at): each its record's encoded maximum.
                def count(metric):
                    return metrics[metric]['encoded_maximum']
                require(count(MIX_PASS_METRIC) == MIX_PLACEMENTS.index(case['placement']) + 1,
                        'A mixed report\'s pass differs from this build\'s order; refusing attribution')
                group['padding_bytes'] = count(MIX_PADDING_METRIC)
                group['fallbacks'] = count(MIX_FALLBACK_METRIC)
                group['code'] = {p['name']: dict(where=MIX_WHERE.get(count(MIX_WHERE_METRIC + i), 'unknown'),
                                                 **({'entry_phase': count(MIX_PHASE_METRIC + i) - 1}
                                                    if count(MIX_PHASE_METRIC + i) else {}))
                                 for i, p in enumerate(case['mix'])}
            if len(case['mix']) == 1:
                alone[(case.get('placement'), case['mix'][0]['name'])] = group['shares'][case['mix'][0]['name']]
        groups.append(group)
    for group in groups:
        if group['measured'] and len(group['members']) > 1:
            group['alone'] = {name: alone[(group.get('placement'), name)] for name in group['members']
                              if (group.get('placement'), name) in alone}
            # How much more each member's renders cost in the group than alone: the
            # caches, and anything else the members share, as the group runs them.
            group['change_percent'] = {
                name: round(100 * (share['mean_budget_percent'] / group['alone'][name]['mean_budget_percent'] - 1), 3)
                for name, share in group['shares'].items() if group['alone'].get(name, {}).get('mean_budget_percent')}
    # A cache-aware group's whole block against the same members placed first fit.
    first = {tuple(g['members']): g['total'] for g in groups if g['measured'] and g.get('placement') == MIX_PLACEMENTS[0]}
    for group in groups:
        base = first.get(tuple(group['members']))
        if group['measured'] and group.get('placement') == MIX_PLACEMENTS[1] and base and base['mean_budget_percent']:
            group['versus_first_fit_percent'] = round(
                100 * (group['total']['mean_budget_percent'] / base['mean_budget_percent'] - 1), 3)
    return groups


def mix_lines(groups):
    """results.md's section for the mixed workload (mix_results), or none."""
    if not groups:
        return []
    lines = ['', '## Synths together (' + groups[0]['benchmark'] + ')', '',
             'Each group renders its synths\' notes in the same blocks; each member\'s share is its own '
             'renders. "Alone" is that synth in the same harness on its own; the change is the share against it.',
             '', '| Group | Member | Mean block budget | Worst observed block | Alone (mean) | Change |',
             '| --- | --- | ---: | ---: | ---: | ---: |']
    def worst(f):
        return '>=100% (clipped)' if f['worst_block_clipped'] else f"{f['worst_block_budget_percent']:.3f}%"
    for group in groups:
        if not group['measured']:
            lines.append(f"| {group['name']} | (not measured: a member was not registered, rendered silence, or its code was not loaded) | | | | |")
            continue
        total = group['total']
        versus = group.get('versus_first_fit_percent')
        lines.append(f"| {group['name']} | **total** | {total['mean_budget_percent']:.3f}% | {worst(total)} | | " +
                     (f'{versus:+.1f}% vs first fit |' if versus is not None else '|'))
        if len(group['members']) == 1:
            continue
        for name in group['members']:
            share, alone = group['shares'][name], group.get('alone', {}).get(name)
            change = group.get('change_percent', {}).get(name)
            lines.append(f"| | {name} | {share['mean_budget_percent']:.3f}% | {worst(share)} | " +
                         (f"{alone['mean_budget_percent']:.3f}% | " if alone else '| ') +
                         (f'{change:+.1f}% |' if change is not None else '|'))
    placed = [g for g in groups if g['measured'] and 'code' in g]
    if placed:
        lines += ['', 'Where each group\'s code ran (the on-chip loader): each member\'s code, and its entry\'s place '
                  'modulo 4 KiB (its instruction-cache sets); the bytes the placement left free; its fallbacks to '
                  'first fit.', '', '| Group | Code | Padding | Fallbacks |', '| --- | --- | ---: | ---: |']
        for g in placed:
            code = ', '.join(f"{name} {c['where']}" + (f" @{c['entry_phase']}" if 'entry_phase' in c else '')
                             for name, c in g['code'].items())
            lines.append(f"| {g['name']} | {code} | {g['padding_bytes']} | {g['fallbacks']} |")
    return lines


def case_key(case):
    """A case's name across builds and captures: a stock engine's, or an SDK machine's
    with what it ran, the control's index keeping equal labels apart."""
    if case.get('source') != 'sdk':
        return case['name']
    control = f" #{case['setting']['control']}" if case.get('setting') else ''
    return f"{case['name']}{control} {case_label(case)}"


# A role's log line for a placed part (LoadGui.hpp load): its slot, ID and address.
LOAD_LINE = re.compile(r'^gui slot \d+ ([a-z][a-z0-9_]*) engine=.* audio-at=([0-9a-f]{8}) ', re.M)


def loaded_addresses(log):
    """{machine ID: [address, ...]} from the GUI role's log (open-xy/logs/gui.log), where the
    benchmark runs and a preloading build places every loaded audio part (its `gui slot` line's
    audio-at=), each distinct address in the order its parts were placed."""
    found = {}
    for id, at in LOAD_LINE.findall(log):
        if '0x' + at not in found.setdefault(id, []):
            found[id].append('0x' + at)
    return found


def placement_lines(report, log=None):
    """How each benchmarked machine was placed, as people read it: from the compile
    report's benchmark_placement and, given the GUI role's log, a loaded part's address."""
    addresses = loaded_addresses(log) if log else {}
    lines = []
    for id, placed in report.get('benchmark_placement', {}).items():
        if placed['placement'] == 'loaded':
            at = addresses.get(id)
            slot = placed['slot'] if 'slot' in placed else placed['line'] - 1  # Older compile reports used one-based lines.
            lines.append(f"{id}: loaded, slot {slot}, {placed['used_bytes']} bytes placed, "
                         + (f"at {', '.join(at)}" if at else "at the address in its GUI loader log"))
        else:
            entries = [f"{e} at {placed[e]['address']} ({placed[e]['bytes']} bytes)" for e in ('factory', 'render')
                       if e in placed]
            lines.append(f"{id}: built in" + (', ' + ', '.join(entries) if entries else ''))
    return lines


def combined_positions(results):
    """The positions a machine's combined run used, from that capture's swept results
    ((setting, encoded average) in run order): each control's heaviest, the first of
    equal ones, as the firmware picks them from its cycles per block. Encoded averages
    round those, so on a near tie the firmware may have picked a neighbour."""
    chosen = {}
    for setting, average in results:
        control = setting['control']
        if control not in chosen or average > chosen[control][1]:
            chosen[control] = (setting, average)
    return [chosen[control][0] for control in sorted(chosen)]


def runs(m, sweep=False):
    """A machine's diagnostic runs, as its record (tooling/records.py) lists them for
    Benchmark.cpp: the declarations they need, a row per run (Benchmark.hpp Run), and in a
    sweep build a synth's swept settings (Setting) and its controls' defaults beside them
    (else no settings and None). None for a machine without runs (a player)."""
    if m.kind not in METHODS:
        return None
    declarations, rows, settings, defaults = [], [], [], None
    swept = sweep_settings(m) if sweep and m.kind == 'synth' else []
    if swept:
        # A row per setting holds only its control and value, for the record's first run.
        defaults = control_defaults(m.definition['parameters'])
        settings = ['{%d, %d}' % (control, value) for control, _label, value, _option in swept]
    p = m.prefix
    id_symbol = p + ('_fx_id' if m.kind == 'effect' else '_engine_id')
    declarations += [f'int {p}_ready() __asm__("{p}_ready");',
                     f'extern const char {id_symbol}[] __asm__("{id_symbol}");']
    callback = 'nullptr'
    if m.kind == 'drum':
        # A drum kit has a row per run.
        callback = p + '_benchmark'
        declarations.append(f'opxy::benchmark::Stats {callback}(opxy::u32) __asm__("{callback}");')
        rows += [f'{{"{m.id}", {id_symbol}, {p}_ready, nullptr, {METHODS[m.kind][1]}, {callback}, {run}}}'
                 for run in range(len(drum_cases(m)))]
        return declarations, rows, settings, defaults
    if m.kind != 'synth':
        callback = p + '_benchmark'
        declarations.append(f'opxy::benchmark::Stats {callback}() __asm__("{callback}");')
    rows.append(f'{{"{m.id}", {id_symbol}, {p}_ready, {callback}, {METHODS[m.kind][1]}, nullptr, 0}}')
    if m.kind == 'synth' and track_stage.track_stage(m) is not None:
        stage = track_stage.benchmark_symbol(m)
        declarations.append(f'opxy::benchmark::Stats {stage}() __asm__("{stage}");')
        rows.append(f'{{"{m.id}", {id_symbol}, {p}_ready, {stage}, {STAGE_METRIC}, nullptr, 0}}')
    return declarations, rows, settings, defaults


def decode(capture, expected):
    """Attribute only a complete ordered run; packets carry no machine identity."""
    frames = [f for f in capture['frames'] if f['command'] == 0x94]
    require(capture['complete'] and not capture['errors'], 'Incomplete or corrupt capture')
    require(len(frames) == len(expected), 'Report count differs from this build; refusing machine attribution')
    require(all(f['route'] == 0x12 and len(bytes.fromhex(f['payload_hex'])) == 120 for f in frames),
            'Unexpected report endpoint or size')
    scale = struct.unpack('<f', bytes.fromhex('1844e73d'))[0]
    result = []
    for case, frame in zip(expected, frames):
        payload = bytes.fromhex(frame['payload_hex'])
        metrics = []
        for index in range(20):
            maximum, average, accumulated = struct.unpack_from('>HHH', payload, index * 6)
            metrics.append(dict(index=index, encoded_maximum=maximum, encoded_average=average,
                                encoded_accumulated=accumulated, maximum_clipped=maximum == 65535,
                                maximum_budget_percent=100 * maximum / 65535,
                                average_budget_percent=100 * average / 65535,
                                approximate_average_cycles=average / scale))
        result.append(dict(machine=case, metrics=metrics,
                           insufficient_voice_activity=metrics[case.get('metric', 3)]['encoded_accumulated'] < 10))
    return result


# Where an effect run's buffer was (Benchmark.cpp data_status): each its record's encoded maximum.
DATA_STATUS_METRIC, DATA_KB_METRIC, DATA_PHASE_METRIC = 19, 18, 17
DATA_WHERE = {1: 'on-chip L2', 3: 'DDR (did not fit)', 6: 'DDR (spare L2 refused on this board)', 7: 'DDR (no free region)'}


def data_status(item):
    """A decoded effect report's l2_data figures, or None (a build without it, or an effect without a buffer):
    where its buffer was, its address and its data-cache line phase (modulo 8 KB)."""
    case, metrics = item['machine'], item['metrics']
    if case.get('kind') != 'effect':
        return None
    status = metrics[DATA_STATUS_METRIC]['encoded_maximum']
    if not status:
        return None
    kb, phase = metrics[DATA_KB_METRIC]['encoded_maximum'], metrics[DATA_PHASE_METRIC]['encoded_maximum']
    out = dict(where=DATA_WHERE.get(status, f'unknown ({status})'))
    if kb:
        out['address_kb'] = 0x08040000 // 1024 + kb - 1
        out['address'] = f'{0x08040000 + (kb - 1) * 1024:#010x} (to the KB)'
    if phase:
        out['line_phase'] = (phase - 1) * 32
    return out


def append_callback(path, m):
    """Compile the diagnostic beside the real callback, without duplicating author code."""
    resources = m.definition['resources']
    if m.kind == 'drum':
        source = (ROOT / 'sdk/platform/opxy-1.2.1/benchmark/benchmark_drum.cpp.in').read_text(encoding='utf-8')
        source = (source.replace('@PREFIX@', m.prefix).replace('@NAMESPACE@', m.definition['id'])
                  .replace('@CAPACITY@', str(resources['voiceCapacity']))
                  .replace('@MODEL_COUNT@', str(resources['modelCount'])))
        extra = []
        for index, (model, level) in enumerate(fixed_runs(m)):
            first = 4 + index * 2
            extra.append(f'    if (run == single + {first} || run == single + {first + 1}) {{ '
                         f'model = {model}; level = {DRUM_LEVELS.index(level)}; filtered = run == single + {first + 1}; }}')
        source = source.replace('@FIXED_RUNS@', '\n'.join(extra))
        with Path(path).open('a', encoding='utf-8', newline='\n') as output:
            output.write(source)
        return path
    values = dict(PREFIX=m.prefix, NAMESPACE=m.id, DEFAULTS=', '.join(map(str, control_defaults(m.definition['parameters']))))
    if m.kind == 'effect':
        size = resources.get('bufferBytes', 0)
        # Words 8..11: a shift row starts on each list's first choice, at its bucket's
        # middle (shift_row::midpoint), as a new project plays it.
        row = [0x7fffffff // len(p['mapping']['labels']) // 2 for p in shift_parameters(m.definition)]
        values['DEFAULTS'] += ', ' + ', '.join(map(str, row + [0] * (4 - len(row))))
        values.update(BUFFER_BYTES=str(size)+'u', BUFFER=f'Buffer{{static_cast<i32*>(memory.data), {size//4}u}}, ' if size else '',
                      TRANSPORT='time, ' if resources.get('transport') else '',
                      AUDIO_STORAGE='', AUDIO_ARGUMENT='')
        # An effect with audio snapshots publishes into scratch words, as on send 0
        # (track 14), that no screen reads, so its publishing is timed.
        display = resources.get('display', {})
        if display.get('audioWords'):
            words, reset = display['audioWords'], display.get('audioReset')
            values.update(AUDIO_STORAGE=f'    volatile u32 audio_words[{words}] = {{}}, audio_handshake[3] = {{}};\n',
                          AUDIO_ARGUMENT=f', AudioContext(14, audio_words, {words}, ' +
                                         ('audio_handshake, audio_handshake + 1, audio_handshake + 2' if reset else
                                          'nullptr, nullptr, nullptr') + ', block, true)')
    else:
        values.update(CHANNELS=2 if resources.get('stereoOutput') else 1, PREPARE='', SETTINGS='')
        if resources.get('padSettings'):
            values['SETTINGS'] = f"""    settings = {m.prefix}_sample_defaults();
    const char filename[] = \"cpu-120bpm.wav\";
    const SampleAssignment assignment{{filename, sizeof(filename)-1, sample_frames, 44100, 1200, false, settings, false}};
    // Reuse the adapter entry outside timing. An indirect setup call keeps GCC
    // from outlining a second copy of the author's inline helper into COMDAT.
    PadSettings (*volatile assign)(const SampleAssignment*) = &{m.prefix}_sample_assign;
    settings = assign(&assignment);"""
        if resources.get('sampleAnalysis'):
            values['PREPARE'] = f"""    const u32 words = {m.prefix}_analysis_words(&sample, {resources['sampleAnalysis']//4}u);
    if (!words || words > {resources['sampleAnalysis']//4}u || words > 1048576u) return stats;
    Memory analysis_memory(words * 4u);
    if (!analysis_memory.data) return stats;
    static {m.id}::Preparation preparation;
    preparation = {m.id}::Preparation();
    if (!{m.id}::prepare_begin(preparation, sample, static_cast<u32*>(analysis_memory.data), words)) return stats;
    PrepareStatus status = PrepareStatus::prepare_running;
    u32 cursor = 0;
    for (u32 pass = 0; pass < 4096 && status == PrepareStatus::prepare_running; ++pass)
        status = {m.id}::prepare_step(preparation, 1024, cursor);
    SampleAnalysis completed{{}};
    if (status != PrepareStatus::prepare_done || !{m.id}::prepared(preparation, completed)) return stats;
    if (completed.words != analysis_memory.data || completed.word_count > words ||
        completed.sample.data != data || completed.sample.frames != sample_frames) return stats;
    analysis = &completed;"""
    source = (ROOT / f'sdk/platform/opxy-1.2.1/benchmark/benchmark_{m.kind}.cpp.in').read_text()
    for key, value in values.items():
        source = source.replace('@' + key + '@', str(value))
    require('@' not in source, 'Unexpanded diagnostic callback')
    path.write_text(path.read_text() + source, newline='\n')
    return path
