"""Encrypted site bundles: sealing against a site kit, the splice, and reserved machine numbers."""
import base64
import contextlib
import copy
import io
import hashlib
import json
from pathlib import Path
import subprocess
import struct
import tempfile
import unittest

from tooling import browser_kit, site_bundle
from tooling.machines import FIXED_NUMBERS, assign_numbers, reserved_name, site_features, site_reserved

ROOT = Path(__file__).resolve().parents[1]
UNLOCK = b'a file its user owns\x00\xff' * 3
SALT, IV = bytes(range(32)), bytes(range(100, 112))


def elf(*defined, imports=()):
    """A tiny Blackfin relocatable object defining each global in `defined`, then importing each in `imports` (as
    tests/test_browser_kit.mjs elf), base64."""
    defined = defined or ('entry',)
    names = (*defined, *imports)
    symtab = 56
    strtab = symtab + 16 * (len(names) + 1)
    strings = b'\0' + b'\0'.join(n.encode() for n in names) + b'\0'
    section_names = b'\0.text\0.symtab\0.strtab\0.shstrtab\0'
    at = strtab + 1 + len(strings)
    table = max(128, (at + len(section_names) - 1 + 3) & ~3)
    data = bytearray(table + 5 * 40)
    data[0:7] = bytes([127, 69, 76, 70, 1, 1, 1])
    struct.pack_into('<HHI', data, 16, 1, 106, 1)
    struct.pack_into('<I', data, 32, table)
    struct.pack_into('<H', data, 40, 52)
    struct.pack_into('<HHHH', data, 46, 40, 5, 4, 0)
    struct.pack_into('<H', data, 50, 4)
    data[52:56] = bytes([0, 96, 16, 0])
    name = 1
    for i, n in enumerate(names):
        entry = symtab + 16 * (i + 1)
        if i < len(defined):
            struct.pack_into('<IIIBBH', data, entry, name, 0, 4, 0x12, 0, 1)
        else:
            struct.pack_into('<IIIBBH', data, entry, name, 0, 0, 0x10, 0, 0)
        name += len(n) + 1
    data[strtab:strtab + len(strings)] = strings
    data[at:at + len(section_names)] = section_names
    for i, words in ((1, [1, 1, 6, 0, 52, 4, 0, 0, 4, 0]), (2, [7, 2, 0, 0, symtab, 16 * (len(names) + 1), 3, 1, 4, 16]),
                      (3, [15, 3, 0, 0, strtab, len(strings), 0, 0, 1, 0]), (4, [23, 3, 0, 0, at, len(section_names), 0, 0, 1, 0])):
        struct.pack_into('<10I', data, table + i * 40, *words)
    return base64.b64encode(bytes(data)).decode()


def site_kit():
    machines = [dict(id='pluck', prefix='pluck', name='Pluck', kind='synth', origin='official', description='A plucked string',
                     identity=dict(engine=None, page=None))]
    # A service the site's machines turn on (control), and one only a bundle machine's feature does (wisp_service).
    profile = dict(services=dict(control=['synth'], wisp_service=['wispFeature']))
    return dict(format='opxy-browser-kit/1', version='0.0.8', profile=profile,
                profileSource=base64.b64encode(json.dumps(profile).encode()).decode(), fixed=FIXED_NUMBERS, linked=['pluck'],
                machines=machines,
                objects=[dict(name='pluck/voice.o', owner='pluck', bytes=elf('pluck_voice'), sha256='0' * 64),
                         dict(name='sdk/control.o', owner=None, service='control', bytes=elf('sdk_control', imports=['sdk_control_kept_write']),
                              sha256='6' * 64),
                         dict(name='sdk/startup.o', owner=None, bytes=elf('sdk_startup', imports=['stock_startup', 'sdk_machine_records']),
                              sha256='1' * 64),
                         dict(name='sdk/runtime/_divsi3.o', owner=None, runtime=True, bytes=elf('__divsi3'), sha256='7' * 64)],
                notices='OP-XY SDK modules', definitions=dict(stock_startup=0x8d000000),
                serviceFallbacks=dict(control={'sdk_control_kept_write': 'kit_absent'}), hotCode=dict(format='plan', regions=[1]),
                l2=dict(plans=dict(pluck=dict(code=[['pluck/voice.o', '.text.a']])), left={},
                        verdicts={'sdk/startup.o .text 0': ''}))


def combined_kit(site=None):
    kit = copy.deepcopy(site or site_kit())
    kit['machines'] += [dict(id='wisp', prefix='wisp', name='Wisp é', kind='synth', origin='personal', description='',
                             title='Wisp pad', features=['wispFeature'], identity=dict(engine=None, page=None)),
                        dict(id='glint', prefix='glint', name='Glint', kind='effect', origin='personal', description='An effect',
                             identity=dict(effect=None, page=21))]
    at = site_bundle.first_shared(kit['objects'])
    kit['objects'][at:at] = [dict(name='wisp/voice.o', owner='wisp', bytes=elf('wisp_voice'), sha256='2' * 64),
                             dict(name='glint/fx.o', owner='glint', bytes=elf('glint_fx'), sha256='3' * 64)]
    kit['l2']['plans']['wisp'] = dict(code=[['wisp/voice.o', '.text.b']])
    kit['l2']['left']['glint'] = 'not served'
    kit['l2']['verdicts']['wisp/voice.o .text.b 4'] = ''
    kit['notices'] += '\n\nWisp (LICENSE)\n\nMIT'
    kit['linked'] = ['pluck', 'wisp', 'glint']
    # What the SDK adds for them alone: a service unit and a runtime member, a stock address, a fallback.
    kit['objects'][-2:-2] = [dict(name='sdk/wisp_service.o', owner=None, service='wisp_service', bytes=elf('sdk_wisp'),
                                  sha256='4' * 64)]
    kit['objects'].append(dict(name='sdk/runtime/_mul_df.o', owner=None, runtime=True, bytes=elf('__muldf3'), sha256='5' * 64))
    kit['definitions']['stock_wisp_call'] = 0x8d000010
    kit['serviceFallbacks'] = dict(kit['serviceFallbacks'], wisp_service={'sdk_wisp_begin': 'kit_absent'})
    return kit


def site_kit_controls():
    """The drum-kit controls' fallbacks every build has when this site declares the feature (catalog/bundles.json,
    tooling/native.py service_fallbacks), else none."""
    from tooling import native
    return {'kit_controls': dict.fromkeys(native.KIT_CONTROLS_CALLS, 'kit_absent')} if 'kit_controls' in site_features() else {}


def splice_cases():
    """The shared table of bundles both splices refuse (tests/fixtures/site_bundle_splices.json): the site kit, the
    payload, and each case's edits with its message; tests/test_site_bundle_link.mjs runs the same in the browser."""
    table = json.loads((ROOT / 'tests/fixtures/site_bundle_splices.json').read_text(encoding='utf-8'))

    def made(value):
        if isinstance(value, dict):
            out = {k: made(v) for k, v in value.items() if k != 'elf'}
            if 'elf' in value:
                out['bytes'] = elf(*value['elf']['defined'], imports=value['elf']['imports'])
            return out
        return [made(v) for v in value] if isinstance(value, list) else value

    def edited(case):
        kits = dict(site=copy.deepcopy(table['site']), payload=copy.deepcopy(table['payload']))
        for op, path, *value in case['edits']:
            parent = kits
            for key in path[:-1]:
                parent = parent[key]
            if op == 'delete':
                del parent[path[-1]]
            else:
                parent[path[-1]] = value[0]
        return made(kits['site']), made(kits['payload'])
    return edited(dict(edits=[])), [(case['name'], case['message'], *edited(case)) for case in table['refused']]


def node(script, *arguments):
    """Runs a module script with builder/site-bundle.mjs's exports as `b`; its JSON output."""
    source = "import * as b from './builder/site-bundle.mjs'; import {readFileSync} from 'node:fs';\n" + script
    result = subprocess.run(['node', '--input-type=module', '-e', source, *map(str, arguments)], cwd=ROOT,
                            capture_output=True, text=True, encoding='utf-8')
    if result.returncode:
        raise AssertionError(result.stderr)
    return json.loads(result.stdout)


# The builder's unlock: reads the bundle against the site kit, derives the key from the unlock file, opens and
# splices it; prints the spliced kit, the listing and the key, or the error.
UNLOCK_SCRIPT = """
const [kit, bundle, unlock] = process.argv.slice(1).map(path => new Uint8Array(readFileSync(path)));
const site = JSON.parse(new TextDecoder().decode(kit));
try {
  const read = await b.readBundle(site, bundle), key = await b.bundleKey(read, unlock);
  const payload = await b.openBundle(read, key);
  console.log(JSON.stringify({kit: b.spliceBundle(site, payload), listing: read.listing, key: Array.from(key)}));
} catch (error) { console.log(JSON.stringify({error: error.message})); }
"""


def unlock_in_browser(site, data, unlock=UNLOCK):
    with tempfile.TemporaryDirectory() as directory:
        paths = [Path(directory) / name for name in ('kit.json', 'bundle.json', 'unlock')]
        for path, value in zip(paths, (json.dumps(site).encode(), data, unlock)):
            path.write_bytes(value)
        return node(UNLOCK_SCRIPT, *paths)


def sealed(site=None, combined=None, unlock=UNLOCK, tag=None, help=None):
    site = site or site_kit()
    return site_bundle.seal(site, combined or combined_kit(site), unlock, 'your license file', salt=SALT, iv=IV, tag=tag,
                            help=help)


HELP = ['Sign in at https://example.com/account.', 'Download your license file from your account page.']
HELP_CASES = json.loads((ROOT / 'tests/fixtures/site_bundle_help.json').read_text(encoding='utf-8'))['cases']


class CipherTests(unittest.TestCase):
    def test_aes_gcm_and_hkdf_match_published_vectors(self):
        # FIPS 197 C.3 (AES-256), GCM test cases 13 and 14 (McGrew and Viega), RFC 5869 A.1.
        w = site_bundle._expand(bytes(range(32)))
        self.assertEqual(site_bundle._encrypt(w, 0x00112233445566778899aabbccddeeff), 0x8ea2b7ca516745bfeafc49904b496089)
        self.assertEqual(site_bundle.gcm_seal(bytes(32), bytes(12), b'').hex(), '530f8afbc74536b9a963b4f1c4cb738b')
        self.assertEqual(site_bundle.gcm_seal(bytes(32), bytes(12), bytes(16)).hex(),
                         'cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919')
        okm = site_bundle.hkdf(b'\x0b' * 22, bytes(range(13)), bytes(range(0xf0, 0xfa)), 42)
        self.assertEqual(okm.hex(), '3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865')

    def test_open_refuses_a_changed_tag_ciphertext_or_additional_data(self):
        key = bytes(range(32))
        data = site_bundle.gcm_seal(key, IV, b'x' * 40, b'listing')
        self.assertEqual(site_bundle.gcm_open(key, IV, data, b'listing'), b'x' * 40)
        for changed, aad in ((data[:-1] + bytes([data[-1] ^ 1]), b'listing'), (bytes([data[0] ^ 1]) + data[1:], b'listing'),
                             (data, b'listinG'), (data[:15], b'listing')):
            with self.subTest(aad=aad, size=len(changed)), self.assertRaisesRegex(ValueError, 'does not unlock'):
                site_bundle.gcm_open(key, IV, changed, aad)

    def test_the_key_comes_from_the_unlock_file_digest_and_salt(self):
        self.assertEqual(site_bundle.key(UNLOCK, SALT),
                         site_bundle.hkdf(hashlib.sha256(UNLOCK).digest(), SALT, b'opxy-site-bundle/1'))
        self.assertNotEqual(site_bundle.key(UNLOCK, SALT), site_bundle.key(UNLOCK + b'.', SALT))
        self.assertNotEqual(site_bundle.key(UNLOCK, SALT), site_bundle.key(UNLOCK, bytes(32)))


class SealTests(unittest.TestCase):
    def test_controller_listing_preserves_the_sealed_record_kind(self):
        machine = dict(id='auxprobe', name='Aux probe', kind='synth', features=['auxTrack'], description='')
        self.assertEqual(site_bundle.listed(machine)['kind'], 'controller')
        self.assertEqual(machine['kind'], 'synth')
        self.assertEqual(site_bundle.listed(dict(machine, features=['hidePages']))['kind'], 'synth')

    def test_a_bundle_lists_its_machines_and_unseals_to_what_the_combined_kit_adds(self):
        site, combined = site_kit(), combined_kit()
        data = sealed(site, combined)
        document = json.loads(data)
        # What it relies on of the site: the profile and fixed numbers, every SDK object but the runtime member nothing
        # of it calls, and the stock address and fallback those name; and what it adds, which the site must not hold.
        self.assertEqual(document['requires'], dict(
            kit='opxy-browser-kit/1', profile=hashlib.sha256(base64.b64decode(site['profileSource'])).hexdigest(),
            fixed=FIXED_NUMBERS, objects={'sdk/control.o': '6' * 64, 'sdk/startup.o': '1' * 64}, alternatives={},
            definitions=dict(stock_startup=0x8d000000),
            serviceFallbacks=dict(control={'sdk_control_kept_write': 'kit_absent'}), reserved={},
            absent=dict(ids=['glint', 'wisp'], prefixes=['glint', 'wisp'],
                        objects=['glint/fx.o', 'sdk/wisp_service.o', 'wisp/voice.o'], services=['wisp_service'],
                        traits=['wispFeature'], names=['stock_wisp_call'], fallbacks=dict(wisp_service=['sdk_wisp_begin']),
                        l2=dict(plans=['wisp'], left=['glint'], verdicts=['wisp/voice.o .text.b 4'])),
            runtime={'sdk/runtime/_mul_df.o': dict(sha256='5' * 64, names=['__muldf3'])}))
        self.assertEqual(document['machines'], [
            dict(id='wisp', name='Wisp é', kind='synth', description='', title='Wisp pad'),
            dict(id='glint', name='Glint', kind='effect', description='An effect')])
        self.assertEqual({k: v for k, v in document['unlock'].items() if k != 'wraps'},
                         dict(kind='file-sha256', label='your license file', salt=base64.b64encode(SALT).decode()))
        self.assertEqual(len(document['unlock']['wraps']), 1)
        self.assertEqual(document['title'], 'Wisp é, Glint')
        public, payload = site_bundle.unseal(data, UNLOCK)
        self.assertEqual(public, {k: v for k, v in document.items() if k not in ('iv', 'payload')})
        self.assertEqual([m['id'] for m in payload['machines']], ['wisp', 'glint'])
        self.assertEqual([o['name'] for o in payload['objects']], ['wisp/voice.o', 'glint/fx.o'])
        self.assertEqual(payload['l2'], dict(plans=dict(wisp=combined['l2']['plans']['wisp']), left=dict(glint='not served'),
                                             verdicts={'wisp/voice.o .text.b 4': ''}))
        self.assertEqual(payload['notices'], '\n\nWisp (LICENSE)\n\nMIT')
        self.assertEqual([(e['at'], e['object']['name']) for e in payload['shared']],
                         [(1, 'sdk/wisp_service.o'), (4, 'sdk/runtime/_mul_df.o')])
        self.assertEqual(payload['definitions'], dict(stock_wisp_call=0x8d000010))
        self.assertEqual(payload['serviceFallbacks'], dict(wisp_service={'sdk_wisp_begin': 'kit_absent'}))
        # The splice is the combined kit, less the machines its own package linked.
        spliced = site_bundle.splice(site, payload)
        self.assertEqual({k: v for k, v in spliced.items() if k != 'linked'},
                         {k: v for k, v in combined.items() if k != 'linked'})
        self.assertEqual(spliced['linked'], ['pluck'])

    def test_the_unlock_file_its_bytes_and_its_listing_are_all_checked(self):
        data = sealed()
        with self.assertRaisesRegex(ValueError, 'does not unlock'):
            site_bundle.unseal(data, UNLOCK + b'.')
        document = json.loads(data)
        for change in (dict(title='Other'), dict(requires=dict(document['requires'], objects={})),
                       dict(machines=document['machines'][:1])):
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, 'does not unlock'):
                site_bundle.unseal(json.dumps(dict(document, **change)).encode(), UNLOCK)

    def test_a_bundle_is_refused_when_the_combined_kit_changes_the_sites_own_parts(self):
        site = site_kit()
        changed = 'The combined kit is not the site kit with these machines added'
        for name, change, message in (
                ('SDK objects', lambda k: next(o for o in k['objects'] if o['name'] == 'sdk/startup.o').update(sha256='9' * 64),
                 changed),
                ('hot-code plan', lambda k: k['hotCode'].update(regions=[2]), changed),
                ('a site machine', lambda k: k['machines'][0].update(description='Other'), changed),
                ('a site plan', lambda k: k['l2']['plans']['pluck'].update(code=[]), changed),
                ('a site verdict', lambda k: k['l2']['verdicts'].update({'sdk/startup.o .text 0': 'escapes'}), changed),
                ('an extension', lambda k: k.update(extensions=[dict(id='other')]), changed),
                ('a stock address', lambda k: k['definitions'].update(stock_startup=1), changed),
                ('a fallback', lambda k: k['serviceFallbacks']['control'].update(sdk_control_kept_write='other'), changed),
                ('an SDK unit without a service', lambda k: k['objects'].insert(-1, dict(name='sdk/extra.o', owner=None)),
                 'The combined kit adds SDK objects a bundle cannot carry (neither a service unit nor a runtime member)'
                 ': sdk/extra.o')):
            combined = combined_kit(site)
            change(combined)
            with self.subTest(name):
                with self.assertRaises(ValueError) as refused:
                    sealed(site, combined)
                self.assertEqual(str(refused.exception).split(';')[0], message)

    def test_a_bundle_adds_machines_after_the_sites(self):
        site = site_kit()
        with self.assertRaisesRegex(ValueError, 'adds no machines'):
            sealed(site, copy.deepcopy(site))
        combined = combined_kit(site)
        combined['machines'] = combined['machines'][1:] + combined['machines'][:1]
        with self.assertRaisesRegex(ValueError, 'already one of'):
            sealed(site, combined)

    def test_a_bundle_requires_what_its_machines_link_at_any_depth(self):
        # A bundle machine calling a site runtime member, which calls a site service's entry point that falls back,
        # and a stock address: each is required, and so are the numbers the site reserves for it.
        site, combined = site_kit(), combined_kit()
        for kit in (site, combined):
            at = next(i for i, o in enumerate(kit['objects']) if o['name'] == 'sdk/runtime/_divsi3.o')
            kit['objects'][at]['bytes'] = elf('__divsi3', imports=['sdk_tap', 'stock_tap'])
            kit['definitions']['stock_tap'] = 0x8d000020
            kit['serviceFallbacks']['tap'] = dict(sdk_tap='kit_absent')
            kit['reserved'] = [dict(machine=reserved_name('wisp'), numbers=dict(engine=250, page=250)),
                               dict(machine=reserved_name('other'), numbers=dict(engine=249, page=249))]
        next(o for o in combined['objects'] if o['name'] == 'wisp/voice.o')['bytes'] = elf('wisp_voice', imports=['__divsi3'])
        requires = json.loads(sealed(site, combined))['requires']
        self.assertEqual(requires['objects']['sdk/runtime/_divsi3.o'], '7' * 64)
        self.assertEqual(requires['definitions'], dict(stock_startup=0x8d000000, stock_tap=0x8d000020))
        self.assertEqual(requires['serviceFallbacks'], dict(control={'sdk_control_kept_write': 'kit_absent'},
                                                            tap=dict(sdk_tap='kit_absent')))
        self.assertEqual(requires['reserved'], {reserved_name('wisp'): dict(engine=250, page=250)})

    def test_listing_text_is_bounded_and_printable(self):
        for title in ('', 'x' * 81, 'tab\there'):
            with self.subTest(title=title), self.assertRaisesRegex(ValueError, 'printable'):
                site_bundle.seal(site_kit(), combined_kit(), UNLOCK, 'label', title=title, salt=SALT, iv=IV)
        for tag in ('', 'x' * 17, 'tab\there'):
            with self.subTest(tag=tag), self.assertRaisesRegex(ValueError, 'The bundle tag must be 1 to 16 printable'):
                sealed(tag=tag)

    def test_a_listing_may_carry_a_short_tag_which_the_cipher_covers(self):
        self.assertNotIn('tag', json.loads(sealed()))
        document = json.loads(sealed(tag='Wisps'))
        self.assertEqual(document['tag'], 'Wisps')
        public, _payload = site_bundle.unseal(sealed(tag='Wisps'), UNLOCK)
        self.assertEqual(public['tag'], 'Wisps')
        with self.assertRaisesRegex(ValueError, 'does not unlock'):
            site_bundle.unseal(json.dumps(dict(document, tag='Other')).encode(), UNLOCK)
        # The tag shown: the catalog entry's, else the listing's, else the listing's title.
        self.assertEqual(site_bundle.bundle_tag(dict(tag='Site'), public), 'Site')
        self.assertEqual(site_bundle.bundle_tag({}, public), 'Wisps')
        self.assertEqual(site_bundle.bundle_tag({}, json.loads(sealed())), 'Wisp é, Glint')

    def test_an_unlock_may_carry_help_which_the_cipher_covers(self):
        self.assertNotIn('help', json.loads(sealed())['unlock'])
        document = json.loads(sealed(help=HELP))
        self.assertEqual(document['unlock']['help'], HELP)
        public, payload = site_bundle.unseal(sealed(help=HELP), UNLOCK)
        self.assertEqual(public['unlock']['help'], HELP)
        self.assertEqual(payload, site_bundle.unseal(sealed(), UNLOCK)[1])
        changed = json.loads(json.dumps(document))
        changed['unlock']['help'] = HELP[:1]
        with self.assertRaisesRegex(ValueError, 'does not unlock'):
            site_bundle.unseal(json.dumps(changed).encode(), UNLOCK)
        # Help the tooling would not seal is refused before the key is tried.
        changed['unlock']['help'] = ['line\nbreak']
        with self.assertRaisesRegex(ValueError, 'Unsupported site bundle'):
            site_bundle.unseal(json.dumps(changed).encode(), UNLOCK)

    def test_unlock_help_is_bounded_plain_text(self):
        # (seal's help=None is no help: the table's null is a listing that names help as null, checked below.)
        for case in (c for c in HELP_CASES if c['help'] is not None):
            with self.subTest(help=case['help']):
                if case['ok']:
                    self.assertEqual(json.loads(sealed(help=case['help']))['unlock']['help'], case['help'])
                else:
                    with self.assertRaisesRegex(ValueError, 'unlock help'):
                        sealed(help=case['help'])

    def test_seal_takes_help_steps_in_order(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            site, combined = site_kit(), combined_kit()
            for name, value in (('site.json', site), ('combined.json', combined)):
                (folder / name).write_text(json.dumps(value), encoding='utf-8')
            (folder / 'unlock').write_bytes(UNLOCK)
            common = ['seal', '--site', str(folder / 'site.json'), '--combined', str(folder / 'combined.json'),
                      '--unlock', str(folder / 'unlock'), '--label', 'your license file', '--out', str(folder / 'out')]
            with contextlib.redirect_stdout(io.StringIO()):
                site_bundle.main([*common, '--name', 'helped', *(a for step in HELP for a in ('--help-step', step))])
                site_bundle.main([*common, '--name', 'plain'])
            public, _payload = site_bundle.unseal((folder / 'out/helped.json').read_bytes(), UNLOCK)
            self.assertEqual(public['unlock']['help'], HELP)
            self.assertNotIn('help', site_bundle.unseal((folder / 'out/plain.json').read_bytes(), UNLOCK)[0]['unlock'])
            with contextlib.redirect_stderr(io.StringIO()) as error, self.assertRaises(SystemExit):
                site_bundle.main([*common, '--name', 'long', '--help-step', 'x' * 301])
            self.assertIn('unlock help step', error.getvalue())


class BrowserTests(unittest.TestCase):
    def test_the_builder_opens_a_seal_with_webcrypto_and_splices_it_as_python_does(self):
        site, combined = site_kit(), combined_kit()
        data = sealed(site, combined)
        result = unlock_in_browser(site, data)
        self.assertNotIn('error', result)
        self.assertEqual(bytes(result['key']), site_bundle.key(UNLOCK, SALT))
        _public, payload = site_bundle.unseal(data, UNLOCK)
        self.assertEqual(result['kit'], site_bundle.splice(site, payload))
        self.assertEqual(result['listing'], json.loads(site_bundle.canonical(_public)))

    def test_the_builder_refuses_a_wrong_file_another_site_or_a_changed_listing(self):
        site = site_kit()
        data = sealed(site)
        self.assertEqual(unlock_in_browser(site, data, UNLOCK + b'.'), dict(error='This file does not unlock these machines.'))
        changed = copy.deepcopy(site)
        next(o for o in changed['objects'] if o['name'] == 'sdk/startup.o')['sha256'] = '9' * 64
        self.assertEqual(unlock_in_browser(changed, data), dict(error='This bundle was made for another release of this site.'))
        document = json.loads(data)
        changed = json.dumps(dict(document, title='Changed')).encode()
        self.assertEqual(unlock_in_browser(site, changed), dict(error='This file does not unlock these machines.'))

    def test_the_builder_reads_a_tag_and_shows_the_tag_the_tooling_names(self):
        site = site_kit()
        cases = [(entry, tag) for entry in ({}, dict(tag='Site')) for tag in (None, 'Wisps')]
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for i, (_entry, tag) in enumerate(cases):
                path = Path(directory) / f'{i}.json'
                path.write_bytes(sealed(site, tag=tag))
                paths.append(path)
            kit = Path(directory) / 'kit.json'
            kit.write_text(json.dumps(site), encoding='utf-8')
            shown = node('''
const [kit, entries, ...paths] = process.argv.slice(1), site = JSON.parse(readFileSync(kit, 'utf8'));
console.log(JSON.stringify(await Promise.all(paths.map(async (path, i) =>
  b.bundleTag({...JSON.parse(entries)[i], ...await b.readBundle(site, new Uint8Array(readFileSync(path)))})))));
''', kit, json.dumps([entry for entry, _tag in cases]), *paths)
        self.assertEqual(shown, [site_bundle.bundle_tag(entry, json.loads(sealed(site, tag=tag))) for entry, tag in cases])
        self.assertEqual(shown, ['Wisp é, Glint', 'Wisps', 'Site', 'Site'])
        # A tagged bundle unlocks in the browser as any other.
        self.assertNotIn('error', unlock_in_browser(site, sealed(site, tag='Wisps')))

    def test_the_builder_refuses_a_listing_tag_the_tooling_cannot_seal(self):
        site = site_kit()
        document = json.loads(sealed(site))
        for tag in ('', 'x' * 17, 'tab\there', 7):
            with self.subTest(tag=tag):
                self.assertEqual(unlock_in_browser(site, json.dumps(dict(document, tag=tag)).encode()),
                                 dict(error='Unsupported site bundle'))

    def test_the_builder_and_the_tooling_take_the_same_listing_text(self):
        # The shared table: a title, unlock label or tag the tooling seals is one the builder reads, and the other way.
        cases = json.loads((ROOT / 'tests/fixtures/site_bundle_text.json').read_text(encoding='utf-8'))['cases']
        limits = dict(title=site_bundle.TEXT_LIMITS['title'], label=site_bundle.TEXT_LIMITS['label'],
                      tag=site_bundle.TEXT_LIMITS['tag'])

        def sealed_by_tooling(part, value):
            try:
                return bool(site_bundle.text(value, limits[part], part))
            except ValueError:
                return False

        site = site_kit()
        document = json.loads(sealed(site))
        listings = []
        for case in cases:
            for part in limits:
                changed = json.loads(json.dumps(document))
                if part == 'label':
                    changed['unlock']['label'] = case['text']
                else:
                    changed[part] = case['text']
                listings.append(changed)
        with tempfile.TemporaryDirectory() as directory:
            kit, listed = Path(directory) / 'kit.json', Path(directory) / 'listings.json'
            kit.write_text(json.dumps(site), encoding='utf-8')
            listed.write_text(json.dumps(listings), encoding='utf-8')
            read = node('''
const [kit, listed] = process.argv.slice(1), site = JSON.parse(readFileSync(kit, 'utf8'));
console.log(JSON.stringify(await Promise.all(JSON.parse(readFileSync(listed, 'utf8')).map(async listing => {
  try { await b.readBundle(site, new TextEncoder().encode(JSON.stringify(listing))); return true; }
  catch (error) { if (error.message !== 'Unsupported site bundle') throw error; return false; }
}))));''', kit, listed)
        self.assertEqual(len(read), len(cases) * len(limits))
        answers = iter(read)
        for case in cases:
            for part in limits:
                builder = next(answers)
                with self.subTest(part=part, text=case['text']):
                    self.assertEqual(sealed_by_tooling(part, case['text']), case['ok'][part])
                    self.assertEqual(builder, case['ok'][part])

    def test_the_builder_unlocks_a_bundle_with_help_and_reads_one_without(self):
        site = site_kit()
        helped = unlock_in_browser(site, sealed(site, help=HELP))
        self.assertNotIn('error', helped)
        self.assertEqual(helped['listing']['unlock']['help'], HELP)
        plain = unlock_in_browser(site, sealed(site))
        self.assertNotIn('error', plain)
        self.assertNotIn('help', plain['listing']['unlock'])
        # Another key beside help is still refused.
        document = json.loads(sealed(site))
        document['unlock']['hint'] = 'x'
        self.assertEqual(unlock_in_browser(site, json.dumps(document).encode()), dict(error='Unsupported site bundle'))
        self.assertFalse(site_bundle.valid_unlock(document['unlock']))

    def test_the_builder_reads_a_listing_whose_payload_is_megabytes(self):
        # The listing's number check scans the whole file: a payload string of megabytes (a bundle with grayscale
        # designs) is read, and a fraction beside it is still refused.
        site = site_kit()
        document = json.loads(sealed(site))
        document['payload'] = 'A' * 12_000_000
        fraction = json.loads(json.dumps(document))
        fraction['requires']['objects'] = 1.5
        with tempfile.TemporaryDirectory() as directory:
            kit, listed = Path(directory) / 'kit.json', Path(directory) / 'listings.json'
            kit.write_text(json.dumps(site), encoding='utf-8')
            listed.write_text(json.dumps([document, fraction]), encoding='utf-8')
            read = node('''
const [kit, listed] = process.argv.slice(1), site = JSON.parse(readFileSync(kit, 'utf8'));
console.log(JSON.stringify(await Promise.all(JSON.parse(readFileSync(listed, 'utf8')).map(async listing => {
  try { await b.readBundle(site, new TextEncoder().encode(JSON.stringify(listing))); return true; }
  catch (error) { return error.message; }
}))));''', kit, listed)
        self.assertEqual(read, [True, 'Unsupported site bundle'])

    def test_the_builder_refuses_a_listing_its_number_scan_cannot_finish(self):
        # Millions of escapes in one string exhaust the regular expression engine's stack: the listing is refused as
        # unsupported, not left to fail with the engine's own error.
        site = site_kit()
        document = json.loads(sealed(site))
        document['payload'] = '\n' * 5_000_000
        with tempfile.TemporaryDirectory() as directory:
            kit, listed = Path(directory) / 'kit.json', Path(directory) / 'listing.json'
            kit.write_text(json.dumps(site), encoding='utf-8')
            listed.write_text(json.dumps(document), encoding='utf-8')
            read = node('''
const [kit, listed] = process.argv.slice(1), site = JSON.parse(readFileSync(kit, 'utf8'));
try { await b.readBundle(site, new Uint8Array(readFileSync(listed))); console.log(JSON.stringify(true)); }
catch (error) { console.log(JSON.stringify(error.message)); }''', kit, listed)
        self.assertEqual(read, 'Unsupported site bundle')

    def test_the_builder_and_the_tooling_take_the_same_unlock_help(self):
        site = site_kit()
        document = json.loads(sealed(site))
        listings = []
        for case in HELP_CASES:
            changed = json.loads(json.dumps(document))
            changed['unlock']['help'] = case['help']
            listings.append(changed)
        with tempfile.TemporaryDirectory() as directory:
            kit, listed = Path(directory) / 'kit.json', Path(directory) / 'listings.json'
            kit.write_text(json.dumps(site), encoding='utf-8')
            listed.write_text(json.dumps(listings), encoding='utf-8')
            read = node('''
const [kit, listed] = process.argv.slice(1), site = JSON.parse(readFileSync(kit, 'utf8'));
console.log(JSON.stringify(await Promise.all(JSON.parse(readFileSync(listed, 'utf8')).map(async listing => {
  try { await b.readBundle(site, new TextEncoder().encode(JSON.stringify(listing))); return true; }
  catch (error) { if (error.message !== 'Unsupported site bundle') throw error; return false; }
}))));''', kit, listed)
        self.assertEqual(len(read), len(HELP_CASES))
        for case, builder in zip(HELP_CASES, read):
            with self.subTest(help=case['help']):
                self.assertEqual(site_bundle.valid_unlock(dict(document['unlock'], help=case['help'])), case['ok'])
                self.assertEqual(builder, case['ok'])

    def test_kept_keys_are_by_salt_bounded_and_forgotten(self):
        result = node("""
const store = new Map(), storage = {getItem: k => store.get(k) ?? null, setItem: (k, v) => store.set(k, v)};
const bundle = salt => ({listing: {unlock: {salt}}});
const key = n => new Uint8Array(32).fill(n);
const kept = [];
b.rememberBundleKey(storage, bundle('a'), key(1));
kept.push(Array.from(b.keptBundleKey(storage, bundle('a'))));
b.forgetBundleKey(storage, bundle('a'));
kept.push(b.keptBundleKey(storage, bundle('a')));
for (let n = 0; n < 20; n++) b.rememberBundleKey(storage, bundle('s' + n), key(n));
const count = Object.keys(JSON.parse(store.get('opxy-site-bundle-keys'))).length;
const refused = b.rememberBundleKey({getItem: () => null, setItem: () => { throw new Error('blocked'); }}, bundle('a'), key(1));
console.log(JSON.stringify({kept, count, oldest: b.keptBundleKey(storage, bundle('s0')), refused}));
""")
        self.assertEqual(result, dict(kept=[[1] * 32, None], count=16, oldest=None, refused=False))


OTHER_BUILD = b'another build of the file its user owns' * 2


def second_format(data, unlock=UNLOCK):
    """A bundle as the second format sealed it: no wrapped keys, the payload sealed under the unlock file's key."""
    public, payload = site_bundle.unseal(data, unlock)
    public = dict(public, format='opxy-site-bundle/2', unlock={k: v for k, v in public['unlock'].items() if k != 'wraps'})
    sealed_ = site_bundle.gcm_seal(site_bundle.key(unlock, SALT), IV, site_bundle.canonical(payload),
                                   site_bundle.canonical(public))
    return json.dumps(dict(public, iv=base64.b64encode(IV).decode(), payload=base64.b64encode(sealed_).decode())).encode()


class UnlockFileTests(unittest.TestCase):
    """A bundle sealed to several builds of its unlock file: a random content key, wrapped once for each."""

    def test_any_accepted_build_unlocks_it_and_no_other_file_does(self):
        site = site_kit()
        data = site_bundle.seal(site, combined_kit(site), [UNLOCK, OTHER_BUILD], 'your license file', salt=SALT, iv=IV)
        document = json.loads(data)
        self.assertEqual(document['format'], 'opxy-site-bundle/3')
        wraps = document['unlock']['wraps']
        self.assertEqual((len(wraps), wraps), (2, sorted(wraps)))
        payloads = [site_bundle.unseal(data, unlock) for unlock in (UNLOCK, OTHER_BUILD)]
        self.assertEqual(payloads[0], payloads[1])
        with self.assertRaisesRegex(ValueError, 'does not unlock'):
            site_bundle.unseal(data, UNLOCK + b'.')
        # The builder opens it with either build, and refuses any other file as a wrong one.
        for unlock in (UNLOCK, OTHER_BUILD):
            with self.subTest(unlock=unlock[:12]):
                result = unlock_in_browser(site, data, unlock)
                self.assertNotIn('error', result)
                self.assertEqual(bytes(result['key']), site_bundle.key(unlock, SALT))
                self.assertEqual(result['kit'], site_bundle.splice(site, payloads[0][1]))
        self.assertEqual(unlock_in_browser(site, data, UNLOCK + b'.'), dict(error='This file does not unlock these machines.'))
        # A changed wrapped key changes the listing, which the payload's tag covers.
        changed = json.dumps(dict(document, unlock=dict(document['unlock'], wraps=[wraps[1]]))).encode()
        for unlock in (UNLOCK, OTHER_BUILD):
            with self.subTest(changed=unlock[:12]), self.assertRaisesRegex(ValueError, 'does not unlock'):
                site_bundle.unseal(changed, unlock)
            self.assertEqual(unlock_in_browser(site, changed, unlock), dict(error='This file does not unlock these machines.'))

    def test_the_listing_holds_nothing_of_the_files_but_the_wrapped_keys(self):
        data = site_bundle.seal(site_kit(), combined_kit(), [UNLOCK, OTHER_BUILD], 'your license file', salt=SALT, iv=IV)
        listing = json.dumps({k: v for k, v in json.loads(data).items() if k not in ('iv', 'payload')})
        for unlock in (UNLOCK, OTHER_BUILD):
            digest, file_key = hashlib.sha256(unlock).digest(), site_bundle.key(unlock, SALT)
            for value in (digest, file_key):
                for shown in (value.hex(), base64.b64encode(value).decode(), base64.b64encode(value).decode()[:20]):
                    self.assertNotIn(shown, listing)
        # Each seal draws a new content key and IVs: the same files make other wrapped keys.
        again = site_bundle.seal(site_kit(), combined_kit(), [UNLOCK, OTHER_BUILD], 'your license file', salt=SALT, iv=IV)
        self.assertFalse(set(json.loads(data)['unlock']['wraps']) & set(json.loads(again)['unlock']['wraps']))

    def test_seal_refuses_a_file_twice_none_or_too_many(self):
        for unlocks, message in (([UNLOCK, UNLOCK], 'given twice'), ([], '1 to 16'),
                                 ([UNLOCK + bytes([n]) for n in range(17)], '1 to 16')):
            with self.subTest(count=len(unlocks)), self.assertRaisesRegex(ValueError, message):
                site_bundle.seal(site_kit(), combined_kit(), unlocks, 'your license file', salt=SALT, iv=IV)

    def test_a_key_kept_from_the_second_format_opens_the_third(self):
        # A browser that unlocked a second-format bundle kept the file's key by salt: sealed again with the same salt
        # and that file among others, the third format opens with it.
        site = site_kit()
        data = site_bundle.seal(site, combined_kit(site), [OTHER_BUILD, UNLOCK], 'your license file', salt=SALT, iv=IV)
        old = second_format(data)
        self.assertEqual(site_bundle.unseal(old, UNLOCK)[1], site_bundle.unseal(data, UNLOCK)[1])
        with tempfile.TemporaryDirectory() as directory:
            paths = [Path(directory) / name for name in ('kit.json', 'old.json', 'new.json', 'unlock')]
            for path, value in zip(paths, (json.dumps(site).encode(), old, data, UNLOCK)):
                path.write_bytes(value)
            result = node("""
const [kit, old, now, unlock] = process.argv.slice(1).map(path => new Uint8Array(readFileSync(path)));
const site = JSON.parse(new TextDecoder().decode(kit));
const store = new Map(), storage = {getItem: k => store.get(k) ?? null, setItem: (k, v) => store.set(k, v)};
const before = await b.readBundle(site, old), after = await b.readBundle(site, now);
const opened = await b.openBundle(before, await b.bundleKey(before, unlock));
b.rememberBundleKey(storage, before, await b.bundleKey(before, unlock));
const again = await b.openBundle(after, b.keptBundleKey(storage, after));
console.log(JSON.stringify({same: JSON.stringify(opened) === JSON.stringify(again), wraps: [before.wraps, after.wraps.length]}));
""", *paths)
        self.assertEqual(result, dict(same=True, wraps=[None, 2]))

    def test_the_builder_refuses_wrapped_keys_it_cannot_read(self):
        site = site_kit()
        document = json.loads(site_bundle.seal(site, combined_kit(site), [UNLOCK, OTHER_BUILD], 'label', salt=SALT, iv=IV))
        wraps = document['unlock']['wraps']
        for change in ([], [wraps[0]] * 2, [wraps[0][:-4]], [7], None, [base64.b64encode(bytes(61)).decode()],
                       [base64.b64encode(bytes(60 + n)).decode() for n in range(17)]):
            with self.subTest(wraps=change):
                unlock = dict(document['unlock'], wraps=change)
                self.assertFalse(site_bundle.valid_unlock(unlock))
                self.assertEqual(unlock_in_browser(site, json.dumps(dict(document, unlock=unlock)).encode()),
                                 dict(error='Unsupported site bundle'))
        # The second format has none, the third must.
        bare = {k: v for k, v in document['unlock'].items() if k != 'wraps'}
        self.assertFalse(site_bundle.valid_unlock(bare))
        self.assertTrue(site_bundle.valid_unlock(bare, 'opxy-site-bundle/2'))
        self.assertFalse(site_bundle.valid_unlock(document['unlock'], 'opxy-site-bundle/2'))
        for format_, unlock in (('opxy-site-bundle/3', bare), ('opxy-site-bundle/2', document['unlock']),
                                ('opxy-site-bundle/1', bare)):
            with self.subTest(format=format_):
                self.assertEqual(unlock_in_browser(site, json.dumps(dict(document, format=format_, unlock=unlock)).encode()),
                                 dict(error='Unsupported site bundle'))

    def test_seal_takes_each_unlock_file(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            for name, value in (('site.json', site_kit()), ('combined.json', combined_kit())):
                (folder / name).write_text(json.dumps(value), encoding='utf-8')
            (folder / 'a').write_bytes(UNLOCK)
            (folder / 'b').write_bytes(OTHER_BUILD)
            with contextlib.redirect_stdout(io.StringIO()):
                site_bundle.main(['seal', '--site', str(folder / 'site.json'), '--combined', str(folder / 'combined.json'),
                                  '--unlock', str(folder / 'a'), '--unlock', str(folder / 'b'), '--label', 'your license file',
                                  '--name', 'both', '--out', str(folder / 'out')])
            data = (folder / 'out/both.json').read_bytes()
            self.assertEqual(site_bundle.unseal(data, UNLOCK), site_bundle.unseal(data, OTHER_BUILD))


def another_machine(kit):
    """A later site release with another machine of its own: its entry, object, on-chip plan and notice."""
    kit['machines'].append(dict(id='drift', prefix='drift', name='Drift', kind='synth', origin='official',
                                description='Another', identity=dict(engine=None, page=None)))
    at = site_bundle.first_shared(kit['objects'])
    kit['objects'].insert(at, dict(name='drift/voice.o', owner='drift', bytes=elf('drift_voice'), sha256='8' * 64))
    kit['l2']['plans']['drift'] = dict(code=[['drift/voice.o', '.text.c']])
    kit['notices'] += '\n\nDrift'
    kit['linked'] = [*kit['linked'], 'drift']


def unrelated_sdk(kit):
    """A later site release with new SDK objects (a unit of another service, before the others, and a runtime
    member), and another build of the runtime member nothing of the bundle calls."""
    at = site_bundle.first_shared(kit['objects'])
    kit['objects'].insert(at, dict(name='sdk/other_service.o', owner=None, service='other_service',
                                   bytes=elf('sdk_other'), sha256='a' * 64))
    kit['objects'].append(dict(name='sdk/runtime/_udivsi3.o', owner=None, runtime=True, bytes=elf('__udivsi3'),
                               sha256='b' * 64))
    next(o for o in kit['objects'] if o['name'] == 'sdk/runtime/_divsi3.o')['sha256'] = 'c' * 64


def another_extension(kit):
    """A later site release with an extension: its entry, its own object, and the startup unit a real export
    rebuilds with the collection's extensions and services."""
    kit['extensions'] = [*kit.get('extensions', []), dict(id='probe', name='Probe')]
    kit['objects'].insert(-1, dict(name='sdk/extension_probe.o', owner=None, extension='probe',
                                   bytes=elf('sdk_extension_probe'), sha256='f' * 64))
    next(o for o in kit['objects'] if o['name'] == 'sdk/startup.o')['sha256'] = 'e' * 64


def builder_settings(kit):
    """A later site release with another version, hot-code plan, extensions list, stock address and fallback, none of
    which rebuilds an SDK object here (in a real export, offering hot code or adding an extension does)."""
    kit.update(version='0.0.9', hotCode=dict(format='plan', regions=[2]), extensions=[dict(id='other')])
    kit['definitions']['stock_other'] = 0x8d000030
    kit['serviceFallbacks']['other_service'] = dict(sdk_other_begin='kit_absent')
    kit['l2']['verdicts']['sdk/startup.o .text 0'] = 'escapes'


LATER = (('another site machine', another_machine), ('unrelated SDK objects', unrelated_sdk),
         ('builder settings', builder_settings))


def changed_object(name):
    return lambda kit: next(o for o in kit['objects'] if o['name'] == name).update(sha256='9' * 64)


# Later site releases that change what the bundle relies on, and the part each names.
CHANGED = (('its SDK startup object', changed_object('sdk/startup.o'), 'sdk/startup.o'),
           ("a service unit its synths turn on", changed_object('sdk/control.o'), 'sdk/control.o'),
           ('a removed SDK object', lambda kit: kit['objects'].pop(2), 'sdk/startup.o'),
           ('a stock address', lambda kit: kit['definitions'].update(stock_startup=1), 'stock_startup'),
           ('a fallback', lambda kit: kit['serviceFallbacks']['control'].update(sdk_control_kept_write='other'),
            'sdk_control_kept_write'),
           ('the profile', lambda kit: kit.update(profileSource=base64.b64encode(b'{}').decode()), 'profile'),
           ('the fixed numbers', lambda kit: kit.update(fixed=dict(kit['fixed'], other=dict(engine=40, page=90))), 'fixed'),
           ('the kit format', lambda kit: kit.update(format='opxy-browser-kit/2'), 'format'),
           ('an extension, which rebuilds the startup unit', another_extension, 'sdk/startup.o'))


class LaterReleaseTests(unittest.TestCase):
    def test_a_bundle_unlocks_against_a_later_site_that_changed_only_parts_it_does_not_use(self):
        data = sealed()
        _public, payload = site_bundle.unseal(data, UNLOCK)
        for name, change in LATER:
            later = site_kit()
            change(later)
            with self.subTest(name):
                self.assertIsNone(site_bundle.unmet(later, json.loads(data)['requires']))
                result = unlock_in_browser(later, data)
                self.assertNotIn('error', result)
                self.assertEqual(result['kit'], site_bundle.splice(later, payload))
        # With another site machine, the splice is that later site's own combined kit, as if sealed against it.
        later = site_kit()
        another_machine(later)
        drop = lambda kit: {k: v for k, v in kit.items() if k != 'linked'}
        self.assertEqual(drop(site_bundle.splice(later, payload)), drop(combined_kit(later)))

    def test_a_later_release_with_its_own_boot_label_takes_the_bundle(self):
        # The boot label's text is the release version: a bundle never requires it.
        site, combined = site_kit(), combined_kit()
        for kit in (site, combined):
            kit['objects'].insert(site_bundle.first_shared(kit['objects']), dict(
                name='sdk/startup_label.o', owner=None, bytes=elf('kit_startup_label'), sha256='8' * 64))
        data = sealed(site, combined)
        self.assertNotIn('sdk/startup_label.o', json.loads(data)['requires']['objects'])
        later = copy.deepcopy(site)
        later['version'] = '0.0.9'
        next(o for o in later['objects'] if o['name'] == 'sdk/startup_label.o')['sha256'] = '9' * 64
        self.assertIsNone(site_bundle.unmet(later, json.loads(data)['requires']))
        self.assertNotIn('error', unlock_in_browser(later, data))

    def test_a_bundle_machine_needs_its_prefix(self):
        site, combined = site_kit(), combined_kit()
        del combined['machines'][-1]['prefix']
        with self.assertRaisesRegex(ValueError, 'needs its prefix'):
            sealed(site, combined)

    def test_a_bundle_is_refused_by_a_later_site_that_changed_what_it_relies_on(self):
        data = sealed()
        requires = json.loads(data)['requires']
        for name, change, part in CHANGED:
            later = site_kit()
            change(later)
            with self.subTest(name):
                self.assertEqual(site_bundle.unmet(later, requires), part)
                self.assertEqual(unlock_in_browser(later, data),
                                 dict(error='This bundle was made for another release of this site.'))
        reserved = dict(machine=reserved_name('wisp'), numbers=dict(engine=250, page=250))
        site = dict(site_kit(), reserved=[reserved])
        data = sealed(site)
        self.assertNotIn('error', unlock_in_browser(site, data))
        moved = dict(site, reserved=[dict(reserved, numbers=dict(engine=249, page=250))])
        self.assertEqual(site_bundle.unmet(moved, json.loads(data)['requires']), reserved_name('wisp'))
        self.assertEqual(unlock_in_browser(moved, data), dict(error='This bundle was made for another release of this site.'))

    def test_a_later_site_holding_what_the_bundle_adds_refuses_it_before_unlocking(self):
        # Whatever the splice would refuse to find, the check before unlocking refuses first: the two agree.
        data = sealed()
        _public, payload = site_bundle.unseal(data, UNLOCK)
        requires = json.loads(data)['requires']

        def add_object(**o):
            return lambda kit: kit['objects'].insert(-1, dict(dict(owner=None, sha256='e' * 64), **o))
        cases = (
            ('its service unit', add_object(name='sdk/wisp_service.o', service='wisp_service', bytes=elf('sdk_wisp')),
             'sdk/wisp_service.o'),
            ('another unit of its service', add_object(name='sdk/wisp_more.o', service='wisp_service',
                                                       bytes=elf('sdk_wisp_more')), 'sdk/wisp_more.o'),
            ('a site machine turning its service on', lambda kit: kit['machines'].append(dict(
                kit['machines'][0], id='whirl', prefix='whirl', features=['wispFeature'])), 'wispFeature'),
            ('a site machine with its ID', lambda kit: kit['machines'].append(dict(kit['machines'][0], id='wisp',
                                                                                   prefix='other')), 'wisp'),
            ('its stock address', lambda kit: kit['definitions'].update(stock_wisp_call=1), 'stock_wisp_call'),
            ('a site object calling its stock address', add_object(name='sdk/caller.o',
                                                                   bytes=elf('sdk_caller', imports=['stock_wisp_call'])),
             'stock_wisp_call'),
            ('its fallback', lambda kit: kit['serviceFallbacks'].update(wisp_service=dict(sdk_wisp_begin='kit_absent')),
             'sdk_wisp_begin'),
            ('another build of its runtime member', add_object(name='sdk/runtime/_mul_df.o', runtime=True,
                                                               bytes=elf('__muldf3')), 'sdk/runtime/_mul_df.o'),
            ("a site object defining its runtime member's name", add_object(name='sdk/float.o', bytes=elf('__muldf3')),
             '__muldf3'),
            ('its on-chip loader verdict', lambda kit: kit['l2']['verdicts'].update({'wisp/voice.o .text.b 4': ''}),
             'wisp/voice.o .text.b 4'),
            ('no on-chip loader', lambda kit: kit.pop('l2'), 'l2'))
        for name, change, part in cases:
            later = site_kit()
            change(later)
            with self.subTest(name):
                self.assertEqual(site_bundle.unmet(later, requires), part)
                with self.assertRaises(ValueError):
                    site_bundle.splice(later, payload)
                self.assertEqual(unlock_in_browser(later, data),
                                 dict(error='This bundle was made for another release of this site.'))

    def test_a_later_site_may_hold_the_bundles_runtime_member_byte_for_byte(self):
        data = sealed()
        _public, payload = site_bundle.unseal(data, UNLOCK)
        later = site_kit()
        member = next(e['object'] for e in payload['shared'] if e['object'].get('runtime'))
        later['objects'].append(dict(member))
        self.assertIsNone(site_bundle.unmet(later, json.loads(data)['requires']))
        spliced = site_bundle.splice(later, payload)
        self.assertEqual([o['name'] for o in spliced['objects']].count(member['name']), 1)
        result = unlock_in_browser(later, data)
        self.assertNotIn('error', result)
        self.assertEqual(result['kit'], spliced)

    def test_every_sdk_unit_and_each_setting_alternative_is_required(self):
        # A unit only site machines or extensions turn on may still link beside a bundle machine: it is required.
        site, combined = site_kit(), combined_kit()
        for kit in (site, combined):
            kit['objects'].insert(site_bundle.first_shared(kit['objects']), dict(
                name='sdk/aux.o', owner=None, service='aux', bytes=elf('sdk_aux'), sha256='a' * 64))
            # Objects builder settings link in place of the kit's: a unit capability's values and a switch's.
            kit['unitSources'] = dict(fast={str(v): [dict(name='sdk/startup.o', bytes=elf('sdk_startup'), sha256=d * 64)]
                                            for v, d in ((0, 'b'), (1, 'c'))})
            kit['switchUnits'] = dict(wide=[dict(name='sdk/aux.o', bytes=elf('sdk_aux'), sha256='d' * 64)])
        data = sealed(site, combined)
        requires = json.loads(data)['requires']
        self.assertEqual(requires['objects']['sdk/aux.o'], 'a' * 64)
        self.assertEqual(requires['alternatives'], {'units/fast/0/sdk/startup.o': 'b' * 64,
                                                    'units/fast/1/sdk/startup.o': 'c' * 64,
                                                    'switch/wide/sdk/aux.o': 'd' * 64})
        self.assertNotIn('error', unlock_in_browser(site, data))
        for name, change in (
                ('a changed unit', lambda kit: kit['objects'][1].update(sha256='9' * 64)),
                ('a changed value', lambda kit: kit['unitSources']['fast']['1'][0].update(sha256='9' * 64)),
                ('a changed switch unit', lambda kit: kit['switchUnits']['wide'][0].update(sha256='9' * 64)),
                ('a new alternative', lambda kit: kit['switchUnits'].update(more=[dict(
                    name='sdk/control.o', bytes=elf('sdk_control'), sha256='9' * 64)]))):
            later = copy.deepcopy(site)
            change(later)
            with self.subTest(name):
                self.assertIsNotNone(site_bundle.unmet(later, requires))
                self.assertEqual(unlock_in_browser(later, data),
                                 dict(error='This bundle was made for another release of this site.'))

    def test_listing_numbers_are_integers_as_both_read_them(self):
        site = site_kit()
        text = sealed(site).decode('utf-8')
        value = str(0x8d000000)
        self.assertIn(value, text)
        for written in (value + '.0', '2.365587456e9', '2365587456E0'):
            changed = text.replace(value, written).encode('utf-8')
            with self.subTest(written):
                with self.assertRaisesRegex(ValueError, 'Unsupported site bundle'):
                    site_bundle.listing(changed)
                self.assertEqual(unlock_in_browser(site, changed), dict(error='Unsupported site bundle'))

    def test_check_says_whether_a_later_site_still_takes_a_bundle(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'bundle.json').write_bytes(sealed())
            for name, change, ok in (('later', another_machine, True), ('changed', changed_object('sdk/startup.o'), False)):
                later = site_kit()
                change(later)
                (folder / 'kit.json').write_text(json.dumps(later), encoding='utf-8')
                args = ['check', '--site', str(folder / 'kit.json'), '--bundle', str(folder / 'bundle.json')]
                with self.subTest(name), contextlib.redirect_stdout(io.StringIO()) as out, \
                        contextlib.redirect_stderr(io.StringIO()) as error:
                    if ok:
                        site_bundle.main(args)
                        self.assertIn('holds everything', out.getvalue())
                    else:
                        with self.assertRaises(SystemExit):
                            site_bundle.main(args)
                        self.assertIn('sdk/startup.o', error.getvalue())
            # A kit.json that is no kit is said, not raised.
            broken = site_kit()
            del broken['objects']
            for name, value in (('a list', '[]'), ('no objects', json.dumps(broken)), ('not JSON', '{')):
                (folder / 'kit.json').write_text(value, encoding='utf-8')
                args = ['check', '--site', str(folder / 'kit.json'), '--bundle', str(folder / 'bundle.json')]
                with self.subTest(name), contextlib.redirect_stderr(io.StringIO()) as error, \
                        self.assertRaises(SystemExit):
                    site_bundle.main(args)
                self.assertIn('ERROR', error.getvalue())
                self.assertNotIn('Traceback', error.getvalue())


class CatalogTests(unittest.TestCase):
    def catalog(self, value):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        path = Path(directory.name) / 'bundles.json'
        path.write_text(json.dumps(value), encoding='utf-8')
        return path

    def test_a_release_lists_only_its_own_bundles(self):
        entry = dict(url='bundles/extra.json', sha256='a' * 64, release='0.0.8')
        path = self.catalog(dict(schema=1, reserved=[], bundles=[entry, dict(entry, release='0.0.7')]))
        self.assertEqual(site_bundle.release_bundles('0.0.8', path), [dict(url='bundles/extra.json', sha256='a' * 64)])
        self.assertEqual(site_bundle.release_bundles('0.0.9', path), [])
        # A tag names the bundle on its machines' cards, in place of its listing's.
        tagged = self.catalog(dict(schema=1, bundles=[dict(entry, tag='Extra')]))
        self.assertEqual(site_bundle.release_bundles('0.0.8', tagged),
                         [dict(url='bundles/extra.json', sha256='a' * 64, tag='Extra')])
        for bad in (dict(entry, url='../x.json'), dict(entry, sha256='A' * 64), dict(entry, release='next'),
                    dict(entry, extra=1), dict(entry, tag=''), dict(entry, tag='x' * 17), dict(entry, tag=7)):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, 'Invalid bundle entry'):
                site_bundle.release_bundles('0.0.8', self.catalog(dict(schema=1, bundles=[bad])))

    def test_the_repository_builds_every_feature_reserves_numbers_and_lists_valid_bundles(self):
        # The site builds its shared units for its bundles' machines and holds their numbers. A listed bundle
        # names the release it was sealed for; every listing must be one a release accepts.
        value = json.loads((ROOT / 'catalog/bundles.json').read_text(encoding='utf-8'))
        self.assertEqual(sorted(value), ['bundles', 'features', 'reserved', 'schema'])
        self.assertEqual(site_features(), ('control_interaction', 'kit_controls', 'model_edit'))
        reserved = site_reserved()
        self.assertEqual(reserved, value['reserved'])
        self.assertTrue(reserved)
        for entry in value['bundles']:
            with self.subTest(entry=entry):
                listed = site_bundle.release_bundles(entry['release'], ROOT / 'catalog/bundles.json')
                self.assertIn(entry['url'], [bundle['url'] for bundle in listed])

    def test_a_kit_without_reservations_or_bundles_is_unchanged(self):
        kit = site_kit()
        empty = self.catalog(dict(schema=1, reserved=[], bundles=[]))
        self.assertEqual(json.dumps(browser_kit.list_bundles(copy.deepcopy(kit), False, empty)), json.dumps(kit))

    def test_a_kit_names_its_reservations_identity_and_bundles(self):
        reserved = [dict(machine=reserved_name('wisp'), numbers=dict(engine=250, page=250))]
        entry = dict(url='bundles/extra.json', sha256='a' * 64, release='0.0.8')
        kit = browser_kit.list_bundles(site_kit(), False, self.catalog(dict(schema=1, reserved=reserved, bundles=[entry])))
        self.assertEqual(kit['reserved'], reserved)
        self.assertEqual(kit['bundles'], [dict(url='bundles/extra.json', sha256='a' * 64)])
        self.assertNotIn('site', kit)
        # A personal kit lists no bundles.
        personal = browser_kit.list_bundles(site_kit(), True, self.catalog(dict(schema=1, reserved=reserved, bundles=[entry])))
        self.assertNotIn('bundles', personal)


class SpliceTableTests(unittest.TestCase):
    def test_the_splice_refuses_every_case_of_the_shared_table_with_its_message(self):
        (site, payload), cases = splice_cases()
        self.assertEqual([m['id'] for m in site_bundle.splice(site, payload)['machines']], ['pluck', 'wisp', 'glint'])
        for name, message, site, payload in cases:
            with self.subTest(name):
                with self.assertRaises(ValueError) as refused:
                    site_bundle.splice(site, payload)
                self.assertEqual(str(refused.exception), message)


class SiteFeatureTests(unittest.TestCase):
    """The SDK features a site builds its shared units for (catalog/bundles.json "features")."""
    def catalog(self, features):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        path = Path(directory.name) / 'bundles.json'
        path.write_text(json.dumps(dict(schema=1, features=features)), encoding='utf-8')
        return path

    def plan(self, features):
        """A fixture collection's shared-unit defines, header forms and fallbacks with these site features."""
        import sys
        from unittest import mock
        from tooling import native
        from tooling.pipeline import config
        sys.path.insert(0, str(ROOT / 'tests'))
        from machine_fixtures import fixture
        machines = [fixture('probesynth'), fixture('probesample'), fixture('probefx')]
        profile = config()
        catalog = self.catalog(features) if features is not None else ROOT / 'catalog/missing.json'
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        with mock.patch('tooling.machines.BUNDLE_CATALOG', catalog):
            services = native.active_services(profile, native.service_users(machines))
            defines, headers = native.sdk_unit_defines(profile, machines), native.shared_headers(machines)
            # How every SDK unit of the build is made: its source (a generated one's text), include paths and flags.
            source = native.sdk_unit_source(machines, defines, headers, services, '0.0.1')
            units = {}
            for _name, m, step in native.plan(machines, profile):
                if m is None:
                    made = source(Path(folder.name), step)
                    path = Path(made[1]).resolve()
                    generated = path.is_relative_to(Path(folder.name).resolve())
                    # A generated source by its name and text; the build folder itself is per call.
                    units[step] = ((made[0], path.name if generated else made[1], *made[2:]),
                                   path.read_text(encoding='utf-8') if generated else None)
            return (defines, headers, native.service_fallbacks(services, native.master_shared(machines)), units)

    def test_no_features_builds_as_before(self):
        # An empty list, or no catalog, is the build without the mechanism: nothing a shared unit compiles with,
        # no header form and no fallback changes.
        before = self.plan(None)
        self.assertEqual(self.plan([]), before)
        defines, headers, fallbacks, units = before
        self.assertTrue(units)
        self.assertNotIn('-DOPXY_KIT_CONTROLS=1', defines)
        self.assertNotIn('-DOPXY_MODEL_EDIT=1', defines)
        self.assertNotIn('control_interaction', headers)
        self.assertNotIn('kit_controls', fallbacks)

    def test_each_feature_builds_its_shared_units_and_stubs_its_calls(self):
        defines, headers, fallbacks, _ = self.plan(['kit_controls'])
        self.assertIn('-DOPXY_KIT_CONTROLS=1', defines)
        self.assertNotIn('-DOPXY_MODEL_EDIT=1', defines)
        # Its calls resolve to the stub in a selection without such a kit, as in a collection with one.
        self.assertEqual(set(fallbacks['kit_controls'].values()), {'kit_absent'})
        defines, headers, fallbacks, _ = self.plan(['model_edit'])
        self.assertIn('-DOPXY_MODEL_EDIT=1', defines)
        self.assertNotIn('kit_controls', fallbacks)
        defines, headers, _, units = self.plan(['control_interaction'])
        self.assertNotEqual(units['synth_controls'], self.plan([])[3]['synth_controls'])
        self.assertIn('control_interaction', headers)
        self.assertEqual(defines, self.plan([])[0])

    def test_features_are_checked(self):
        for bad in (['other'], ['kit_controls', 'kit_controls'], 'kit_controls'):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, 'Site features'):
                site_features(self.catalog(bad))
        self.assertEqual(site_features(self.catalog(['model_edit', 'kit_controls'])), ('kit_controls', 'model_edit'))


class ReservedNumberTests(unittest.TestCase):
    def test_a_machine_cannot_ask_for_other_numbers_than_its_reserved_ones(self):
        # The numbering itself is tests/fixtures/numbers.json's (test_numbers.py, test_browser_kit.mjs).
        from types import SimpleNamespace as Machine
        reserved = [dict(machine=reserved_name('wisp'), numbers=dict(engine=250, page=250))]
        with self.assertRaisesRegex(ValueError, 'has reserved numbers'):
            assign_numbers([Machine(id='wisp', kind='synth', identity=dict(engine=251, page=None))], reserved=reserved)

    def test_reserve_picks_the_top_free_numbers_and_leaves_the_sites_numbering_alone(self):
        import sys
        from types import SimpleNamespace as Machine
        sys.path.insert(0, str(ROOT / 'tests'))
        from machine_fixtures import fixture
        site = [fixture('probesynth'), fixture('probesample'), fixture('probefx')]
        bundle = [Machine(id='wisp', kind='synth', identity=dict(engine=None, page=None)),
                  Machine(id='glint', kind='effect', identity=dict(effect=None, page=21)),
                  Machine(id='arp', kind='player', identity=dict(player=None, page=None))]
        reserved = site_bundle.reservations(site, bundle, reserved=[])
        rules = __import__('tooling.pipeline', fromlist=['config']).config()['identities']
        self.assertEqual([r['machine'] for r in reserved], [reserved_name(i) for i in ('arp', 'glint', 'wisp')])
        by = {r['machine']: r['numbers'] for r in reserved}
        self.assertEqual(by[reserved_name('wisp')], dict(engine=max(n for n in range(rules['engine_none'] + 1, rules['engines'])
                                                                     if n not in rules['stock_engines'] + rules['effects']),
                                                         page=rules['pages'] - 3))
        self.assertEqual(by[reserved_name('glint')], dict(effect=max(rules['effects']), page=rules['effect_page']))
        self.assertEqual(by[reserved_name('arp')]['player'], max(rules['players']))
        self.assertEqual(by[reserved_name('arp')]['page'], rules['pages'] - 2)
        # The site's machines keep their numbers.
        self.assertEqual(assign_numbers(site, reserved=reserved)[1], assign_numbers(site, reserved=[])[1])
        with self.assertRaisesRegex(ValueError, 'already has reserved numbers'):
            site_bundle.reservations(site, bundle[:1], reserved=reserved)

    def test_reservations_are_checked(self):
        rules = __import__('tooling.pipeline', fromlist=['config']).config()['identities']
        from tooling.machines import check_reserved
        good = dict(machine=reserved_name('wisp'), numbers=dict(engine=250, page=250))
        self.assertEqual(check_reserved(rules, [good]), [good])
        for bad in ([dict(good, machine='wisp')], [dict(good, numbers=dict(engine=250))], [good, good],
                    [dict(good, numbers=dict(engine=True, page=250))]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                check_reserved(rules, bad)

if __name__ == '__main__':
    unittest.main()
