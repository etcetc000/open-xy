"""Compare complete physical CPU sweeps and mixes from two production-loader images."""
import argparse
import json
import math
from pathlib import Path
from statistics import median

from .benchmark import case_label, combined_positions, decode, mix_results
from .formats import require, sha
from .profile_report import package_data


def capture_rows(capture, identity, cases):
    require(capture['package'] == identity and capture['expected_cases'] == cases and
            capture['complete'] is True and not capture['errors'], 'Incomplete capture or wrong package/workloads')
    rows = decode(capture, cases)
    require(len(rows) == len(cases), 'Missing measurements')
    groups = iter(mix_results(rows))
    result, voices, settings = [], {}, {}
    for index, row in enumerate(rows):
        case = row['machine']
        if case['source'] == 'stock':
            continue
        require(not row['insufficient_voice_activity'], f'Inactive voice in case {index}')
        for metric in [case['metric'], *(x['metric'] for x in case.get('mix', []))]:
            value = row['metrics'][metric]
            require(not value['maximum_clipped'] and 0 < value['encoded_average'] < 65535,
                    f'Clipped or missing result in case {index}')
        reading = row['metrics'][case['metric']]
        placement, code, selected = None, {}, None
        name = case['name']
        drum = case.get('drum', {})
        if drum.get('run') == 'voice':
            voices.setdefault(name, []).append((reading['encoded_average'], drum['model'], drum['level']))
        elif drum.get('run') in ('choke', 'ceiling', 'filter'):
            # Firmware chooses from this capture's single-voice runs, prior to
            # quantization. Tied encoded averages cannot identify one winner.
            require(voices.get(name), 'Missing single-voice probes')
            highest = max(value for value, _, _ in voices[name])
            winners = [(model, level) for value, model, level in voices[name] if value == highest]
            selected = dict(voices=winners, ambiguous=len(winners) != 1)
        if 'setting' in case:
            settings.setdefault(name, []).append((case['setting'], reading['encoded_average']))
        elif case.get('combined'):
            require(settings.get(name), 'Missing synth sweep')
            choices = combined_positions(settings[name])
            scores = {}
            for setting, average in settings[name]:
                scores.setdefault(setting['control'], []).append(average)
            selected = dict(positions=choices, ambiguous=any(values.count(max(values)) > 1
                                                             for values in scores.values()))
        mean, peak = reading['average_budget_percent'], reading['maximum_budget_percent']
        if case.get('kind') == 'mix':
            group = next(groups, None)
            require(group and group['measured'] and not group['fallbacks'] and
                    set(group['code']) == set(group['members']) and
                    all(site['where'] == 'L2' for site in group['code'].values()), 'Missing L2 mix placement')
            placement, code = group['placement'], group['code']
            mean, peak = group['total']['mean_budget_percent'], group['total']['worst_block_budget_percent']
        result.append(dict(index=index, name=case['name'], label=case_label(case), mean=mean, peak=peak,
                           placement=placement, code=code, selected=selected))
    require(next(groups, None) is None and any(row['code'] for row in result), 'Expected complete mixes')
    return result


def measurements(package, paths):
    manifest, report, identity = package_data(package)
    inputs = {key: value for key, value in report['sources'].items() if key.startswith('extension:cpu/')}
    require(inputs and report.get('l2_loader') and 'l2_loader' in report['services'] and
            report.get('benchmark_mix') and report.get('benchmark_sweep'), 'Require CPU extension, L2, sweep and mix')
    cases = report['benchmark_cases']
    runs, seen, collectors = [], set(), set()
    for path in paths:
        raw = path.read_bytes()
        capture = json.loads(raw)
        collectors.add(capture.get('collector_sha256'))
        fingerprint = sha(json.dumps(capture, sort_keys=True).encode())
        require(fingerprint not in seen, 'Duplicate capture')
        seen.add(fingerprint)
        runs.append(capture_rows(capture, identity, cases))
    require(runs, 'Supply a capture')
    require(len(collectors) == 1 and None not in collectors, 'Use one identified collector')
    return (manifest['target'], inputs, report['linked'], report['services'], cases, collectors.pop()), runs


def compare(before, after, mean_limit, peak_limit):
    for limit in (mean_limit, peak_limit):
        require(math.isfinite(limit) and limit >= 0, 'Expected non-negative percentage points')
    require(before[0] == after[0], 'Different CPU extension, target, machine order, services or cases')
    output = []
    for samples in zip(*before[1], *after[1], strict=True):
        item = samples[0]
        require(all((r['index'], r['placement']) == (item['index'], item['placement']) for r in samples),
                'Misaligned CPU measurements')
        old, new = samples[:len(before[1])], samples[len(before[1]):]
        means = [median(r['mean'] for r in batch) for batch in (old, new)]
        peaks = [max(r['peak'] for r in batch) for batch in (old, new)]
        changed = any(r['code'] != item['code'] for r in samples) if item['code'] else None
        selections = [row.get('selected') for row in samples]
        comparable = all(selection == selections[0] and not (selection and selection.get('ambiguous'))
                         for selection in selections)
        flags = []
        if comparable and means[1] - means[0] > mean_limit:
            flags.append('mean')
        if comparable and peaks[1] - peaks[0] > peak_limit:
            flags.append('peak')
        if peaks[1] >= 100:
            flags.append('over-budget')
        output.append(dict(index=item['index'], name=item['name'], label=item['label'], placement=item['placement'],
                           mean=means if comparable else None, peak=peaks if comparable else None,
                           comparable=comparable, selections=selections if selections[0] else None,
                           placement_changed=changed, review=flags))
    require(output, 'No measured SDK cases')
    return output


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('baseline', 'candidate'):
        parser.add_argument('--' + key, required=True, type=Path)
        parser.add_argument('--' + key + '-capture', required=True, type=Path, action='append')
    parser.add_argument('--mean-limit', type=float, required=True, help='percentage points of the block budget')
    parser.add_argument('--peak-limit', type=float, required=True, help='percentage points of the block budget')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args(argv)
    rows = compare(measurements(args.baseline, args.baseline_capture),
                   measurements(args.candidate, args.candidate_capture), args.mean_limit, args.peak_limit)
    count = sum(bool(row['review']) for row in rows)
    with args.out.open('x', encoding='utf-8') as out:
        json.dump(dict(mean_limit=args.mean_limit, peak_limit=args.peak_limit, cases=rows), out, indent=2)
    unmatched = sum(not row['comparable'] for row in rows)
    print(f'{count} of {len(rows)} SDK cases require review. {unmatched} adaptive cases did not match uniquely.')
    return int(bool(count))


if __name__ == '__main__':
    raise SystemExit(main())
