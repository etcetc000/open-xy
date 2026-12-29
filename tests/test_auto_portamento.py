"""Exercise the native AUTO boundary and pin its stock 1.2.1 splices."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from test_players import HOST_CXX, ROOT
from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.firmware import absolute_target, active_services, decode_branch, hook_instruction, hook_symbol, hook_target, patch_active
from tooling.formats import ldr, mapped_offset, sha
from tooling.pipeline import config


class AutoPortamento(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_audio_lifecycle_and_rc_pitch(self):
        platform = ROOT / 'sdk/platform/opxy-1.2.1'
        with tempfile.TemporaryDirectory(prefix='auto-portamento-') as name:
            folder = Path(name)
            # Run the actual unit, intercepting only its absolute stock accesses.
            stock = (platform / 'runtime/Stock.hpp').read_text(encoding='utf-8')
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
            shutil.copyfile(platform / 'synth/AutoPortamento.cpp', folder / 'AutoPortamento.cpp')
            binary = folder / ('fixture.exe' if os.name == 'nt' else 'fixture')
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(folder),
                       '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                       str(ROOT / 'tests/fixtures/auto_portamento.cpp'), str(platform / 'player/ToneVoices.cpp'),
                       '-o', str(binary)]
            for args in (command, [str(binary)]):
                result = subprocess.run(args, capture_output=True, text=True, timeout=15)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_pitch_dispatch(self):
        profile = config()
        sites = {0x8d50e954: 'note_on', 0x8d51acf4: 'target', 0x8d51adf2: 'retune', 0x8d51aed6: 'start'}
        shared = {int(p['address'], 16): p for p in profile['patches'] if p.get('service') == 'pitch_events'}
        self.assertEqual(shared.keys(), sites.keys())
        for address, hook in shared.items():
            self.assertFalse(patch_active(hook, active_services(profile, ['synth'])))
            tone = active_services(profile, ['tonePitch'])
            self.assertTrue(patch_active(hook, tone))
            self.assertEqual(hook_symbol(hook, tone), hook['symbol'])
            for users in (['autoPortamento'], ['autoPortamento', 'tonePitch']):
                services = active_services(profile, users)
                self.assertTrue(patch_active(hook, services))
                self.assertEqual(hook_symbol(hook, services), 'sdk_auto_portamento_' + sites[address])

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Private stock input not supplied')
    def test_preimages_preserve_voice_and_bend_paths(self):
        profile = config()
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), profile['stock_sha256'])
        records = ldr(data)
        sites = {
            0x8d51e268: ('release_hook', '00e80000e505', False, None),
            0x8d51e30c: ('return_hook', '010c2710', True, None),
            0x8d51a820: ('new', '00e80000e505', False, None),
            0x8d51ad04: ('retrigger', '00e80000e505', False, None),
            0x8d51c808: ('repatch', '00e80000eb05', False, None),
            0x8d51cd8c: ('stop', '00e80000eb05', False, None),
            0x11a09398: ('step_hook', 'ffe35cff82ce05c0b9ac0000', True, 0x11a09250),
        }
        service = 'auto_portamento'
        patches = {int(p['address'], 16): p for p in profile['patches'] if p.get('service') == service}
        self.assertEqual(set(patches), set(sites))
        services = active_services(profile, ['synth', 'autoPortamento'])
        plain = active_services(profile, ['synth'])
        module = profile['module_base']
        for site, (handler, preimage, call, target) in sites.items():
            with self.subTest(address=hex(site)):
                expected = bytes.fromhex(preimage)
                offset = mapped_offset(records, site, len(expected))
                patch = patches[site]
                self.assertEqual(offset, int(patch['file_offset'], 16))
                self.assertEqual(data[offset:offset + len(expected)], expected)
                self.assertEqual((patch['before'], patch['symbol'], patch['call'], patch['length']),
                                 (preimage, 'sdk_auto_portamento_' + handler, call, len(expected)))
                if target is not None:
                    self.assertEqual(decode_branch(site, expected[:4]), (target, True))
                self.assertEqual(hook_target(patch, hook_instruction(patch, module)), (module, call))
                self.assertTrue(patch_active(patch, services))
                self.assertFalse(patch_active(patch, plain))
        untouched = {
            0x8d51dd7e: '284f03da030888ba0000',  # track stride and audio held-vector base
            0x8d51dd94: '03c8001849ac89a0',  # begin/end (+4/+8)
            0x8d51ddf0: '000c82ce00c4f8a10000cd18',  # an existing pitch skips the append
            0x8d51e08e: '28936db0aeb0a1a009324132616c1108a1bc',  # write a new record at end
            0x8d51e1f8: 'b8a0000c0718aeb003c80018a0b96db02893656ca5bcf72d',  # alternate append
            0x8d51de1e: '080c23e1ff000418100cf9a01906',  # both modes select wildcard lookup
            0x8d51de5a: '110c010282ce07c4f2b0000082ce04c2b1b1000076b135b1ffe349e7',  # legato flag in reuse arg 7
            0x8d51c8dc: '88e465000108f713060c051888e470000608171888e466000208ed13',  # queued lane; tag=0 uses exact search
            0x8d51c8f8: '3d080c181d08e91388e45100000ce51f',  # exact lookup, unlike wildcard, requires gate
            # Shift later records down verbatim; removing a key preserves the others' chronology.
            0x8d51e2b4: '606c42081018c0e00d00039003c800180b92039003c800180b9203900b9242080218f22faba0a367abb0',
            0x8d51e300: '090c0318110c2b10',  # both mono and legato can return to held
            0x8d51e308: '89e44e00',  # original normal-synth flag and original return scan
            0x8d51e31e: '82ce07c07ca14ba082ce06c234b18ca003c8001875b10a99b2bdf3b0f4b1ffe344fd',
            0x8d51e35c: 'ffe3e6e2',  # stock release edge
            0x8d51ad16: '070c82ce02c8b6a30000a9e4550005100d0803102fe41600',  # zero token inherits
            # Reuse must accept the live gate, track, token, and engine before skipping the fade.
            0x8d51ad30: 'aae44e00020c0a6017100d081510030c1318a9e45100010c0f1829e416000f080b10',
            0x8d51ad52: '08dab011481d000029e44500485e0a9111081202020c4418',
            0x8d51a840: 'aae656000b6022e10810a9e655000ace16026bb20000abe62800abe64c00abe65100',  # fresh gate is queued
            0x8d51ad6a: '306068b2e8b3',  # a reused voice fades in stage 6 before starting its new key
            0x8d51adf0: '71a3ffe33ffed72f',  # setup then jump back to publish note/gate, bypassing fade
            0x8d51adae: 'abe65000aae65100',
            0x8d51adc6: 'ade66500ace666002fe61a00',  # stock publishes the incoming lane
            0x8d51ae14: '00de0204c4300000a1e45500',  # stock copies incoming lane to active fields at start
            0x8d51aeb6: 'ffe3ee5f',  # factory only on start path
            0x8d51aec4: 'a1e450000730026007604b5e0b9123e64500ffe3cdfd',  # published key and cached engine before pitch setup
            0x8d51b1ae: '6000',  # synth start vtable call
            0x8d51b056: 'a7e64c0027e62300a0e64d00a0e64f00',  # finished start arms the first-render flag
            0x8d51b0b2: 'a7e64c0027e6230021e64a00a0e64d00a0e64f00',  # same for the alternate mix branch
            0x8d51b218: '8ae45100020c25180299020c0a18',  # closed queued gate is discarded
            0x11a09f3a: '04cc1b46b9ac00008be64d001a2a',  # renderer clears that flag before pitch update
            0x8d51a95e: 'c1ad6100afe65100',  # synth release then clear gate
            0x8d51c986: 'ffe3bff1',  # retune invokes reuse without an audio note-on
            0x8d51acc2: '050c02105ea3',  # true forced flag bypasses stock M2 amount
            0x8d51a6de: '07da0308ccb90000',  # stock history base
            0x8d51a6fa: 'abe61200a9e61100415e03c800180891f5a3000c071800da470114ae0000850802100e93',
            # The initializer copies its seed into both unbent current and the interpolation origin.
            0x8d51a776: '595e82ce00ca09910000b10882ce094069b0000082cef9050b910000020604cc0160ebb00000',
            0x8d51a7d6: 'afe61000a8b0595e4d93',  # type, step and stock history-owner registration
            0x11a09262: '82e41000020c4010',  # type!=0 branches to signed clamp, not M2
            0x11a092ae: '02da03080cba0000',  # stock history owner base
            0x11a092bc: '0a9102080818',  # history publication is conditional; advancing the voice is not
            0x11a092e8: '03c8001881a042a0',  # stock update reads step+current
            0x11a09390: '21e174000e500c30',  # voice +0x74 and audio words passed to step
            0x11a093ae: '00de518df0a90000',  # wheel read/calculation stays after smoother
            0x11a093d0: '10e41e00',  # stock loads smoothed pitch into the bend multiply
            0x11a093de: '09da9011002c0000',  # bend-adjusted pitch buffer and interpolation
            0x11a093e6: '01e4200004c40160304dc1e00200',  # first buffer interpolates from voice+0x80
            0x11a09f18: '0a6089e4500000de518d70aa0000',  # forced refresh passes R2=1
        }
        for site, preimage in untouched.items():
            with self.subTest(untouched=hex(site)):
                before = bytes.fromhex(preimage)
                offset = mapped_offset(records, site, len(before))
                self.assertEqual(data[offset:offset + len(before)], before)
                self.assertFalse(any(site < a + p['length'] and a < site + len(before) for a, p in patches.items()))
        offset = mapped_offset(records, 0x11a093d4, 8)
        self.assertEqual(absolute_target(data[offset:offset + 8]), 0x8d5ba68c)
