"""Feature availability is independent of the definition schema and compiler target."""
from ..formats import require

# An unlisted, otherwise valid feature is stable. A retired name stays here for diagnostics.
LIFECYCLE = {
    'romFloat': 'experimental',
    'hidePages': 'experimental',
    'step': 'experimental',
    'instrumentScreen': 'experimental',
    'instrumentInput': 'experimental',
    'instrumentMapping': 'experimental',
    'guardedEdits': 'experimental',
    'performanceSources': 'experimental',
    'presetStorage': 'experimental',
    'globalState': 'experimental',
    'synthVelocity': 'experimental',
    'synthNoteKey': 'experimental',
    'heldRootUpdates': 'experimental',
    'ampEnvelope': 'experimental',
    'settled': 'experimental',
    'usbHost': 'experimental',
    'parameterEdit': 'removed',
}
EXPERIMENTAL = frozenset(name for name, state in LIFECYCLE.items() if state == 'experimental')


def opt_ins(record, version, supported):
    """Validate the list before turning it into compiler options or enabling an adapter."""
    if 'experimental' not in record:
        return ()
    require(version[0] == 2, 'experimental requires an SDK 2.x range')
    names = record['experimental']
    require(isinstance(names, list) and all(isinstance(x, str) and x in supported for x in names)
            and len(set(names)) == len(names),
            f'expected distinct experimental feature names from {sorted(supported)}')
    return tuple(sorted(names))


# Existing on-device file stems. Each alias is a leading substring of its owner ID.
# Keep this table in the SDK. Machines cannot request paths or select another owner's prefix.
LEGACY_PRESET_PREFIXES = {'morphcapture': 'morph'}
RESIDENT_SERVICES = ('instrumentScreen', 'instrumentInput', 'instrumentMapping',
                     'guardedEdits', 'performanceSources', 'presetStorage')


def preset_namespace(identity):
    """The platform owns file names. Preserve both generations of legacy slots."""
    require(isinstance(identity, str) and 1 <= len(identity) <= 15 and
            'a' <= identity[0] <= 'z' and all(c in 'abcdefghijklmnopqrstuvwxyz0123456789_' for c in identity),
            'Invalid preset owner ID')
    require(identity not in LEGACY_PRESET_PREFIXES.values(), 'Reserved legacy preset namespace')
    prefix = LEGACY_PRESET_PREFIXES.get(identity, identity)
    require(prefix and identity.startswith(prefix), 'Invalid SDK preset namespace')
    return prefix


def machine_features(record, version, definition, timed_step):
    names = opt_ins(record, version, EXPERIMENTAL - {'usbHost'})
    if 'presetStorage' in names:
        preset_namespace(definition['id'])
    if version[0] == 1:
        return names
    resources = definition['resources']
    require('parameterEdit' not in resources, 'SDK 2.x replaces parameterEdit with modelEdit')
    used = {key for key in ('romFloat', 'globalState', 'heldRootUpdates', 'ampEnvelope') if resources.get(key)}
    control = resources.get('trackControl', {})
    for feature in ('instrumentScreen', 'guardedEdits', 'performanceSources', 'presetStorage'):
        if feature in names:
            require(control.get('unique') and control.get('aux'),
                    f'{feature} requires unique trackControl with an AUX assignment')
    if 'guardedEdits' in names:
        require('store' in control.get('writes', ()), 'guardedEdits requires the store write permission')
    if 'performanceSources' in names:
        require(control['aux'] == [12], 'performanceSources requires the dedicated AUX 4 assignment')
    if 'instrumentMapping' in names:
        require('instrumentInput' in names, 'instrumentMapping requires instrumentInput')
    if 'instrumentInput' in names:
        require('instrumentScreen' in names, 'instrumentInput requires instrumentScreen')
    if definition.get('hidePages'):
        used.add('hidePages')
    if timed_step:
        used.add('step')
    allowed = used | ({'settled'} if record.get('kind') in ('synth', 'drum') else set())
    if record.get('kind') == 'synth':
        allowed.update(('synthVelocity', 'synthNoteKey'))
    if record.get('kind') == 'controller':
        allowed.update(RESIDENT_SERVICES)
    unused = set(names) - allowed
    require(not unused, f'Remove unused experimental features from machine.json: {sorted(unused)}')
    for name in sorted(used):
        require(name in names, f'add "{name}" to experimental in machine.json')
    return names
