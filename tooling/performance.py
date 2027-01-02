"""Resident extension services. Keep the loader's 1.8 ExtensionRecord layout unchanged."""
from .formats import require
from .pipeline import check_patch_boundaries

# extension.json names, opt-in entry points and callback types
PERMISSIONS = {
    'finalNotes': ('route', 'Route'),
    'observeOutput': ('observe', 'Observe'),
    'physicalMic': ('microphone', 'MicrophoneProvider'),
    'patternCopies': ('editor', 'Editor'),
    'performancePanel': ('panel', 'Panel'),
    'performanceRecord': ('projectRecord', 'ProjectProvider'),
    'barEditing': None,
}


def validate(names, linked, data):
    features = tuple(k for k in names if k in PERMISSIONS)
    require(not features or linked, 'Performance callbacks need extension.cpp')
    if 'barEditing' in features:
        require(features == ('barEditing',) and not data['claims'] and not data['actions'],
                'BAR requires an isolated, unclaimed queued-control handler')
    return features


def owners(extensions):
    return [(e.id, f) for e in extensions for f in getattr(e, 'performance', ())]


def check_owners(extensions):
    used = {}
    keys = [name.replace('_', '-') for name, f in owners(extensions) if f == 'performanceRecord']
    require(len(keys) <= 4 and len(set(keys)) == len(keys), 'At most four unique project keys')
    for name, feature in owners(extensions):
        if feature in ('performancePanel', 'performanceRecord'):
            continue
        require(feature not in used, f'{feature} has multiple owners: {used.get(feature)}, {name}')
        used[feature] = name
    require('patternCopies' not in used or not any('edit_notes' in e.actions for e in extensions),
            'Pattern transactions and edit_notes need a single editor')


def platform_defines(extensions):
    flags = []
    features = {f: name for name, f in owners(extensions)}
    if 'barEditing' in features:
        flags.extend(('-DOPXY_BAR_EDITING=1', '-DOPXY_BAR_OWNER=' + features['barEditing']))
    if features.keys() - {'barEditing'}:
        flags.append('-DOPXY_PERFORMANCE=1')
        flags.extend('-DOPXY_' + PERMISSIONS[f][0].upper() + '=1' for f in sorted(features) if PERMISSIONS[f])
    return tuple(flags)


def client_bindings(extension):
    rows = []
    for name, feature in owners([extension]):
        if feature == 'barEditing':
            rows.append(f'static_assert([](auto p){{return p != nullptr;}}(opxy::extensions::{name}::hooks.queued_control), "BAR needs queued_control");')
        elif PERMISSIONS[feature]:
            field, kind = PERMISSIONS[feature]
            rows.append(f'extern "C" opxy::performance::{kind} sdk_perf_{name}_{field}() '
                        f'{{ return &opxy::extensions::{name}::{field}; }}')
    if not rows:
        return ''
    return '#include <opxy/extension/Performance.hpp>\n' + '\n'.join(rows) + '\n'


def collection_bindings(extensions):
    rows = [(name, *PERMISSIONS[f]) for name, f in owners(extensions) if PERMISSIONS[f]]
    if not rows:
        return []
    lines = ['#include <opxy/extension/Performance.hpp>', 'namespace opxy::platform::performance {']
    for name, field, kind in rows:
        lines.append(f'extern "C" opxy::performance::{kind} sdk_perf_{name}_{field}();')
    for field, kind in (v for v in PERMISSIONS.values() if v):
        args = 'u32 index' if field == 'panel' else ''
        if field == 'projectRecord':
            lines.append('opxy::performance::ProjectProvider projectRecord(u32 index, const char*& key) {')
            for index, name in enumerate(n for n, k, _ in rows if k == field):
                key = 'performance.' + name.replace('_', '-')
                lines.append(f'    if (index == {index}) {{ key = "{key}"; return sdk_perf_{name}_{field}(); }}')
            lines += ['    (void)index; key = nullptr; return nullptr;', '}']
            continue
        lines.append(f'opxy::performance::{kind} {field}({args}) {{')
        selected = [n for n, k, _ in rows if k == field]
        if field == 'panel':
            for index, name in enumerate(selected):
                lines.append(f'    if (index == {index}) return sdk_perf_{name}_{field}();')
            lines.append('    (void)index;')
        lines.append('    return ' + (f'sdk_perf_{selected[0]}_{field}()' if selected and not args else 'nullptr') + ';')
        lines.append('}')
    return lines + ['}', '']


def select_profile(profile, extensions, memory, loader):
    """Apply the reviewed 1.2.1 sites before the SDK relocates the full image."""
    features = {f for _, f in owners(extensions)}
    if not features:
        return profile
    require(memory == 'full' and loader, 'Performance services need --loader-base and --memory full')
    require(profile['id'] == 'opxy-1.2.1', 'Unsupported performance profile')
    if 'barEditing' in features:
        from .native.bar_service import with_bar_service
        profile = with_bar_service(profile)
    if not features - {'barEditing'}:
        return profile
    rows = list(profile['patches'])
    services = dict(profile['services'])

    def call(service, symbol, address, offset, before):
        rows.append(dict(kind='hook', service=service, symbol='sdk_perf_' + symbol,
                         address=hex(address), file_offset=hex(offset), before=before,
                         length=len(bytes.fromhex(before)), call=True))

    if features & {'finalNotes', 'observeOutput', 'physicalMic', 'patternCopies'}:
        services['performance_output'] = ['finalNotes', 'observeOutput', 'physicalMic', 'patternCopies']
        for field, address, offset in (('attack', 0x8d4dc4de, 0x11373a), ('release', 0x8d4dc526, 0x113782),
                                       ('clear', 0x8d4dc5b2, 0x11380e)):
            call('performance_output', field, address, offset, '00dea011c00e0000')
    if 'performancePanel' in features and 'barEditing' not in features:
        services['performance_display'] = ['performancePanel']
        call('performance_display', 'finish_frame', 0x8d5214d8, 0x158734, 'ffe368ef')
    if 'performanceRecord' in features:
        services['performance_records'] = ['performanceRecord']
    if 'physicalMic' in features:
        services['physical_mic'] = ['physicalMic']
        call('physical_mic', 'lane', 0x8d4ff38c, 0x1365e8, 'fee3ecdf')
        call('physical_mic', 'mic', 0x8d4ff3c8, 0x136624, '00e300d8')
    if 'finalNotes' in features:
        require(not any('idle' in e.capabilities for e in extensions),
                'Voice ramps share the deprecated idle renderer')
        services['voice_ramps'] = ['finalNotes']
        matches = [p for p in rows if p.get('symbol') == 'sdk_idle_render']
        require(len(matches) == 1 and matches[0]['service'] == 'idle' and matches[0]['call']
                and matches[0]['address'] == '0x8d51c7a6' and matches[0]['before'] == 'ffe302fa',
                'The voice renderer changed')
        rows[rows.index(matches[0])] = dict(matches[0], service='voice_ramps', symbol='sdk_perf_render')
        for name, address, offset, before in (
                ('dispatch', 0x8d5b1598, 0x1e87f0, 'ffe364fe'),
                ('dispatch', 0x8d5b171e, 0x1e8976, 'ffe3a1fd'),
                ('fresh', 0x8d51a8cc, 0x151b28, '00de0204c4300000'),
                ('pending_hook', 0x8d51add2, 0x15202e, 'aee66400'),
                ('promote', 0x8d51ae14, 0x152070, '00de0204c4300000')):
            call('voice_ramps', name, address, offset, before)
    result = dict(profile, services=services, patches=rows)
    check_patch_boundaries(result, len(rows))
    return result
