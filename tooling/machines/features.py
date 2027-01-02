"""Feature availability is independent of the definition schema and compiler target."""
from ..formats import require

# An unlisted, otherwise valid feature is stable. A retired name stays here for diagnostics.
LIFECYCLE = {
    'romFloat': 'experimental',
    'hidePages': 'experimental',
    'step': 'experimental',
    'globalState': 'experimental',
    'synthVelocity': 'experimental',
    'synthNoteKey': 'experimental',
    'synthPress': 'experimental',
    'heldRootUpdates': 'experimental',
    'ampEnvelope': 'experimental',
    'instrumentScreen': 'experimental',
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


def machine_features(record, version, definition, timed_step):
    names = opt_ins(record, version, EXPERIMENTAL - {'usbHost'})
    press = definition.get('press') == 'action'
    if version[0] == 1:
        require(not press, 'A saved press action requires SDK 2.1 and experimental synthPress')
        return names
    resources = definition['resources']
    require('parameterEdit' not in resources, 'SDK 2.x replaces parameterEdit with modelEdit')
    used = {key for key in ('romFloat', 'globalState', 'heldRootUpdates', 'ampEnvelope') if resources.get(key)}
    if definition.get('hidePages'):
        used.add('hidePages')
    if press:
        require(record.get('kind') == 'synth', 'Only synths can use synthPress')
        used.add('synthPress')
    if timed_step:
        used.add('step')
    allowed = used | ({'settled'} if record.get('kind') in ('synth', 'drum') else set())
    if record.get('kind') == 'synth':
        allowed.update(('synthVelocity', 'synthNoteKey'))
    if 'instrumentScreen' in names:
        control = resources.get('trackControl', {})
        require(record.get('kind') == 'controller' and control.get('unique') and control.get('aux'),
                'instrumentScreen requires a unique Aux controller')
        allowed.add('instrumentScreen')
    unused = set(names) - allowed
    require(not unused, f'Remove unused experimental features from machine.json: {sorted(unused)}')
    for name in sorted(used):
        require(name in names, f'add "{name}" to experimental in machine.json')
    return names
