"""Run the installed build's synthetic machine benchmarks over USB MIDI. Requires python-rtmidi.

Save the project and stop playback first: stock diagnostic setup changes temporary
engine/playback state. --package must describe the exact installed firmware or
swept RAM collection (which also requires its trusted SDK snapshot via --sdk).
No firmware is installed by this command.

`late` instead listens while you play: a hardware-profiling build's late-block counts
(docs/profiling.md#late-blocks-while-you-play), printed once a second. It plays nothing and
changes no setting.
"""
import argparse, datetime, hashlib, json, re, time
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tooling.benchmark import decode
from tooling.formats import require, sha
TABLE = bytes.fromhex('ead496a8122c6e507f41033d87b9fbc5a59bd9e75d63211f300e4c72c8f6b48a744a08368cb2f0cee1df9da31927655b3b054779c3fdbf81ae90d2ec56682a14b38dcff14b75370926185a64dee0a29cfcc280be043a78466957152b91afedd32d13516fd5eba997b886c4fa407e3c02625c1e209aa4e6d8f7c98bb50f31734d5866241aa09edce2cdf3b18f350b497717296b55efd193ad82bcfec07a440638c6f8ba843e00427c536d2f11ab95d7e989b7f5cb714f0d331c22605ee4da98a6013f7d43f9c785bb94aae8d66c52102e4e70320cb688caf4dbe5a799231d5f619fa1e3dd67591b250a347648f2cc8eb0d0eeac922816546a457b3907bd83c1ff')
HEAD = bytes.fromhex('f00020762166')
VERIFIED_BENCHMARK_ROUTE = 0x21

def crc(b):
    c = 0
    for x in b:
        c = TABLE[c ^ x]
    return c

def cobs(b):
    out = bytearray()
    part = bytearray()
    for x in b:
        if not x:
            out.append(len(part) + 1)
            out.extend(part)
            part.clear()
        else:
            part.append(x)
            if len(part) == 254:
                out.append(255)
                out.extend(part)
                part.clear()
    out.append(len(part) + 1)
    out.extend(part)
    return bytes(out)

def uncobs(b):
    out = bytearray()
    i = 0
    while i < len(b):
        n = b[i]
        i += 1
        if not n or i + n - 1 > len(b):
            raise ValueError('bad COBS')
        out.extend(b[i:i + n - 1])
        i += n - 1
        if n < 255 and i < len(b):
            out.append(0)
    return bytes(out)

def pack(b):
    out = bytearray()
    for i in range(0, len(b), 7):
        g = b[i:i + 7]
        out.append(sum((x >> 7 << j for j, x in enumerate(g))))
        out.extend((x & 127 for x in g))
    return bytes(out)

def unpack(b):
    if any((x > 127 for x in b)):
        raise ValueError('non7bit')
    out = bytearray()
    for i in range(0, len(b), 8):
        mask = b[i]
        g = b[i + 1:i + 8]
        if mask >> len(g):
            raise ValueError('invalid mask')
        out.extend((x | (mask >> j & 1) << 7 for j, x in enumerate(g)))
    return bytes(out)

def frame(route, cmd, seq=0, payload=b''):
    b = bytes([route, seq, cmd, len(payload)]) + bytes(payload)
    return HEAD + pack(cobs(b + bytes([crc(b)])) + b'\x00') + b'\xf7'

def selftest():
    for b in [b'', b'\x00', b'a\x00b', bytes(range(256)), bytes([255]) * 520]:
        if uncobs(cobs(b)) != b or unpack(pack(b)) != b:
            raise ValueError('codec roundtrip')
    if cobs(b'\x00') != b'\x01\x01' or cobs(b'abc') != b'\x04abc':
        raise ValueError('COBS vector')
    for b in [b'\x00', b'\x03x']:
        try:
            uncobs(b)
        except ValueError:
            pass
        else:
            raise ValueError('malformed accepted')
    if len(frame(0x21, 9)) > 64:
        raise ValueError('frame bounds')
    if frame(0x21, 9, 3).hex() != 'f000207621662004210309024000f7':
        raise ValueError('identity frame')
    pending = bytearray(unpack(frame(0x21, 0x93, 7, b'\x01\x80')[len(HEAD):-1]))
    if list(frames(pending)) != [(0x21, 7, 0x93, b'\x01\x80')] or pending:
        raise ValueError('frame with payload')


def frames(pending):
    """Split the complete frames off `pending`: (route, seq, command, payload), or an error string."""
    while 0 in pending:
        split = pending.index(0)
        chunk = bytes(pending[:split])
        del pending[:split + 1]
        if not chunk:
            continue
        try:
            f = uncobs(chunk)
            if len(f) < 5 or len(f) != f[3] + 5 or crc(f[:-1]) != f[-1]:
                raise ValueError('bad frame length/CRC')
        except ValueError as e:
            yield str(e)
            continue
        yield f[0], f[1], f[2], f[4:-1]


def late(a):
    """Subscribe to stock's live stage report, which a hardware-profiling build follows with its late-block
    counts (tooling/late_blocks.py), and print them once a second for --watch seconds; then unsubscribe.
    The device's counts start over unless --no-reset; either way the lines count from the start of this watch."""
    import rtmidi
    from tooling import late_blocks
    if not 2 <= a.watch <= 4 * 3600:
        raise ValueError('--watch is 2 seconds to 4 hours')
    if a.out is not None:
        if a.out.exists():
            raise ValueError('fresh output required')
        a.out.mkdir(parents=True)
    incoming = rtmidi.MidiIn(queue_size_limit=8192)
    outgoing = rtmidi.MidiOut()
    ins, outs = incoming.get_ports(), outgoing.get_ports()
    pat = re.compile('OP[\\s_-]*XY', re.I)
    ii = [i for i, n in enumerate(ins) if pat.search(n)]
    oo = [i for i, n in enumerate(outs) if pat.search(n)]
    if len(ii) != 1 or len(oo) != 1:
        raise RuntimeError('Expected unique OP-XY MIDI input/output; ' + json.dumps({'inputs': ins, 'outputs': outs}))
    pending, state = bytearray(), dict(seq=0, identity=None, reports=0, report_routes=set(), readings=[], errors=[])
    log = (a.out / 'late.jsonl').open('x', encoding='utf-8') if a.out is not None else None

    def send(command, payload=b'', route=VERIFIED_BENCHMARK_ROUTE):
        outgoing.send_message(list(frame(route, command, state['seq'], payload)))
        state['seq'] = state['seq'] + 1 & 255

    def receive(seconds, each=None):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            got = incoming.get_message()
            if got is None:
                time.sleep(0.002)
                if each:
                    each()
                continue
            b = bytes(got[0])
            if not b.startswith(HEAD) or not b.endswith(b'\xf7'):
                continue
            try:
                pending.extend(unpack(b[len(HEAD):-1]))
            except ValueError as e:
                state['errors'].append(str(e))
                continue
            if len(pending) > 8192:
                raise ValueError('unframed receive limit')
            for f in frames(pending):
                if isinstance(f, str):
                    state['errors'].append(f)
                    continue
                route, _seq, command, payload = f
                if command == 10:
                    text = payload.decode('utf-8', 'replace').replace('\x00', '').strip()
                    state['identity'] = dict(x.split(':', 1) for x in text.split(';') if ':' in x)
                elif command == 0x94:
                    state['reports'] += 1
                    state['report_routes'].add(route)
                elif command == late_blocks.COMMAND:
                    try:
                        reading = late_blocks.received(route, payload)
                    except ValueError as e:
                        state['errors'].append(str(e))
                        continue
                    reading['time'] = time.monotonic()
                    state['readings'].append(reading)
                    del state['readings'][:-2]
                    if log is not None:
                        log.write(json.dumps(reading) + '\n')

    subscribed = False
    try:
        incoming.ignore_types(sysex=False, timing=True, active_sense=True)
        incoming.open_port(ii[0])
        outgoing.open_port(oo[0])
        send(5)
        receive(1)
        send(9)
        receive(2)
        ident = state['identity'] or {}
        if ident.get('mode') != 'normal' or ident.get('os_version') != '1.2.1':
            raise RuntimeError('Normal OS 1.2.1 not confirmed; nothing subscribed')
        subscribed = True
        route, command, payload = late_blocks.subscription(True, reset=not a.no_reset)
        send(command, payload, route)
        baseline, start, shown = None, time.monotonic(), [0.0]

        def show():
            nonlocal baseline
            if not state['readings'] or time.monotonic() - shown[0] < 1:
                return
            shown[0] = time.monotonic()
            if baseline is None:
                baseline = state['readings'][-1]
            print(late_blocks.line(late_blocks.since(state['readings'][-1], baseline)), flush=True)

        receive(3, show)
        if not state['readings']:
            boards = ', '.join(late_blocks.BOARDS.get(r >> 4, 'node %d' % (r >> 4)) for r in sorted(state['report_routes']))
            raise RuntimeError('No late-block counts from the DSP board: ' + (
                f'stage reports arrive from the {boards}, so this build has no counter (build with sdk.py build '
                '--profiling on)' if state['reports'] else 'no stage reports either; check the MIDI connection')
                + ('; ' + '; '.join(state['errors'][-3:]) if state['errors'] else ''))
        receive(max(0.0, a.watch - (time.monotonic() - start)), show)
        if state['readings'] and baseline is not None:
            print('FINAL ' + late_blocks.line(late_blocks.since(state['readings'][-1], baseline)), flush=True)
    finally:
        if subscribed:
            try:
                route, command, payload = late_blocks.subscription(False)
                send(command, payload, route)
                time.sleep(0.3)
            except Exception as e:
                state['errors'].append('unsubscribe: ' + str(e))
        for r in [outgoing, incoming]:
            try:
                r.close_port()
                r.delete()
            except Exception as e:
                state['errors'].append('cleanup: ' + str(e))
        if log is not None:
            log.close()
    if state['errors']:
        print(json.dumps({'errors': state['errors'][:20]}))

def readout(decoded):
    """The readout's table and summary lines for decoded reports (tooling.benchmark.decode):
    each machine's heaviest mean and worst block, a synth's track stage added once to them
    (tooling.cpu_measurement.track_cost), never compared with its voice runs."""
    from tooling.cpu_measurement import recommendation
    from tooling.benchmark import case_label, combined_label, combined_positions
    lines = ['| Machine | Scope | Setting | Mean block budget | Worst observed block |', '| --- | --- | --- | ---: | ---: |']
    heaviest, peaks, swept, stages = {}, {}, {}, {}
    for item in decoded:
        metrics = item['metrics']
        suffix = ' (insufficient activity)' if item['insufficient_voice_activity'] else ''
        case = item['machine']
        kind = case.get('kind', 'synth')
        scope = ('track stage callback' if case.get('stage') else 'whole voice' if kind == 'synth' else
                 kind + ' callback')
        if case.get('loaded'):
            scope += ', loaded'
        metric = metrics[case.get('metric', 5)]
        value = metric['average_budget_percent']
        setting = case.get('setting')
        if setting:
            swept.setdefault(case['name'], []).append((setting, metric['encoded_average']))
        label = (combined_label(combined_positions(swept.get(case['name'], []))) if case.get('combined')
                 else case_label(case))
        peak = metric['maximum_budget_percent']
        peak_text = '>=100% (clipped; exact peak unavailable)' if metric['maximum_clipped'] else f'{peak:.3f}%'
        lines.append(f"| {case['name']}{suffix} | {scope} | {label} | {value:.3f}% | {peak_text} |")
        # A silent run says nothing about cost; a saturated one is the heaviest of all.
        # As profile report: a swept setting counts if it timed anything; others must sound.
        sounded = metric['encoded_average'] > 0 and (setting or not item['insufficient_voice_activity'])
        # A synth's track stage runs once per track beside its voices: its figures are
        # added to a voice's below (tooling.cpu_measurement.track_cost), never compared.
        if case.get('stage'):
            if case.get('source') == 'sdk':
                stages[case['name']] = (value, peak, metric['maximum_clipped']) if sounded else None
            continue
        if case.get('source') == 'sdk' and sounded and peak > peaks.get(case['name'], (0, ''))[0]:
            peaks[case['name']] = (peak, label, metric['maximum_clipped'])
        # A kit's recommendation is for one voice; its whole-kit runs are listed above.
        whole_kit = case.get('drum', {}).get('run', 'voice') != 'voice'
        if case.get('source') == 'sdk' and sounded and not whole_kit and value > heaviest.get(case['name'], (0, ''))[0]:
            heaviest[case['name']] = (value, label + (' (saturated: at or above the whole budget)'
                                                      if metric['encoded_average'] >= 65535 else ''))
    lines.append('')
    # l2_data builds: where each effect run's buffer was (tooling.benchmark.data_status); none in other builds.
    from tooling.benchmark import data_status
    for item in decoded:
        where = data_status(item)
        if where:
            lines.append(f"- {item['machine']['name']}: effect buffer in {where['where']}" +
                         (f" at {where['address']}" if 'address' in where else '') +
                         (f", line phase {where['line_phase']} modulo 8 KB" if 'line_phase' in where else '') + '.')
    for name, stage in stages.items():
        if stage is None:
            lines.append(f'- {name}: its track stage run failed or was silent; the figures below leave it out.')
            continue
        mean, peak, clipped = stage
        staged = ' with its track stage'
        if name in heaviest:
            heaviest[name] = (round(heaviest[name][0] + mean, 6), heaviest[name][1] + staged)
        if name in peaks:
            voice, label, voice_clipped = peaks[name]
            peaks[name] = (round(voice + peak, 6), label + staged, voice_clipped or clipped)
    for name, (value, label) in heaviest.items():
        warning = recommendation(value, 'at ' + label, 'Mean')
        lines.append(f'- {name}: heaviest {value:.3f}% at {label} in this run.' +
                     (f' **{warning[0].upper() + warning[1:]}.**' if warning else ''))
    for name, (peak, label, clipped) in peaks.items():
        warning = recommendation(peak, 'at ' + label, 'Worst observed block peak')
        peak_text = f'>={peak:.3f}% (clipped; exact peak unavailable)' if clipped else f'{peak:.3f}%'
        lines.append(f'- {name}: worst observed block {peak_text} at {label} in this run.' +
                     (f' **{warning}.**' if warning else ''))
    return lines


def results_of(decoded, package_identity, report=None):
    """results.json and the lines of results.md for decoded reports (tooling.benchmark.decode).
    The mixed workload's reports (tooling.benchmark.mix_results) are a section of their own,
    'mixes', present only when the build ran them; 'engines' keeps every other report as
    before, so readers of earlier results read a build with them unchanged. Given the
    package's compile `report`, results.md says how each benchmarked machine was placed
    (tooling.benchmark.placement_lines)."""
    from tooling.benchmark import mix_lines, mix_results, placement_lines
    from tooling.benchmark import data_status
    engines = [item for item in decoded if item['machine'].get('kind') != 'mix']
    for item in engines:
        where = data_status(item)
        if where:
            item['l2_data'] = where
    mixes = mix_results(decoded)
    results = {'package': package_identity, 'engines': engines, 'normalization': '100 * encoded average or maximum / 65535; stock 580352-cycle block budget', 'workload': 'Versioned workloads in docs/profiling.md; synth: stock note 60/midpoint, then in a sweep build each control through its positions; effect/sample: isolated default-setting callback fixtures; a synth track stage: its stage callback alone, on a state of its own', 'limitations': ['Synthetic test, not live project utilization or maximum polyphony.', 'Results assigned by build order and exact packet count; device firmware hash is not attested.', 'Machine settings affect cost; a sweep moves one control at a time, then combines each control at its heaviest position; other combinations and presets are not run.', 'Graphics are excluded. Effect/sample callback tests exclude stock mixing, preparation and allocation.', 'Whole voice includes oscillator; do not add the two.', 'A maximum of 65535 is clipped; insufficient voice activity is flagged.']}
    if mixes:
        results['mixes'] = mixes
        results['limitations'].append("Synths together (opxy-synth-mix-v1) time only the synths' own renders, two held "
                                      'notes each at midpoint controls: no stock envelope, filter or mixing, so they '
                                      'compare a group with its members alone, not with whole-voice runs.')
    lines = readout(engines) + mix_lines(mixes)
    placed = placement_lines(report or {})
    if placed:
        lines += ['', 'Placement:', *('- ' + line for line in placed)]
    lines += ['', 'Workload: ' + results['workload'] + '.', '', 'Normalization: ' + results['normalization'] + '.',
              '', *('- ' + item for item in results['limitations']), '',
              'Firmware SHA-256: `' + package_identity['firmware_sha256'] + '`']
    if 'collection_sha256' in package_identity:
        lines += ['', 'Loaded collection SHA-256: `' + package_identity['collection_sha256'] + '`']
    return results, lines


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv and argv[0] == 'collection':
        from tooling.collection_profile import main as collection_main
        return collection_main(argv[1:])
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('mode', choices=['selftest', 'probe', 'benchmark', 'report', 'collection', 'late'])
    p.add_argument('--out', type=Path)
    p.add_argument('--package', type=Path)
    p.add_argument('--sdk', type=Path, help='RAM collection: its exact trusted resident SDK snapshot')
    p.add_argument('--seconds', type=float, help='how long to wait for reports (default: 60, or about 3 per expected run)')
    p.add_argument('--greet', action='store_true')
    p.add_argument('--installed', action='store_true', help='confirm --package is installed and unsaved work is saved')
    p.add_argument('--capture', type=Path, action='append', default=[], help='report: capture.json from each independent run')
    p.add_argument('--machine', help='report: machine ID in the package')
    p.add_argument('--report-url', help='report: optional public HTTPS location where you will publish report.md')
    p.add_argument('--watch', type=float, default=60, help='late: seconds to listen while you play (default 60)')
    p.add_argument('--no-reset', action='store_true', help="late: keep the device's counts (since boot or the last reset)")
    a = p.parse_args(argv)
    a.route = VERIFIED_BENCHMARK_ROUTE
    selftest()
    if a.mode == 'selftest':
        print('PASS: codec vectors/roundtrip/rejection; no device access')
        return
    if a.mode == 'late':
        try:
            import rtmidi  # noqa: F401
        except ImportError:
            raise SystemExit('Install the optional collector dependency: python -m pip install python-rtmidi')
        return late(a)
    if a.mode == 'report':
        require(a.package and a.out and a.machine, 'report needs --package, --out and --machine')
        from tooling.profile_report import create
        print(create(a.package, a.capture, a.machine, a.report_url, a.out, source_sdk=a.sdk))
        return
    if not a.out or a.out.exists():
        raise ValueError('fresh output required')
    expected = None
    package_identity = None
    if a.mode == 'benchmark':
        require(a.package is not None, '--package is required for machine attribution')
        from tooling.profile_report import package_data
        _manifest, report, package_identity = package_data(a.package, source_sdk=a.sdk)
        expected = report['benchmark_cases']
        require(a.installed, 'Confirm this exact package is installed and save work first: --installed')
    # Each stock-workload run takes about 2.2 s (1,500 blocks); a sweep sends many.
    if a.seconds is None:
        a.seconds = max(60, 3 * len(expected) + 15) if expected else 60
    # A batch sweep can run for hours; its frames and traffic grow with its reports.
    if not 1 <= a.seconds <= (12 * 3600 if expected else 60):
        raise ValueError('timeout bounds')
    reports_expected = len(expected) if expected else 0
    # Each report also brings stock's text lines; leave room for many per report.
    frame_budget = max(10000, 25 * reports_expected + 1000)
    traffic_budget = max(2 * 1024 * 1024, 4096 * (reports_expected + 500))
    a.out.mkdir(parents=True)
    record = {'utc': datetime.datetime.now(datetime.timezone.utc).isoformat(), 'mode': a.mode, 'route': a.route, 'collector_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(), 'expected_cases': expected, 'transmissions': [], 'frames': [], 'errors': [], 'identity': None, 'complete': False}
    record['package'] = package_identity
    try:
        import rtmidi
    except ImportError:
        raise SystemExit('Install the optional collector dependency: python -m pip install python-rtmidi')
    incoming = rtmidi.MidiIn(queue_size_limit=8192)
    outgoing = rtmidi.MidiOut()
    pending = bytearray()
    total = 0
    received_reports = 0
    ordinal = 0
    raw = (a.out / 'traffic.jsonl').open('x', encoding='utf-8')

    def save(item):
        raw.write(json.dumps(item) + '\n')
        raw.flush()

    def receive(seconds, reports=None):
        """Read for `seconds`, or until `reports` benchmark reports have arrived."""
        nonlocal total, received_reports
        end = time.monotonic() + seconds
        stopping = False
        while time.monotonic() < end:
            if reports is not None and received_reports >= reports and not stopping:
                # Listen several runs longer, so an extra report is still refused.
                end, stopping = min(end, time.monotonic() + 10), True
            got = incoming.get_message()
            if got is None:
                time.sleep(0.002)
                continue
            b = bytes(got[0])
            total += len(b)
            if total > traffic_budget:
                raise ValueError('traffic limit')
            save({'direction': 'rx', 'time': time.monotonic(), 'hex': b.hex()})
            if not b.startswith(HEAD) or not b.endswith(b'\xf7'):
                continue
            try:
                pending.extend(unpack(b[len(HEAD):-1]))
            except ValueError as e:
                record['errors'].append(str(e))
                continue
            if len(pending) > 8192:
                raise ValueError('unframed receive limit')
            while 0 in pending:
                split = pending.index(0)
                chunk = bytes(pending[:split])
                del pending[:split + 1]
                if not chunk:
                    continue
                try:
                    f = uncobs(chunk)
                    if len(f) < 5 or len(f) != f[3] + 5 or crc(f[:-1]) != f[-1]:
                        raise ValueError('bad frame length/CRC')
                except ValueError as e:
                    record['errors'].append(str(e))
                    continue
                item = {'route': f[0], 'seq': f[1], 'command': f[2], 'payload_hex': f[4:-1].hex(), 'text': f[4:-1].decode('utf-8', 'replace')}
                record['frames'].append(item)
                if item['command'] == 0x94 and item['route'] == 0x12:  # decode()'s reports only
                    received_reports += 1
                if len(record['frames']) > frame_budget:
                    raise ValueError('frame budget')
                text = item['text'].replace('\x00', '').strip()
                if f[2] == 10:
                    fields = dict((x.split(':', 1) for x in text.split(';') if ':' in x))
                    record['identity'] = fields
                    print('IDENTITY ' + json.dumps({k: v for k, v in fields.items() if k in ['mode', 'product', 'os_version', 'sw_version', 'bl_version']}), flush=True)
                elif re.search('PRODUCER|FILTER|RENDER|COMPRESSOR|LIMITER|\\[\\d+/\\d+\\]|max:|avg:', text):
                    print(text, flush=True)

    def send(command, route=None):
        nonlocal ordinal
        b = frame(a.route if route is None else route, command, ordinal)
        ordinal = ordinal + 1 & 255
        save({'direction': 'tx', 'time': time.monotonic(), 'hex': b.hex(), 'command': command})
        record['transmissions'].append({'command': command, 'hex': b.hex()})
        outgoing.send_message(list(b))
    try:
        ins = incoming.get_ports()
        outs = outgoing.get_ports()
        pat = re.compile('OP[\\s_-]*XY', re.I)
        ii = [i for i, n in enumerate(ins) if pat.search(n)]
        oo = [i for i, n in enumerate(outs) if pat.search(n)]
        if len(ii) != 1 or len(oo) != 1:
            raise RuntimeError('Expected unique OP-XY MIDI input/output; ' + json.dumps({'inputs': ins, 'outputs': outs}))
        record['ports'] = {'input': ins[ii[0]], 'output': outs[oo[0]]}
        incoming.ignore_types(sysex=False, timing=True, active_sense=True)
        incoming.open_port(ii[0])
        outgoing.open_port(oo[0])
        if a.greet:
            send(5, 0x21)
            receive(1)
        send(9)
        receive(3)
        ident = record['identity'] or {}
        if a.mode == 'benchmark':
            if VERIFIED_BENCHMARK_ROUTE != a.route:
                raise RuntimeError('Benchmark endpoint routing unverified; command not sent')
            if ident.get('mode') != 'normal' or ident.get('product') not in ('OP-XY', 'OP-1') or ident.get('os_version') != '1.2.1':
                raise RuntimeError('Normal OS identity not confirmed; benchmark not sent')
            received_reports = 0  # only this benchmark's reports end the listen early
            send(0xc8)
            receive(a.seconds, len(expected) if expected else None)
        else:
            receive(max(0, a.seconds - 3))
        if pending:
            record['errors'].append('Truncated diagnostic frame')
        record['complete'] = True
    finally:
        for r in [outgoing, incoming]:
            try:
                r.close_port()
                r.delete()
            except Exception as e:
                record['errors'].append('cleanup: ' + str(e))
        raw.close()
        (a.out / 'capture.json').write_text(json.dumps(record, indent=2), encoding='utf-8')
        (a.out / 'messages.txt').write_text('\n'.join((f['text'] for f in record['frames'])), encoding='utf-8')
    if expected is not None:
        results, lines = results_of(decode(record, expected), package_identity, report)
        (a.out / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
        (a.out / 'results.md').write_text('\n'.join(lines) + '\n', encoding='utf-8')
        print('\n'.join(lines))
    print(json.dumps({'frames': len(record['frames']), 'identity': bool(record['identity']), 'commands': [x['command'] for x in record['transmissions']], 'errors': record['errors'], 'saved': str(a.out)}))
if __name__ == '__main__':
    main()
