"""Sealed machine packs: the exporter's seal against the builder's WebCrypto unlock."""
import base64
import contextlib
import hashlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock
import zipfile

from tooling import browser_kit, catalog, sealed_pack
from tooling.machine_pack import write

ROOT = Path(__file__).resolve().parents[1]
UNLOCK = b'a file its user owns\x00\xff' * 3
SALT, IV = bytes(range(32)), bytes(range(100, 112))
BUILD = dict(services=['players'], defines=[], headers=[])


def kit():
    machines = [dict(id='custom', name='Custom', kind='synth', origin='personal', description='A custom synth'),
                dict(id='another', name='Another é', kind='effect', origin='personal', description='')]
    return dict(version='0.0.2', sdk='c' * 64, definitions={}, fixed={}, build=BUILD, machines=machines,
                objects=[dict(name='custom/voice.o', owner='custom'), dict(name='another/fx.o', owner='another')],
                notices='Author license', profileSource=base64.b64encode(b'profile').decode())


def plain_pack():
    with tempfile.TemporaryDirectory() as directory:
        return write(kit(), directory).read_bytes()


def sealed_document(data):
    return json.loads(sealed_pack.entry(data, sealed_pack.ENTRY))


def rezip(document):
    return sealed_pack.archive(sealed_pack.ENTRY, json.dumps(document, separators=(',', ':'), ensure_ascii=False).encode())


def node(script, *arguments):
    """Runs a module script with builder/core.mjs's exports; its JSON output."""
    source = "import * as core from './builder/core.mjs'; import {readFileSync} from 'node:fs';\n" + script
    result = subprocess.run(['node', '--input-type=module', '-e', source, *map(str, arguments)], cwd=ROOT,
                            capture_output=True, text=True, encoding='utf-8')
    if result.returncode:
        raise AssertionError(result.stderr)
    return json.loads(result.stdout)


# The builder's unlock of a sealed file with an unlock file: the pack it reads, or the error.
UNLOCK_SCRIPT = """
const [sealed, unlock] = process.argv.slice(1).map(path => new Uint8Array(readFileSync(path)));
try {
  const file = core.readPackFile(sealed);
  console.log(JSON.stringify({pack:await core.unlockSealedPack(file.sealed, unlock), listing:file.sealed}));
} catch (error) { console.log(JSON.stringify({error:error.message})); }
"""


class CipherTests(unittest.TestCase):
    def test_aes_gcm_and_hkdf_match_published_vectors(self):
        # FIPS 197 C.3 (AES-256), GCM test cases 13 and 14 (McGrew and Viega), RFC 5869 A.1.
        w = sealed_pack._expand(bytes(range(32)))
        self.assertEqual(sealed_pack._encrypt(w, 0x00112233445566778899aabbccddeeff), 0x8ea2b7ca516745bfeafc49904b496089)
        self.assertEqual(sealed_pack.gcm_seal(bytes(32), bytes(12), b'').hex(), '530f8afbc74536b9a963b4f1c4cb738b')
        self.assertEqual(sealed_pack.gcm_seal(bytes(32), bytes(12), bytes(16)).hex(),
                         'cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919')
        okm = sealed_pack.hkdf(b'\x0b' * 22, bytes(range(13)), bytes(range(0xf0, 0xfa)), 42)
        self.assertEqual(okm.hex(), '3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865')

    def test_open_refuses_a_changed_tag_ciphertext_or_additional_data(self):
        key = bytes(range(32))
        sealed = sealed_pack.gcm_seal(key, IV, b'x' * 40, b'listing')
        self.assertEqual(sealed_pack.gcm_open(key, IV, sealed, b'listing'), b'x' * 40)
        for changed, aad in ((sealed[:-1] + bytes([sealed[-1] ^ 1]), b'listing'), (bytes([sealed[0] ^ 1]) + sealed[1:], b'listing'),
                             (sealed, b'listinG'), (sealed[:15], b'listing')):
            with self.assertRaisesRegex(ValueError, 'does not unlock'):
                sealed_pack.gcm_open(key, IV, changed, aad)

    def test_webcrypto_seals_the_same_bytes(self):
        # The builder's WebCrypto and this module, given one key, IV and listing, write one payload.
        data = bytes(range(256)) * 5 + b'tail'
        aad = sealed_pack.additional_data(sealed_pack.header('Tï', [], 'label', SALT))
        script = """
const [unlock, salt, iv, data, aad] = process.argv.slice(1).map(s => Uint8Array.from(Buffer.from(s, 'base64')));
const subtle = crypto.subtle;
const ikm = await subtle.importKey('raw', await subtle.digest('SHA-256', unlock), 'HKDF', false, ['deriveKey']);
const key = await subtle.deriveKey({name:'HKDF', hash:'SHA-256', salt, info:new TextEncoder().encode(core.SEALED_PACK_FORMAT)},
  ikm, {name:'AES-GCM', length:256}, false, ['encrypt']);
console.log(JSON.stringify(Buffer.from(await subtle.encrypt({name:'AES-GCM', iv, additionalData:aad}, key, data)).toString('base64')));
"""
        encoded = [base64.b64encode(x).decode() for x in (UNLOCK, SALT, IV, data, aad)]
        self.assertEqual(base64.b64decode(node(script, *encoded)),
                         sealed_pack.gcm_seal(sealed_pack.key(UNLOCK, SALT), IV, data, aad))


class SealTests(unittest.TestCase):
    def test_seal_and_unseal_round_trip_to_the_plain_pack(self):
        plain = plain_pack()
        sealed = sealed_pack.seal(plain, UNLOCK, 'your unlock file', author='Maker', salt=SALT, iv=IV)
        self.assertEqual(sealed_pack.unseal(sealed, UNLOCK), plain)
        self.assertEqual(sealed, sealed_pack.seal(plain, UNLOCK, 'your unlock file', author='Maker', salt=SALT, iv=IV))
        with zipfile.ZipFile(io.BytesIO(sealed)) as archive:
            self.assertEqual([(i.filename, i.compress_type) for i in archive.infolist()], [('sealed.json', zipfile.ZIP_STORED)])
        document = sealed_document(sealed)
        self.assertEqual(document['format'], 'opxy-sealed-pack/1')
        self.assertEqual(document['title'], 'Custom, Another é')
        self.assertEqual(document['machines'], [
            dict(id='custom', name='Custom', author='Maker', kind='synth', description='A custom synth'),
            dict(id='another', name='Another é', author='Maker', kind='effect', description='')])
        self.assertEqual(document['unlock'], dict(kind='file-sha256', label='your unlock file',
                                                  salt=base64.b64encode(SALT).decode()))
        self.assertEqual(document['cipher'], 'AES-256-GCM')
        # Random salt and IV by default.
        self.assertNotEqual(sealed_pack.seal(plain, UNLOCK, 'label'), sealed_pack.seal(plain, UNLOCK, 'label'))

    def test_wrong_file_and_changed_pack_do_not_unseal(self):
        plain = plain_pack()
        sealed = sealed_pack.seal(plain, UNLOCK, 'label', salt=SALT, iv=IV)
        with self.assertRaisesRegex(ValueError, 'This file does not unlock the pack.'):
            sealed_pack.unseal(sealed, UNLOCK + b'!')
        document = sealed_document(sealed)
        payload = bytearray(base64.b64decode(document['payload']))
        payload[len(payload) // 2] ^= 1
        changes = [dict(payload=base64.b64encode(payload).decode()), dict(title='Other'),
                   dict(machines=[dict(document['machines'][0], name='Renamed'), document['machines'][1]]),
                   dict(unlock=dict(document['unlock'], label='other'))]
        for change in changes:
            with self.assertRaisesRegex(ValueError, 'does not unlock'):
                sealed_pack.unseal(rezip(dict(document, **change)), UNLOCK)

    def test_an_earlier_salt_seals_a_pack_the_same_key_opens(self):
        plain = plain_pack()
        earlier = sealed_document(sealed_pack.seal(plain, UNLOCK, 'label'))
        salt = sealed_pack.read_salt(earlier['unlock']['salt'])
        again = sealed_pack.seal(plain, UNLOCK, 'label', salt=salt)
        document = sealed_document(again)
        self.assertEqual(document['unlock'], earlier['unlock'])
        self.assertNotEqual(document['iv'], earlier['iv'])
        # The key a browser kept from the earlier pack opens this one.
        self.assertEqual(sealed_pack.gcm_open(sealed_pack.key(UNLOCK, salt), base64.b64decode(document['iv']),
                                              base64.b64decode(document['payload']),
                                              sealed_pack.additional_data({k: document[k] for k in
                                                                           ('format', 'title', 'machines', 'unlock', 'cipher')})),
                         plain)
        for bad in ('', 'not base64!', base64.b64encode(bytes(8)).decode(), base64.b64encode(bytes(65)).decode()):
            with self.assertRaisesRegex(ValueError, 'seal salt'):
                sealed_pack.read_salt(bad)

    def test_listing_text_is_bounded_and_printable(self):
        plain = plain_pack()
        for label, title, author in (('', None, ''), ('a\nb', None, ''), ('x' * 161, None, ''), ('ok', '', ''),
                                     ('ok', 'x' * 81, ''), ('ok', None, '\x7f'), ('ok', '\ud800', '')):
            with self.assertRaises(ValueError):
                sealed_pack.seal(plain, UNLOCK, label, title=title, author=author)
        with self.assertRaisesRegex(ValueError, '1 byte to 64 MiB'):
            sealed_pack.seal(plain, b'', 'label')

    def test_a_listing_holds_at_most_the_machines_the_builder_reads(self):
        machine = {'id': 'probe', 'name': 'Probe', 'kind': 'synth', 'description': ''}
        machines = [dict(machine, id=f'probe{i}') for i in range(sealed_pack.LISTING_MACHINES + 1)]
        self.assertEqual(len(sealed_pack.listing({'machines': machines[:-1]})), 64)
        for count in (0, 65):
            with self.assertRaisesRegex(ValueError, 'lists 1 to 64 machines'):
                sealed_pack.listing({'machines': machines[:count]})
        # The builder's own bound is the same.
        self.assertIn('sealed.machines.length <= 64', (ROOT / 'builder/core.mjs').read_text(encoding='utf-8'))

    def test_exporter_writes_only_the_sealed_pack_and_never_the_unlock_file(self):
        with tempfile.TemporaryDirectory() as directory:
            unlock = Path(directory) / 'unlock.bin'
            unlock.write_bytes(UNLOCK)
            out = Path(directory) / 'out'
            out.mkdir()
            path = write(kit(), out, seal=dict(unlock=sealed_pack.read_unlock(unlock), label='label', title=None, author=''))
            self.assertEqual(path, out / 'sealed-machines.zip')
            self.assertEqual(sorted(p.name for p in out.iterdir()), ['sealed-machines.zip'])
            data = path.read_bytes()
            digest = hashlib.sha256(UNLOCK).digest()
            for secret in (UNLOCK, digest, digest.hex().encode(), base64.b64encode(digest), base64.b64encode(UNLOCK)):
                self.assertNotIn(secret, data)
            self.assertEqual(sealed_pack.unseal(data, UNLOCK), plain_pack())
            with self.assertRaises(FileExistsError):
                write(kit(), out, seal=dict(unlock=UNLOCK, label='label'))

    def test_builder_unlocks_what_the_exporter_sealed(self):
        plain = plain_pack()
        with tempfile.TemporaryDirectory() as directory:
            sealed, right, wrong = (Path(directory) / name for name in ('sealed.zip', 'right', 'wrong'))
            sealed.write_bytes(sealed_pack.seal(plain, UNLOCK, 'your unlock file', title='Pack \U0001F3B9', author='Maker'))
            right.write_bytes(UNLOCK)
            wrong.write_bytes(UNLOCK[:-1])
            unlocked = node(UNLOCK_SCRIPT, sealed, right)
            self.assertEqual(unlocked['pack'], json.loads(sealed_pack.entry(plain, 'machines.json')))
            self.assertEqual(unlocked['listing']['title'], 'Pack \U0001F3B9')
            self.assertEqual(node(UNLOCK_SCRIPT, sealed, wrong), dict(error='This file does not unlock the pack.'))
            document = sealed_document(sealed.read_bytes())
            sealed.write_bytes(rezip(dict(document, machines=[dict(m, author='Someone') for m in document['machines']])))
            self.assertEqual(node(UNLOCK_SCRIPT, sealed, right), dict(error='This file does not unlock the pack.'))


    def test_a_builder_title_is_listed_and_the_builder_shows_and_checks_it(self):
        titled = kit()
        titled['machines'][0]['title'] = 'Custom Title'
        with tempfile.TemporaryDirectory() as directory:
            plain = write(titled, directory).read_bytes()
            sealed, right = Path(directory) / 'sealed.zip', Path(directory) / 'right'
            sealed.write_bytes(sealed_pack.seal(plain, UNLOCK, 'your unlock file'))
            right.write_bytes(UNLOCK)
            unlocked = node(UNLOCK_SCRIPT, sealed, right)
            self.assertEqual([m.get('title') for m in unlocked['listing']['machines']], ['Custom Title', None])
            self.assertEqual(unlocked['pack']['machines'][0]['title'], 'Custom Title')
        for title in ('', 'x' * 41, 'a\nb'):
            with self.assertRaisesRegex(ValueError, 'machine title'):
                sealed_pack.listing(dict(machines=[dict(titled['machines'][0], title=title)]))


class ListingTests(unittest.TestCase):
    ENTRY = dict(url='packs/example.zip', sha256='a' * 64, release='0.0.2')

    def listing(self, packs, directory):
        path = Path(directory) / 'packs.json'
        path.write_text(json.dumps(dict(schema=1, packs=packs)), encoding='utf-8')
        return path

    def test_the_repository_lists_no_sealed_packs(self):
        self.assertEqual(catalog.load_packs(), [])
        self.assertEqual(json.loads((ROOT / 'catalog/packs.json').read_text(encoding='utf-8')), dict(schema=1, packs=[]))

    def test_a_kit_lists_its_own_release_packs_and_is_unchanged_without_them(self):
        with tempfile.TemporaryDirectory() as directory:
            other = dict(self.ENTRY, url='packs/other.zip', release='0.0.1')
            path = self.listing([self.ENTRY, other], directory)
            self.assertEqual(catalog.release_packs('0.0.2', path), [self.ENTRY])
            self.assertEqual(browser_kit.list_packs(kit(), False, path)['packs'], [self.ENTRY])
            # A personal kit, or a release with none listed, is exactly as before.
            for personal, version in ((True, '0.0.2'), (False, '0.0.3')):
                before = dict(kit(), version=version)
                self.assertEqual(json.dumps(browser_kit.list_packs(dict(before), personal, path)), json.dumps(before))
            empty = self.listing([], directory)
            self.assertEqual(json.dumps(browser_kit.list_packs(kit(), False, empty)), json.dumps(kit()))
            self.assertEqual(catalog.load_packs(Path(directory) / 'missing.json'), [])

    def test_malformed_listings_are_refused(self):
        bad = [dict(self.ENTRY, url='https://example.com/x.zip'), dict(self.ENTRY, url='packs/../kit.json'),
               dict(self.ENTRY, sha256='A' * 64), dict(self.ENTRY, release='latest'), dict(self.ENTRY, extra=1),
               {k: v for k, v in self.ENTRY.items() if k != 'release'}]
        with tempfile.TemporaryDirectory() as directory:
            for entry in bad:
                with self.assertRaises(ValueError, msg=entry):
                    catalog.load_packs(self.listing([entry], directory))
            with self.assertRaisesRegex(ValueError, 'twice'):
                catalog.load_packs(self.listing([self.ENTRY, self.ENTRY], directory))
            with self.assertRaisesRegex(ValueError, 'At most 16'):
                catalog.load_packs(self.listing([dict(self.ENTRY, url=f'packs/{n}.zip') for n in range(17)], directory))
            path = Path(directory) / 'packs.json'
            path.write_text(json.dumps(dict(schema=2, packs=[])), encoding='utf-8')
            with self.assertRaises(ValueError):
                catalog.load_packs(path)


class CommandTests(unittest.TestCase):
    def test_seal_options_need_a_machine_pack_and_a_label(self):
        base = ['--stock-os', 'os.ldr', '--out', 'out']
        for extra in (['--seal', 'f'], ['--personal', '--seal', 'f', '--seal-label', 'x'],
                      ['--personal', '--machine-pack', '--seal', 'f'], ['--personal', '--machine-pack', '--seal-label', 'x'],
                      ['--personal', '--seal-title', 't'], ['--personal', '--seal-salt', 'AAAA']):
            with self.assertRaises(SystemExit, msg=extra), contextlib.redirect_stderr(io.StringIO()):
                browser_kit.main(base + extra)

    def test_a_pack_of_more_than_64_machines_is_refused_before_the_build(self):
        machines = [mock.Mock(id=f'probe{i}') for i in range(65)]
        with tempfile.TemporaryDirectory() as directory,                 mock.patch.object(browser_kit, 'resolve_toolchain', return_value=('t', 'c')),                 mock.patch.object(browser_kit.native, 'selected_collection'),                 mock.patch.object(browser_kit.native, 'configuration', return_value=(None, machines, None)),                 mock.patch.object(browser_kit.native, 'extensions_of', return_value=[]),                 mock.patch.object(browser_kit.native, 'service_users', return_value=[]),                 mock.patch.object(browser_kit, 'refuse_adapter_capabilities'),                 mock.patch.object(browser_kit, 'catalog_sources', return_value={}),                 mock.patch.object(browser_kit, 'extension_origins'),                 mock.patch.object(browser_kit, 'fresh_output', side_effect=AssertionError('built')),                 contextlib.redirect_stderr(io.StringIO()) as stderr:
            unlock = Path(directory) / 'unlock'
            unlock.write_bytes(UNLOCK)
            with self.assertRaises(SystemExit):
                browser_kit.main(['--stock-os', 'os.ldr', '--out', 'out', '--personal', '--machine-pack',
                                  '--seal', str(unlock), '--seal-label', 'x'])
        self.assertIn('lists 1 to 64 machines; this one has 65', stderr.getvalue())


if __name__ == '__main__':
    unittest.main()
