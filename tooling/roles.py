"""Machine roles and capabilities, before adaptation to firmware record kinds."""
from .formats import require

KINDS = ('synth', 'drum', 'sample', 'effect', 'player', 'controller')


def implementation_kind(kind):
    """Controllers share the synth record, engine allocation, page and compiler."""
    return 'synth' if kind == 'controller' else kind


CONTROL_WRITES = ('modulate', 'play', 'store')
GLYPH_KEYS = ('glyphs', 'glyphDefinitions', 'glyphStart')
AUDIO_KEYS = ('audioWords', 'audioTransport', 'audioMode', 'audioReset', 'audioAccumulators', 'outputLevels')


def manifest(record, version):
    """Reject declarations for services that this role cannot use."""
    role = record.get('kind')
    require(role in KINDS, 'Unknown machine kind: ' + str(role))
    if role == 'controller':
        require(version[0] == 2, 'A controller needs SDK 2.x. Use "sdk": "^2.0".')
        require('presets' not in record, 'Put controller presets in definition.json. Remove the presets folder from machine.json.')
    if version[0] == 2 and role in ('effect', 'player', 'controller'):
        require('presetDefaults' not in record, f'Remove presetDefaults. A {role} has no instrument preset.')
    return role


def check_role(value, role, sdk):
    """Check both schemas. Without a manifest, allow legacy synth definitions for conversion."""
    require(role in (*KINDS, 'master'), 'Unknown machine kind: ' + str(role))
    major = sdk[0] if sdk is not None else None
    require(major in (None, 1, 2), 'Unsupported SDK major. Select SDK 1.x or 2.x.')
    resources = value.get('resources')
    require(isinstance(resources, dict), 'Expected a resources object')
    control = resources.get('trackControl')
    if major == 1:
        require('deviceSeed' not in resources, 'deviceSeed needs SDK 2.x')
        display = resources.get('display')
        if role not in ('synth', 'effect') and isinstance(display, dict):
            require(not set(display).intersection(GLYPH_KEYS), 'SDK 1.x glyphs are for synth and effect screens')
    if role == 'controller':
        require(major in (None, 2), 'A controller needs SDK 2.x')
        require(isinstance(control, dict) and control.get('aux'),
                'A controller needs resources.trackControl.aux for its auxiliary track')
        for field in ('trackStage', 'stereoOutput', 'releaseCallback', 'outputGainDb'):
            require(field not in resources, f'Remove {field}. A controller has no instrument voice output.')
        require('hidePages' not in value, 'A controller cannot hide instrument pages')
        display = resources.get('display')
        if isinstance(display, dict):
            require(not set(display).intersection(AUDIO_KEYS), 'A controller has no instrument audio for its display')
    elif 'trackControl' in resources:
        require(role == 'synth' and major in (None, 1), 'Only an Aux controller can declare trackControl in SDK 2.x')
    if isinstance(control, dict) and 'writes' in control:
        require(role == 'controller' or sdk is None, 'Only SDK 2.x controllers declare trackControl.writes')
        writes = control['writes']
        require(isinstance(writes, list) and all(k in CONTROL_WRITES for k in writes)
                and len(set(writes)) == len(writes),
                'List each trackControl.writes operation once. Choose from modulate, play and store.')
    return implementation_kind(role)
