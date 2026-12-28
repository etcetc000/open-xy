"""Offline aggregation of complete hardware runs, bound to a clean machine revision."""
import json
from pathlib import Path
import statistics

from .benchmark import case_label, combined_label, combined_positions, decode, drum_label, position
from .cpu_measurement import BENCHMARKS, RECOMMENDED_PERCENT, above_recommended, track_cost, validate
from .formats import require, sha


def measured_peak(metric, case):
    """Keep the worst block, never a median of peaks or a clipped lower bound."""
    label = case_label(case)
    require(not metric['maximum_clipped'],
            f'Clipped peak ({label}): at least 100% of the block budget; no exact peak can be published. '
            'Make that path lighter and remeasure (docs/profiling.md)')
    require(metric['encoded_maximum'] >= metric['encoded_average'],
            f'Invalid peak below the average ({label}); collect the run again')
    require(metric['encoded_average'] > 0 or metric['encoded_maximum'] == 0,
            f'Peak without a measurable average ({label}); cannot treat this run as silent')
    return metric['maximum_budget_percent']


def package_data(package, source_sdk=None):
    package = Path(package)
    if (package / 'collection.json').is_file():
        from .collection_profile import run
        result = run('inspect', source_sdk, package)
        return result['manifest'], result['report'], result['identity']
    manifest_bytes = (package / 'manifest.json').read_bytes()
    manifest = json.loads(manifest_bytes)
    require(manifest.get('profiling') is True, 'Benchmark requires a profiling-enabled package')
    report_bytes = (package / 'analysis/compile-report.json').read_bytes()
    require(sha(report_bytes) == manifest['files']['analysis/compile-report.json'], 'Compile report hash mismatch')
    require(sha((package / 'candidate/os.ldr').read_bytes()) == manifest['files']['candidate/os.ldr'],
            'Firmware hash mismatch')
    report = json.loads(report_bytes)
    require(report.get('profiling') is True and report.get('benchmark_cases'), 'Missing enabled diagnostic runner')
    identity = dict(manifest_sha256=sha(manifest_bytes), compile_report_sha256=sha(report_bytes),
                    firmware_sha256=manifest['files']['candidate/os.ldr'])
    return manifest, report, identity


def aggregate(captures, expected, identity, name, commit, url):
    """The machine's record from complete runs: each of its runs' median across captures;
    a synth's record is its heaviest run, with the midpoint run, the combined run and
    the heaviest swept setting beside it. Returns the record, the published run's
    per-capture values, the machine's standard case, every run's (case, median, peak), the
    positions each capture's combined run used and the swept settings left out as
    silent. A synth with a track stage adds its stage run's median and worst block."""
    # One capture is enough (docs/profiling.md); more publish their median.
    require(1 <= len(captures) <= 100, 'Collect 1 to 100 independent runs')
    seen, collectors = set(), set()
    own = [c for c in expected if c['name'] == name and c['source'] == 'sdk']
    require(own and 'benchmark' in own[0], 'Machine is not in this diagnostic package')
    case = own[0]
    require(not case.get('loaded'), f'{name} was loaded from its file in this build: its run compares placements '
            '(tools/cpu_compare.py), it is not a catalog record; measure a build with it built in')
    if case['kind'] == 'drum':
        return aggregate_drum(captures, expected, identity, name, commit, url, own)
    # The stage run is the stage's alone: kept out of the voice runs, published beside them.
    stage = next((c for c in own if c.get('stage')), None)
    own = [c for c in own if not c.get('stage')]
    stage_values, stage_peaks = [], []
    swept = own[1:]
    require(case['kind'] != 'synth' or swept,
            'A synth record is a control sweep: rebuild the package with --sweep on (the default with profiling); '
            'a synth with no controls has nothing to sweep, so ask a catalog maintainer')
    settings = [index for index, c in enumerate(own) if 'setting' in c]
    combined = next((index for index, c in enumerate(own) if c.get('combined')), None)
    require(not swept or (settings and combined is not None), 'Incomplete control sweep in this package')
    values = {index: [] for index in range(len(own))}
    peaks = {index: [] for index in values}
    combinations = []
    for capture in captures:
        fingerprint = sha(json.dumps(capture, sort_keys=True).encode())
        require(fingerprint not in seen, 'Do not reuse a capture as another run')
        seen.add(fingerprint)
        require(capture.get('mode') == 'benchmark' and capture.get('package') == identity and
                capture.get('expected_cases') == expected, 'Capture belongs to a different build or workload')
        collectors.add(capture.get('collector_sha256'))
        decoded = decode(capture, expected)
        results = [r for r in decoded if r['machine'] in own]
        if stage is not None:
            result = next(r for r in decoded if r['machine'] == stage)
            metric = result['metrics'][stage['metric']]
            require(metric['encoded_average'] < 65535,
                    f'{name} saturated the block budget (track stage): it is above the whole budget there, '
                    'so no CPU number can be published; make that path lighter')
            require(metric['encoded_average'] > 0 and not result['insufficient_voice_activity'],
                    'Inactive or failed track stage run; do not publish a CPU number')
            stage_peaks.append(measured_peak(metric, stage))
            stage_values.append(metric['average_budget_percent'])
        for index, result in enumerate(results):
            metric = result['metrics'][case['metric']]
            require(metric['encoded_average'] < 65535,
                    f"{name} saturated the block budget ({case_label(own[index])}): it is above the whole "
                    'budget there, so no CPU number can be published; make that path lighter')
            peaks[index].append(measured_peak(metric, own[index]))
            # The standard and combined runs must sound. A swept setting may silence the voice
            # (a level at 0): with nothing timed it is left out, not refused; one whose note
            # merely ended early still timed its blocks, and its cost counts.
            if index in settings:
                active = metric['encoded_average'] > 0
            else:
                active = not result['insufficient_voice_activity'] and metric['encoded_average'] > 0
                require(active, 'Inactive or failed workload; do not publish a CPU number')
            values[index].append(metric['average_budget_percent'] if active else None)
        if swept:
            combinations.append(combined_positions(
                [(own[index]['setting'], results[index]['metrics'][case['metric']]['encoded_average'])
                 for index in settings]))
    require(len(collectors) == 1 and None not in collectors, 'Use the same collector for all runs')
    # A swept setting is left out as silent only when two or more captures agree it is: a
    # failed run reads silent too, and one capture cannot tell the two apart.
    silent = [own[index] for index, runs in values.items() if None in runs]
    require(all(set(runs) == {None} for runs in values.values() if None in runs),
            'A swept setting sounded in some runs but not others; collect the runs again')
    require(not silent or len(captures) >= 2,
            'Silent in this capture: ' + ', '.join(case_label(c) for c in silent) +
            '. Collect a second capture to confirm each silences the voice (a level at 0); '
            'a failed run reads silent too')
    medians = {index: round(statistics.median(runs), 6) for index, runs in values.items() if None not in runs}
    require(not swept or any(index in medians for index in settings), 'Every swept setting was silent')
    heaviest = max(medians, key=lambda index: (medians[index], -index))
    maxima = {index: round(max(runs), 6) for index, runs in peaks.items()}
    measurement = dict(benchmark=BENCHMARKS[case['kind']] if swept else case['benchmark'], commit=commit,
                       firmware_sha256=identity['firmware_sha256'], runs=len(captures),
                       block_percent=medians[heaviest], peak_percent=max(maxima.values()))
    if swept:
        worst = max((index for index in settings if index in medians), key=lambda index: (medians[index], -index))
        measurement.update(midpoint_percent=medians[0], combined_percent=medians[combined],
                           worst_setting=own[worst]['setting'])
    if stage is not None:
        measurement.update(stage_percent=round(statistics.median(stage_values), 6),
                           stage_peak_percent=round(max(stage_peaks), 6))
    if url is not None:
        measurement['report'] = url
    if 'collection_sha256' in identity:
        measurement['collection_sha256'] = identity['collection_sha256']
    validate(measurement, case['kind'], commit, legacy=False)
    return (measurement, values[heaviest], case, [(own[index], medians.get(index), maxima[index]) for index in values],
            combinations, silent)


def aggregate_drum(captures, expected, identity, name, commit, url, own):
    """A kit's record: each run's median across captures; its heaviest single voice is
    block_percent, whatever a level does to its sound (the workload always reports those),
    and the worst block of the single-voice runs alone is voice_peak_percent. Those runs
    play the kit with M3 off; the filter run (M3 on, the ladder on every voice) is
    filter_percent and filter_peak_percent, and peak_percent leaves it out."""
    case = own[0]
    seen, collectors = set(), set()
    values = {index: [] for index in range(len(own))}
    peaks = {index: [] for index in values}
    for capture in captures:
        fingerprint = sha(json.dumps(capture, sort_keys=True).encode())
        require(fingerprint not in seen, 'Do not reuse a capture as another run')
        seen.add(fingerprint)
        require(capture.get('mode') == 'benchmark' and capture.get('package') == identity and
                capture.get('expected_cases') == expected, 'Capture belongs to a different build or workload')
        collectors.add(capture.get('collector_sha256'))
        results = [r for r in decode(capture, expected) if r['machine'] in own]
        for index, result in enumerate(results):
            metric = result['metrics'][case['metric']]
            require(metric['encoded_average'] < 65535,
                    f"{name} saturated the block budget ({case_label(own[index])}): it is above the whole budget "
                    'there, so no CPU number can be published; make that path lighter or lower voiceCapacity')
            require(metric['encoded_average'] > 0 and not result['insufficient_voice_activity'],
                    f'Inactive or failed workload ({case_label(own[index])}); do not publish a CPU number')
            peaks[index].append(measured_peak(metric, own[index]))
            values[index].append(metric['average_budget_percent'])
    require(len(collectors) == 1 and None not in collectors, 'Use the same collector for all runs')
    medians = {index: round(statistics.median(runs), 6) for index, runs in values.items()}
    maxima = {index: round(max(runs), 6) for index, runs in peaks.items()}
    of = lambda kind: [index for index, c in enumerate(own) if c['drum']['run'] == kind]
    voices, filtered = of('voice'), of('filter')
    # Fixed probes are optional comparisons. Validate and list them without
    # changing the standard catalog workload or mixing in M3-on peaks.
    diagnostic = set(of('fixed'))
    worst = max(voices, key=lambda index: (medians[index], -index))
    measurement = dict(benchmark=case['benchmark'], commit=commit, firmware_sha256=identity['firmware_sha256'],
                       runs=len(captures), block_percent=medians[worst],
                       peak_percent=max(maxima[i] for i in maxima if i not in filtered and i not in diagnostic),
                       # The worst single sound's spike, for the builder's CPU-high label.
                       voice_peak_percent=max(maxima[i] for i in voices),
                       midpoint_percent=max(medians[i] for i in voices if own[i]['drum']['level'] == 64),
                       kit_percent=medians[of('kit')[0]], choke_percent=medians[of('choke')[0]],
                       ceiling_percent=medians[of('ceiling')[0]], worst_model=own[worst]['drum'])
    if filtered:
        measurement.update(filter_percent=medians[filtered[0]], filter_peak_percent=maxima[filtered[0]])
    if url is not None:
        measurement['report'] = url
    if 'collection_sha256' in identity:
        measurement['collection_sha256'] = identity['collection_sha256']
    validate(measurement, case['kind'], commit, legacy=False)
    return measurement, values[worst], case, [(own[index], medians[index], maxima[index]) for index in values], [], []


def catalog_peak_run(runs):
    """Select the workload whose maximum contributes to the catalog peak."""
    eligible = (row for row in runs if row[0].get('drum', {}).get('run') not in ('fixed', 'filter'))
    return max(eligible, key=lambda row: row[2])[0]


def create(package, paths, name, url, out, source_sdk=None):
    from . import native, catalog
    manifest, report, identity = package_data(package, source_sdk=source_sdk)
    if 'collection_sha256' in identity:
        from .collection_profile import run
        commit = run('source', source_sdk, package, machine=name)['commit']
    else:
        _, machines, _ = native.configuration(native.package_collection(package), native.package_layout(package))
        machine = next((m for m in machines if m.id == name), None)
        require(machine is not None, 'Unknown package machine')
        # Publication binds the tested source tree, not an arbitrary user-supplied SHA.
        commit = catalog.git('rev-parse', 'HEAD', cwd=machine.root).strip()
        require(not catalog.git('status', '--porcelain', '--untracked-files=all', '--', '.', cwd=machine.root).strip(),
                'Commit the machine before building and profiling it')
        files = machine.files()
        prefix = 'external/' + name + '/'
        actual = {key: sha(path.read_bytes()) for key, path in files.items()}
        require(actual == {k: v for k, v in report['sources'].items() if k.startswith(prefix)},
                'Machine source differs from the measured build')
        for path in files.values():
            # Linked worktrees store Git's directory pointer as a file. Its bytes
            # still have to match the build above. Verify it with Git itself.
            if path == machine.root / '.git' and not path.is_symlink():
                pointer = catalog.git('rev-parse', '--resolve-git-dir', '.git', cwd=machine.root).strip()
                active = catalog.git('rev-parse', '--absolute-git-dir', cwd=machine.root).strip()
                require(Path(pointer).samefile(active), 'Machine worktree points to a different Git directory')
                continue
            catalog.git('ls-files', '--error-unmatch', '--', str(path.relative_to(machine.root)), cwd=machine.root)
    captures = [json.loads(Path(path).read_text()) for path in paths]
    measurement, values, case, runs, combinations, silent = aggregate(captures, report['benchmark_cases'],
                                                                      identity, name, commit, url)
    destination = Path(out)
    require(not destination.exists(), 'Use a fresh report directory')
    destination.mkdir(parents=True)
    (destination / 'catalog-cpu.json').write_text(json.dumps({'cpu': measurement}, indent=2) + '\n')
    scope = ('whole voice, including oscillator/filter' if case['kind'] == 'synth' else
             "the kit's voices through the SDK's drum adapter, not stock's drum renderer" if case['kind'] == 'drum' else
             'machine render callback only')
    warning = above_recommended(measurement)
    if case['kind'] == 'drum':
        each = 'from one capture' if len(values) == 1 else f'each the median of {len(values)} captures'
        published = (f"Heaviest single voice, {each}: **{measurement['block_percent']:.3f}%** of the stock 580,352-cycle "
                     f"block budget ({drum_label(measurement['worst_model'])}). Heaviest at the middle: "
                     f"{measurement['midpoint_percent']:.3f}%. Whole kit: its own keys "
                     f"{measurement['kit_percent']:.3f}%, same-key retriggers {measurement['choke_percent']:.3f}%, "
                     f"full polyphony of the heaviest voice {measurement['ceiling_percent']:.3f}%. "
                     f"Worst block of a single voice: {measurement['voice_peak_percent']:.3f}%.")
        if 'filter_percent' in measurement:
            published += (f" Those runs play the kit as it starts, the track's M3 off. With M3 on, the ladder on "
                          f"every voice, full polyphony of the heaviest voice: {measurement['filter_percent']:.3f}%, "
                          f"worst block {measurement['filter_peak_percent']:.3f}%.")
        table = ['| Run | Mean block budget (median across captures) | Worst observed block |', '| --- | ---: | ---: |']
        table += [f'| {case_label(run)} | {median:.3f}% | {peak:.3f}% |' for run, median, peak in runs]
        published += '\n\n' + '\n'.join(table)
        limits = "stock's drum renderer, its amplitude envelope or mixing, or settings between the levels. "
    elif 'worst_setting' in measurement:
        setting = measurement['worst_setting']
        measured = sum(median is not None for run, median, peak in runs if 'setting' in run)
        each = 'from one capture' if len(values) == 1 else f'each the median of {len(values)} captures'
        published = (f"Heaviest of the midpoint run, {measured} measured settings (each control through its "
                     f"positions with the others at their defaults) and every control at its heaviest position, "
                     f"{each}: "
                     f"**{measurement['block_percent']:.3f}%** of the stock 580,352-cycle block budget. "
                     f"Midpoint run: {measurement['midpoint_percent']:.3f}%. Every control at its heaviest "
                     f"position: {measurement['combined_percent']:.3f}%. Heaviest single setting: "
                     f"{position(setting)}.")
        same = all(c == combinations[0] for c in combinations)
        together = (combined_label(combinations[0]) if same else 'combined (as read from the reports), differing '
                    'between runs: ' + '; '.join(', '.join(map(position, c)) for c in combinations))
        table = ['| Setting | Mean block budget (median across captures) | Worst observed block |', '| --- | ---: | ---: |']
        for run, median, peak in runs:
            label = together if run.get('combined') else case_label(run)
            table.append(f'| {label} | ' + ('silent, left out' if median is None else f'{median:.3f}%') + f' | {peak:.3f}% |')
        published += '\n\n' + '\n'.join(table)
        if silent:
            published += ('\n\nLeft out as silent in every capture: ' + ', '.join(map(case_label, silent)) +
                          '. Each should silence the voice (a level at 0).')
        limits = 'maximum polyphony or other combinations of control settings. '
    else:
        if len(values) == 1:
            published = (f"One capture's mean: **{measurement['block_percent']:.3f}%** of the stock 580,352-cycle "
                         "block budget.")
        else:
            published = (f"Median of {len(values)} run means: **{measurement['block_percent']:.3f}%** of the stock "
                         f"580,352-cycle block budget. Run means: {', '.join(f'{v:.3f}%' for v in values)}.")
        limits = 'maximum polyphony or a settings sweep. '
    peak_run = catalog_peak_run(runs)
    if case['kind'] == 'drum':
        published += '\n\nThe catalog peak excludes M3 and optional comparison runs.'
    peak_label = (combined_label(combinations[0]) if peak_run.get('combined') and
                  all(c == combinations[0] for c in combinations) else case_label(peak_run))
    published += (f"\n\nWorst observed block: **{measurement['peak_percent']:.3f}%** ({peak_label}), "
                  "the maximum across the standard workloads in every capture. "
                  "Peaks are never averaged or reduced to a median. This is an observed spike, "
                  "not a proven worst-case bound for untested settings or live projects.")
    if 'stage_percent' in measurement:
        published += (f"\n\nTrack stage, run once per block on each track that holds the synth, whatever its "
                      f"voices: mean **{measurement['stage_percent']:.3f}%**, worst block "
                      f"**{measurement['stage_peak_percent']:.3f}%**. A track playing the synth costs its voices "
                      f"plus one stage: one voice with its stage, mean {track_cost(measurement, 'block_percent'):.3f}%, "
                      f"worst block {track_cost(measurement, 'peak_percent'):.3f}%, the figures the "
                      "recommendation and the builder's CPU-high label use.")
    advice = f'**Warning: {warning}.**' if warning else 'Within it.'
    text = (f"# {name}: hardware CPU measurement\n\n"
            f"Machine commit: `{commit}`. Benchmark: `{measurement['benchmark']}`. Scope: {scope}.\n\n"
            f"{published}\n\n"
            f"Recommended mean and worst observed block peak: each at most {RECOMMENDED_PERCENT}%. "
            f"Exceeding the recommendation is a warning, not a catalog rejection. {advice}\n\n"
            "This is a synthetic measurement on the USB-MIDI command endpoint, not total device CPU, " + limits +
            "Graphics are excluded. "
            "Callback tests exclude sample preparation, allocation, stock mixing and voice processing; "
            "they include stopwatch-call overhead and may include interrupt time. "
            "See docs/profiling.md for the versioned workloads.\n\n"
            f"Firmware SHA-256: `{identity['firmware_sha256']}`.\n\n"
            f"Compile report SHA-256: `{identity['compile_report_sha256']}`.\n\n"
            "Attribution uses the user-confirmed installed package, expected case order and exact report count; "
            "the device does not attest its firmware hash. Raw captures remain private because they contain device identity.\n")
    if 'collection_sha256' in identity:
        text += f"\nLoaded collection SHA-256: `{identity['collection_sha256']}`. Firmware SHA-256 above identifies its resident kernel.\n"
    if warning:
        print('WARNING: ' + name + ': ' + warning)
    if silent:
        print(f'NOTE: {name}: left out as silent in every capture: ' + ', '.join(map(case_label, silent)))
    (destination / 'report.md').write_text(text, encoding='utf-8')
    return destination
