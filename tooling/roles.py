"""Resolve machine permissions before selecting a firmware record.

Edit the role table here. Run python -m tooling.role_tables to update the builder and guide.
"""
from dataclasses import dataclass
from enum import StrEnum

from .formats import require

VOICE = ('voiceBytes', 'voiceAlignment', 'voiceCapacity', 'sharedBytes', 'outputPeakQ31', 'display')
COMMON_SERVICES = ('deviceIdentity', 'romFloat')
SAMPLE_FLAGS = ('chokeSameKey', 'padSettings', 'drumControls', 'stereoOutput', 'sliceTiming', 'extraShiftPresses')
PAD_CONTROLS = ('padVolume', 'padRandom')
ENVELOPES = ('ampEnvelope', 'trackEnvelope')
DRUM_KIT_CONTROLS = PAD_CONTROLS + ENVELOPES
PLAYER_LIFECYCLE_OPTIONS = ('controlUpdates', 'lifecycle', 'saveShift')
GLYPH_KEYS = ('glyphs', 'glyphDefinitions', 'glyphStart')
AUDIO_KEYS = ('audioWords', 'audioTransport', 'audioMode', 'audioReset', 'audioAccumulators', 'outputLevels')

# The host clears ungranted overlay fields in this order. Keep the emitted code stable.
OVERLAY_PERMISSIONS = {
    'count': 'modulate',
    'note_count': 'play',
    'stored_count': 'store',
    'input_route': 'play',
}
CONTROL_WRITES = tuple(dict.fromkeys(OVERLAY_PERMISSIONS.values()))


class PresetKind(StrEnum):
    """The files a machine can install. This choice grants no control operations."""
    INSTRUMENT = 'instrument'
    AUX = 'aux'


@dataclass(frozen=True)
class Role:
    """Resource names describe declarations. Each machine still has to request its options."""
    kind: str
    required: tuple = ()
    optional: tuple = ()
    # These optional resources also appear by name in the kit's service list.
    linked: tuple = ()
    # Services that use a different name or depend on several fields.
    derived: tuple = ()
    # The same tonePitch resource selects a different service for readers and writers.
    pitch: str | None = None
    presets: PresetKind | None = None
    extended: bool = False

    @property
    def aux(self):
        return 'trackControl' in self.required

    @property
    def audio(self):
        return 'audioTransport' in self.derived

    @property
    def hide_pages(self):
        return 'hidePages' in self.derived

    def resources(self, major):
        """Without a manifest, accept either version for structural conversion."""
        allowed = set(self.required + self.optional + self.linked)
        if self.pitch:
            allowed.add('tonePitch')
        if self.kind != 'master':
            allowed.update(COMMON_SERVICES)
            if major != 1:
                allowed.add('deviceSeed')
        if major != 1 and self.kind == 'synth' and not self.aux:
            allowed.add('transport')
        if major != 2 and self.kind == 'synth':
            allowed.add('trackControl')
        return allowed

    def kit_permissions(self):
        """Kits list linked services. Only the adapter can check individual writes."""
        required = ('trackControl', 'auxTrack') if self.aux else ()
        services = [*COMMON_SERVICES, *self.linked, *self.derived, *required]
        if self.pitch:
            services.append(self.pitch)
        return dict(kind=self.kind, presets=self.presets, required=required, services=sorted(services))


ROLES = {
    'synth': Role('synth', VOICE, optional=('stereoOutput', 'releaseCallback', 'outputGainDb'),
                  linked=('trackStage',), derived=('hidePages', 'synthShift', 'audioTransport', 'controlInteraction'),
                  presets=PresetKind.INSTRUMENT, extended=True),
    'drum': Role('drum', (*VOICE, 'modelCount'),
                 optional=('modelGroups', 'chokeSameKey', 'padControls', 'parameterEdit', 'modelEdit',
                           *PAD_CONTROLS, 'outputGainDb'),
                 linked=('padMix', *ENVELOPES),
                 derived=('hidePages', 'playedPad', 'kitControls'), pitch='kitTonePitch',
                 presets=PresetKind.INSTRUMENT, extended=True),
    'sample': Role('sample', ('voiceCapacity',),
                   optional=('sampleAnalysis', *SAMPLE_FLAGS, 'padReleaseMask', 'display', 'stockShift', 'outputGainDb'),
                   presets=PresetKind.INSTRUMENT),
    'effect': Role('effect', optional=('bufferBytes', 'transport', 'display', 'busShift', 'tailFrames'),
                   derived=('audioTransport',), extended=True),
    'player': Role('player', optional=('display', 'heldRootUpdates', 'runAfterReset', 'encoderTurns', 'projectStateBytes', 'stateExtraBytes'),
                   linked=('trackInstrument', *PLAYER_LIFECYCLE_OPTIONS, 'shiftButtons', 'projectState',
                           'patternLoop', 'globalState', 'noteSource'), pitch='tonePitch', extended=True),
    # Controllers share the synth record and compiler. They have no instrument output.
    'controller': Role('synth', (*VOICE, 'trackControl'), derived=('controlNotes', 'controlInteraction', 'instrumentInput', 'performanceSources'),
                       presets=PresetKind.AUX, extended=True),
}
KINDS = tuple(ROLES)
# An extension's master processor uses the definition schema but is never a machine.
MASTER = Role('master', ('display',))


def definition_role(role):
    """The master processor also uses the definition schema."""
    return MASTER if role == 'master' else ROLES.get(role)


def implementation_kind(kind):
    return ROLES[kind].kind if kind in KINDS else kind


def manifest(record, version):
    """Reject declarations for services that this role cannot use."""
    role = record.get('kind')
    require(role in KINDS, 'Unknown machine kind: ' + str(role))
    policy = ROLES[role]
    if policy.aux:
        require(version[0] == 2, 'A controller needs SDK 2.x. Use "sdk": "^2.0".')
    if policy.presets != PresetKind.INSTRUMENT:
        require('presets' not in record, f'Put {role} presets in definition.json.' if policy.presets == PresetKind.AUX
                else 'presets names an instrument preset folder')
        if version[0] == 2:
            require('presetDefaults' not in record, f'Remove presetDefaults. A {role} has no instrument preset.')
    return role


def check_role(value, role, sdk):
    """Apply the same permission rules to both definition schemas."""
    require(role in (*KINDS, 'master'), 'Unknown machine kind: ' + str(role))
    policy = definition_role(role)
    major = sdk[0] if sdk is not None else None
    require(major in (None, 1, 2), 'Unsupported SDK major. Select SDK 1.x or 2.x.')
    resources = value.get('resources')
    require(isinstance(resources, dict), 'Expected a resources object')
    control = resources.get('trackControl')
    allowed = policy.resources(major)
    if policy.aux:
        require(major in (None, 2), 'A controller needs SDK 2.x')
        require(isinstance(control, dict) and control.get('aux'),
                'A controller needs resources.trackControl.aux for its auxiliary track')
    if 'trackControl' in resources:
        require('trackControl' in allowed, 'Only an Aux controller can declare trackControl in SDK 2.x')
    if 'deviceSeed' in resources:
        require('deviceSeed' in allowed, 'deviceSeed needs SDK 2.x')
    unexpected = resources.keys() - allowed
    missing = set(policy.required) - resources.keys()
    require(not unexpected, f'Unexpected resources for {role}: ' + ', '.join(sorted(map(str, unexpected))))
    require(not missing, f'Missing resources for {role}: ' + ', '.join(sorted(missing)))
    require(policy.hide_pages or 'hidePages' not in value, f'A {role} cannot hide instrument pages')
    check_display(resources.get('display'), role, major)
    if isinstance(control, dict) and 'writes' in control:
        require(major != 1, 'Only SDK 2.x controllers declare trackControl.writes')
        writes = control['writes']
        require(isinstance(writes, list) and all(isinstance(k, str) and k in CONTROL_WRITES for k in writes)
                and len(set(writes)) == len(writes),
                'List each trackControl.writes operation once. Choose from ' + ', '.join(CONTROL_WRITES) + '.')
    return policy.kind


def check_display(display, role, major=None):
    """Keep glyphs independent of instrument audio, including for direct display checks."""
    if not isinstance(display, dict) or (role in KINDS and ROLES[role].audio):
        return
    if major == 1:
        require(not display.keys() & set(GLYPH_KEYS), 'SDK 1.x glyphs are for synth and effect screens')
    require(not display.keys() & set(AUDIO_KEYS),
            'Display audio snapshots and output levels are for synth and effect screens')


def machine_role(machine):
    """Read the declared role before falling back to a legacy firmware kind."""
    return ROLES.get(getattr(machine, 'manifest_kind', None) or getattr(machine, 'kind', None))


def preset_kind(machine):
    """SDK 1 represents Aux machines as synths. SDK 2 declares the role directly."""
    policy = machine_role(machine)
    require(policy is not None, 'Unknown machine role for presets')
    control = machine.definition['resources'].get('trackControl', {})
    if machine.sdk[0] == 1 and machine.kind == 'synth' and control.get('aux'):
        return PresetKind.AUX
    require(not control.get('aux') or policy.presets == PresetKind.AUX,
            'An Aux assignment cannot install instrument presets')
    return policy.presets


def pitch_service(machine):
    policy = machine_role(machine)
    if policy and policy.pitch and machine.definition['resources'].get('tonePitch'):
        return policy.pitch
    return None


def grants(machine, resource):
    """Test one machine's request against its declared role, independent of other linked machines."""
    policy = machine_role(machine)
    return (policy is not None and resource in policy.resources(machine.sdk[0])
            and bool(machine.definition['resources'].get(resource)))
