"""Independent expectations for the SDK role table and its generated copies."""
from dataclasses import replace
import unittest

from tooling import role_tables, roles


class RolePolicy(unittest.TestCase):
    def test_generated_permissions_are_current(self):
        for path, expected in role_tables.tables():
            with self.subTest(file=path.name):
                self.assertTrue(path.read_text(encoding='utf-8') == expected,
                                f'Run python -m tooling.role_tables to update {path.name}')

    def test_preset_family_is_independent_of_track_control(self):
        expected = dict(synth='instrument', drum='instrument', sample='instrument',
                        player=None, effect=None, controller='aux')
        self.assertEqual({name: rule.presets for name, rule in roles.ROLES.items()}, expected)
        other = replace(roles.ROLES['effect'], presets=roles.PresetKind.AUX)
        self.assertEqual(other.kit_permissions()['presets'], 'aux')
        self.assertNotIn('trackControl', other.resources(2))
        self.assertNotIn('auxTrack', other.kit_permissions()['services'])

    def test_resource_permissions_by_role_and_sdk(self):
        # SDK 1 and SDK 2 share storage rules. SDK 2 moves trackControl to its own role.
        voice = 'voiceBytes voiceAlignment voiceCapacity sharedBytes outputPeakQ31 display'
        required = dict(synth=voice, drum=voice + ' modelCount', sample='voiceCapacity',
                        player='', effect='', controller=voice + ' trackControl')
        optional = dict(
            synth='outputGainDb stereoOutput releaseCallback trackStage autoPortamento notePriority',
            drum='outputGainDb modelGroups chokeSameKey padMix padControls parameterEdit modelEdit '
                 'padVolume padRandom ampEnvelope trackEnvelope tonePitch',
            sample='outputGainDb sampleAnalysis chokeSameKey padSettings drumControls stereoOutput '
                   'sliceTiming extraShiftPresses padReleaseMask display stockShift',
            effect='bufferBytes transport display busShift tailFrames',
            player='display trackInstrument controlUpdates lifecycle saveShift shiftButtons projectState '
                   'patternLoop globalState runAfterReset encoderTurns projectStateBytes stateExtraBytes '
                   'noteSource tonePitch',
            controller='',
        )
        self.assertCountEqual(required, roles.KINDS)
        names = set(' '.join([*required.values(), *optional.values()]).split())
        names.update(('deviceSeed', 'deviceIdentity', 'romFloat', 'edit_notes', 'unknown'))
        for major in (1, 2):
            for role in required:
                base = dict.fromkeys(required[role].split(), 1)
                if role == 'controller':
                    base['trackControl'] = {'aux': [12]}
                    if major == 1:
                        with self.assertRaisesRegex(ValueError, 'SDK 2'):
                            roles.check_role({'resources': base}, role, (1, 47))
                        continue
                allowed = set(optional[role].split()) | {'deviceIdentity', 'romFloat'}
                if major == 2:
                    allowed.add('deviceSeed')
                    if role == 'synth':
                        allowed.add('transport')
                elif role == 'synth':
                    allowed.add('trackControl')
                for name in names:
                    # Check permission separately from field types and dependent values.
                    resources = base.copy()
                    if name in base:
                        del resources[name]
                    else:
                        resources[name] = 1
                    with self.subTest(major=major, role=role, resource=name):
                        if name in allowed:
                            roles.check_role({'resources': resources}, role, (major, 0))
                        else:
                            with self.assertRaises(ValueError):
                                roles.check_role({'resources': resources}, role, (major, 0))
