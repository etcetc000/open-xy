"""Generated content in encrypted site bundles: parts sealed out of the payload and made again at unlock, in the
builder, by the bundle's generator from files in a folder (docs/catalog.md#generated-content)."""
import base64
import contextlib
import copy
import hashlib
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from tooling import site_bundle
from test_site_bundle import ROOT, SALT, IV, combined_kit, site_kit

SECRET = bytes(range(40, 56))           # a data symbol the bundle leaves out
KEPT = b'kept-tbl'                      # one it carries
UNLOCK = b'the device file that unlocks it' * 4
ARTWORK = '<g id="wisp_panel"><path d="M0,0 L1,1" fill="#FFFFFF" /></g>\n'
KEY = 'Upgrade/Key.bin'
FILES = {'content/display/wisp.svg': b'<svg>wisp</svg>', 'content/table.bin': SECRET}

# The bundle's generator: the secret table from content/table.bin, the artwork from wisp.svg.
GENERATOR = """
export default async function generate({files, wanted}) {
  const svg = new TextDecoder().decode(files.get('content/display/wisp.svg'));
  const data = {}, fields = {};
  for (const {machine, symbol} of wanted.data) (data[machine] ??= {})[symbol] = files.get('content/table.bin');
  for (const {machine, field} of wanted.fields)
    (fields[machine] ??= {})[field] = svg === '<svg>wisp</svg>' ? %s : 'other';
  return {data, fields};
}
""" % json.dumps(ARTWORK)


def data_elf(alias=False, extra=(), secret=SECRET):
    """A Blackfin relocatable object whose .rodata holds a local data symbol (`secret`) and a global one (KEPT), base64;
    with `alias`, a second global name for the first half of it; `extra`: more global symbols, (name, bytes)."""
    rodata = secret + KEPT + b''.join(b for _n, b in extra)
    names = [b'wisp_secret', b'wisp_table', b'wisp_alias'] + [n.encode() for n, _b in extra]
    strtab = b'\0' + b'\0'.join(names) + b'\0'
    shstr = b'\0.rodata\0.symtab\0.strtab\0.shstrtab\0'
    syms = struct.pack('<IIIBBH', 0, 0, 0, 0, 0, 0)
    syms += struct.pack('<IIIBBH', 1, 0, 16, 0x01, 0, 1)                    # LOCAL OBJECT
    syms += struct.pack('<IIIBBH', 1 + len(names[0]) + 1, 16, 8, 0x11, 0, 1)  # GLOBAL OBJECT
    if alias:
        syms += struct.pack('<IIIBBH', len(names[0]) + len(names[1]) + 3, 0, 8, 0x11, 0, 1)
    at = len(SECRET + KEPT)
    for i, (_name, data) in enumerate(extra, 3):
        syms += struct.pack('<IIIBBH', sum(len(n) + 1 for n in names[:i]) + 1, at, len(data), 0x11, 0, 1)
        at += len(data)
    layout = []
    body = bytearray(52)
    for blob in (rodata, syms, strtab, shstr):
        layout.append((len(body), len(blob)))
        body += blob
        body += bytes(-len(body) % 4)
    table = len(body)
    body += bytes(5 * 40)
    body[0:7] = bytes([127, 69, 76, 70, 1, 1, 1])
    struct.pack_into('<HHI', body, 16, 1, 106, 1)
    struct.pack_into('<I', body, 32, table)
    struct.pack_into('<H', body, 40, 52)
    struct.pack_into('<HHH', body, 46, 40, 5, 4)
    for i, (name, kind, flags, link, info, align, stride) in enumerate(
            ((1, 1, 2, 0, 0, 4, 0), (9, 2, 0, 3, 2, 4, 16), (17, 3, 0, 0, 0, 1, 0), (25, 3, 0, 0, 0, 1, 0)), 1):
        offset, size = layout[i - 1]
        struct.pack_into('<10I', body, table + i * 40, name, kind, flags, 0, offset, size, link, info, align, stride)
    return base64.b64encode(bytes(body)).decode()


def kits(alias=False, extra=(), preview=b'\0asm' + SECRET + b'tail' + SECRET):
    site, combined = site_kit(), combined_kit()
    obj = next(o for o in combined['objects'] if o['name'] == 'wisp/voice.o')
    obj['bytes'] = data_elf(alias, extra)
    obj['sha256'] = hashlib.sha256(base64.b64decode(obj['bytes'])).hexdigest()
    wisp = next(m for m in combined['machines'] if m['id'] == 'wisp')
    wisp['artwork'] = ARTWORK
    wisp['preview'] = dict(wasm=base64.b64encode(preview).decode(), sha256='9' * 64)
    return site, combined


SPEC = dict(generator=GENERATOR, key=KEY, files=list(FILES), data=dict(wisp=['wisp_secret']), fields=dict(wisp=['artwork']))


def sealed(spec=SPEC, files=FILES, alias=False, **kit):
    site, combined = kits(alias, **kit)
    return site, combined, site_bundle.seal(site, combined, UNLOCK, 'your device folder', salt=SALT, iv=IV,
                                            generated=(spec, KEY, dict(files)))


def node(script, *arguments):
    source = "import * as b from './builder/site-bundle.mjs'; import {readFileSync} from 'node:fs';\n" + script
    result = subprocess.run(['node', '--input-type=module', '-e', source, *map(str, arguments)], cwd=ROOT,
                            capture_output=True, text=True, encoding='utf-8')
    if result.returncode:
        raise AssertionError(result.stderr)
    return json.loads(result.stdout)


# The builder's folder unlock: a folder of files (each a fake File that counts its reads; a webkitdirectory list,
# whose root is the chosen folder's name), the key from its unlock file, the payload opened, made and filled, then
# spliced. Prints the spliced kit and which files were read, or the error (and, for a file that opens no wrapped key,
# what the builder says of it).
UNLOCK_SCRIPT = """
const [kitPath, bundlePath, folderPath] = process.argv.slice(1);
const site = JSON.parse(readFileSync(kitPath, 'utf8'));
const listed = JSON.parse(readFileSync(folderPath, 'utf8'));
const read = [];
const files = listed.map(([path, text]) => ({name: path.split('/').at(-1), webkitRelativePath: path, size: text.length,
  async arrayBuffer() { read.push(path); return new TextEncoder().encode(text).buffer; }}));
let bundle, folder;
try {
  bundle = await b.readBundle(site, new Uint8Array(readFileSync(bundlePath)));
  folder = b.folderFromFiles(files);
  await folder.find(bundle.listing.unlock.folder);
  const opened = await b.readFolder(folder, [bundle.listing.unlock.folder]);
  const payload = await b.openBundle(bundle, await b.bundleKey(bundle, opened.get(bundle.listing.unlock.folder)));
  let unfilled = null;
  try { b.spliceBundle(site, payload); } catch (error) { unfilled = error.message; }
  const got = await b.readFolder(folder, Object.keys(payload.generated.files));
  const content = await b.makeGenerated(payload, got);
  const filled = await b.fillGenerated(payload, content);
  let missing = null;
  try { await b.fillGenerated(payload, new Map()); } catch (error) { missing = error.missing === true; }
  console.log(JSON.stringify({kit: b.spliceBundle(site, filled), read: read.sort(), unfilled, missing,
    digests: b.generatedDigests(payload).length}));
} catch (error) {
  const unsupported = error.wrongKey === true ? await b.unsupportedBuild(bundle, folder) : undefined;
  console.log(JSON.stringify({error: error.message, read: read.sort(), unsupported}));
}
"""


def latin(data):
    return data.decode('latin-1')


def unlock_folder(site, data, folder):
    """`folder`: [(relative path, bytes)]; bytes go through as Latin-1 text (each byte one character)."""
    with tempfile.TemporaryDirectory() as directory:
        paths = [Path(directory) / n for n in ('kit.json', 'bundle.json', 'folder.json')]
        paths[0].write_text(json.dumps(site), encoding='utf-8')
        paths[1].write_bytes(data)
        paths[2].write_text(json.dumps([[p, latin(b)] for p, b in folder]), encoding='utf-8')
        script = UNLOCK_SCRIPT.replace("new TextEncoder().encode(text).buffer",
                                       "Uint8Array.from(text, c => c.charCodeAt(0)).buffer")
        return node(script, *paths)


def device_folder(root='Copy', changes=None, extra=()):
    files = {KEY: UNLOCK, **FILES, **(changes or {})}
    out = [(f'{root}/{p.upper() if p.startswith("content/table") else p}', b) for p, b in files.items()]
    return out + [(f'{root}/{p}', b) for p, b in extra]


class SealTests(unittest.TestCase):
    def test_the_parts_named_are_left_out_and_pinned(self):
        site, combined, data = sealed()
        public, payload = site_bundle.unseal(data, UNLOCK)
        self.assertEqual(public['unlock']['folder'], KEY)
        g = payload['generated']
        self.assertEqual(g['generator'], GENERATOR)
        self.assertEqual(g['files'], {p: [hashlib.sha256(b).hexdigest()] for p, b in FILES.items()})
        digest = hashlib.sha256(SECRET).hexdigest()
        obj = next(o for o in payload['objects'] if o['name'] == 'wisp/voice.o')
        original = base64.b64decode(next(o for o in combined['objects'] if o['name'] == 'wisp/voice.o')['bytes'])
        at = original.find(SECRET)
        self.assertEqual(g['data'], [dict(list='objects', object='wisp/voice.o', machine='wisp', symbol='wisp_secret',
                                          offset=at, size=16, sha256=digest)])
        stored = base64.b64decode(obj['bytes'])
        self.assertEqual(stored[at:at + 16], bytes(16))
        self.assertIn(KEPT, stored)                       # a symbol no pattern names stays
        self.assertNotIn(SECRET, stored)
        # Both copies in the preview, and the artwork field, are left out too.
        self.assertEqual([(e['offset'], e['size']) for e in g['previews']], [(4, 16), (24, 16)])
        wisp = next(m for m in payload['machines'] if m['id'] == 'wisp')
        self.assertNotIn(SECRET, base64.b64decode(wisp['preview']['wasm']))
        self.assertNotIn('artwork', wisp)
        self.assertEqual(g['fields'], [dict(machine='wisp', field='artwork', sha256=site_bundle.field_digest(ARTWORK))])
        # Unfilled, the splice refuses it.
        with self.assertRaisesRegex(ValueError, 'generated content'):
            site_bundle.splice(site, payload)

    def test_a_spec_must_name_what_the_bundle_holds(self):
        with self.assertRaisesRegex(ValueError, 'No data symbol of wisp'):
            sealed(dict(SPEC, data=dict(wisp=['nothing_here'])))
        with self.assertRaisesRegex(ValueError, 'names a machine'):
            sealed(dict(SPEC, fields=dict(other=['artwork'])))
        with self.assertRaisesRegex(ValueError, 'Generated fields'):
            sealed(dict(SPEC, fields=dict(wisp=['name'])))
        with self.assertRaisesRegex(ValueError, 'glint has no artwork'):
            sealed(dict(SPEC, fields=dict(glint=['artwork'])))
        with self.assertRaisesRegex(ValueError, 'Invalid unlock folder path'):
            sealed(files={'../x': b'1'})
        with self.assertRaisesRegex(ValueError, 'Invalid unlock folder path'):
            sealed(files={'content/table.bin\n': b'1'})

    def test_overlapping_symbols_are_refused_and_parts_read_as_sealed(self):
        # An alias of part of a generated symbol could never be filled (its place no longer holds zeros).
        with self.assertRaisesRegex(ValueError, 'wisp_alias overlaps wisp_secret'):
            sealed(dict(SPEC, data=dict(wisp=['wisp_secret', 'wisp_alias'])), alias=True)
        # Without the alias, both symbols are read from the object as it was, not as zeroed so far.
        _site, _combined, data = sealed(dict(SPEC, data=dict(wisp=['wisp_secret', 'wisp_table'])), alias=True)
        g = site_bundle.unseal(data, UNLOCK)[1]['generated']
        self.assertEqual({e['symbol']: e['sha256'] for e in g['data']},
                         dict(wisp_secret=hashlib.sha256(SECRET).hexdigest(), wisp_table=hashlib.sha256(KEPT).hexdigest()))

    def test_symbols_with_the_same_bytes_may_share_a_preview_place(self):
        # wisp_twin holds SECRET too; the preview has one copy of it for both (the compiler merged them).
        twin = dict(SPEC, data=dict(wisp=['wisp_secret', 'wisp_twin']))
        site, combined, data = sealed(twin, extra=[('wisp_twin', SECRET)], preview=b'\0asm' + SECRET)
        g = site_bundle.unseal(data, UNLOCK)[1]['generated']
        self.assertEqual(sorted((e['symbol'], e['offset']) for e in g['previews']), [('wisp_secret', 4), ('wisp_twin', 4)])
        result = unlock_folder(site, data, device_folder())
        self.assertNotIn('error', result)
        self.assertEqual({k: v for k, v in result['kit'].items() if k != 'linked'},
                         {k: v for k, v in combined.items() if k != 'linked'})
        # A place that only partly overlaps another's is still refused: wisp_half is SECRET's second half and more.
        half = SECRET[8:] + b'and more'
        with self.assertRaisesRegex(ValueError, "wisp's preview: the bytes of wisp_secret overlap those of wisp_half"):
            sealed(dict(SPEC, data=dict(wisp=['wisp_secret', 'wisp_half'])), extra=[('wisp_half', half)],
                   preview=b'\0asm' + SECRET + b'and more')

    def test_a_symbol_inside_a_longer_ones_preview_place_is_filled_with_it(self):
        # wisp_long is SECRET and more (one table extending another): the preview holds SECRET alone once and again
        # inside wisp_long. The copy inside comes back with wisp_long's place; only the lone one is recorded for it.
        long = SECRET + b'and more'
        generator = GENERATOR.replace("files.get('content/table.bin')",
                                      "files.get(symbol === 'wisp_long' ? 'content/long.bin' : 'content/table.bin')")
        spec = dict(SPEC, generator=generator, files=[*FILES, 'content/long.bin'],
                    data=dict(wisp=['wisp_secret', 'wisp_long']))
        site, combined, data = sealed(spec, files=dict(FILES, **{'content/long.bin': long}),
                                      extra=[('wisp_long', long)], preview=b'\0asm' + SECRET + b'tail' + long)
        g = site_bundle.unseal(data, UNLOCK)[1]['generated']
        self.assertEqual(sorted((e['symbol'], e['offset']) for e in g['previews']), [('wisp_long', 24), ('wisp_secret', 4)])
        result = unlock_folder(site, data, device_folder(extra=[('content/long.bin', long)]))
        self.assertNotIn('error', result)
        self.assertEqual({k: v for k, v in result['kit'].items() if k != 'linked'},
                         {k: v for k, v in combined.items() if k != 'linked'})

    def test_seal_refuses_what_the_builder_would(self):
        with self.assertRaisesRegex(ValueError, 'over 64 MiB'):
            sealed(files=dict(FILES, **{'content/big.bin': bytes(64 * 1024 * 1024 + 1)}))
        with self.assertRaisesRegex(ValueError, 'over 256 MiB together'):
            sealed(files=dict(FILES, **{f'content/big{i}.bin': bytes(60 * 1024 * 1024) for i in range(5)}))
        site_bundle.field_digest([2 ** 53 - 1, -(2 ** 53 - 1)])
        for value in (2 ** 53, [-(2 ** 53)], {'a': 1.5}):
            with self.assertRaisesRegex(ValueError, r'within 2\^53'):
                site_bundle.field_digest(value)

    def test_the_folder_files_are_read_case_insensitively_and_the_key_checked(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for path, data in [(KEY.upper(), UNLOCK), *FILES.items()]:
                (root / path).parent.mkdir(parents=True, exist_ok=True)
                (root / path).write_bytes(data)
            spec_file = root / 'spec.json'
            (root / 'gen.mjs').write_text(GENERATOR, encoding='utf-8')
            spec_file.write_text(json.dumps(dict(SPEC, generator='gen.mjs')), encoding='utf-8')
            spec, key, files = site_bundle.generated_spec(spec_file, root, UNLOCK)
            self.assertEqual((spec['generator'], key, files), (GENERATOR, KEY, FILES))
            with self.assertRaisesRegex(ValueError, 'not the unlock file'):
                site_bundle.generated_spec(spec_file, root, UNLOCK + b'.')


OTHER_BUILD = b'another build of the device file' * 4
VERSION = 'Upgrade/version.txt'
# The generator reads the key file too (as one reading tables out of it would), and makes the same from either build.
BOTH = dict(SPEC, files=[KEY, *FILES])


def sealed_to_both(version=VERSION):
    site, combined = kits()
    files = {KEY: [UNLOCK, OTHER_BUILD], **FILES}
    return site, combined, site_bundle.seal(site, combined, [UNLOCK, OTHER_BUILD], 'your device folder', salt=SALT,
                                            iv=IV, generated=(BOTH, KEY, files), version=version)


# What the builder adds when a folder's build is not accepted: the listing's label, and to update the device.
NEED = ('These machines accept your device folder. If the device runs another version, update it, copy the folder '
        'over again and choose it here; if not, please report it.')


class BuildTests(unittest.TestCase):
    """Generated content sealed to two builds of the unlock file, each in its own folder."""

    def test_each_build_pins_its_files_and_unlocks_alike(self):
        site, combined, data = sealed_to_both()
        public, payload = site_bundle.unseal(data, OTHER_BUILD)
        self.assertEqual((public['unlock']['folder'], public['unlock']['version']), (KEY, VERSION))
        self.assertEqual(payload['generated']['files'][KEY],
                         sorted(hashlib.sha256(u).hexdigest() for u in (UNLOCK, OTHER_BUILD)))
        self.assertEqual(payload, site_bundle.unseal(data, UNLOCK)[1])
        expected = {k: v for k, v in combined.items() if k != 'linked'}
        for build in (UNLOCK, OTHER_BUILD):
            with self.subTest(build=build[:12]):
                result = unlock_folder(site, data, device_folder(changes={KEY: build}))
                self.assertNotIn('error', result)
                self.assertEqual({k: v for k, v in result['kit'].items() if k != 'linked'}, expected)

    def test_a_build_it_does_not_accept_says_so_with_its_version(self):
        site, _combined, data = sealed_to_both()
        third = device_folder(changes={KEY: b'a third build'}, extra=[(VERSION, b'1.2.3+4@abc\r\nsecond line\n')])
        result = unlock_folder(site, data, third)
        self.assertEqual(result['error'], 'This file does not unlock these machines.')
        self.assertEqual(result['unsupported'],
                         'The Key.bin in this folder is not one these machines support yet (version 1.2.3+4@abc). ' + NEED)
        # Without the version file, or with one the builder will not show, it says so without a version.
        for extra in ([], [(VERSION, bytes(5000))], [(VERSION, b'\x00\x01\n')]):
            with self.subTest(extra=len(extra)):
                result = unlock_folder(site, data, device_folder(changes={KEY: b'a third build'}, extra=extra))
                self.assertEqual(result['unsupported'],
                                 'The Key.bin in this folder is not one these machines support yet. ' + NEED)
        long = unlock_folder(site, data, device_folder(changes={KEY: b'a third build'}, extra=[(VERSION, b'v' * 200)]))
        self.assertIn('(version ' + 'v' * 79 + '\u2026)', long['unsupported'])
        # A listing without a version file says the same without one.
        site, _combined, data = sealed_to_both(version=None)
        result = unlock_folder(site, data, device_folder(changes={KEY: b'a third build'}, extra=[(VERSION, b'1.2.3')]))
        self.assertEqual(result['unsupported'],
                         'The Key.bin in this folder is not one these machines support yet. ' + NEED)

    def test_a_version_file_is_only_a_folder_path(self):
        with self.assertRaisesRegex(ValueError, 'path in the unlock folder'):
            site_bundle.seal(*kits(), UNLOCK, 'your device folder', salt=SALT, iv=IV, version=VERSION)
        with self.assertRaisesRegex(ValueError, 'Invalid unlock folder path'):
            sealed_to_both(version='../version.txt')
        document = json.loads(sealed_to_both()[2])
        self.assertFalse(site_bundle.valid_unlock({k: v for k, v in document['unlock'].items() if k != 'folder'}))

    def test_seal_reads_one_folder_per_build(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name, build in (('a', UNLOCK), ('b', OTHER_BUILD)):
                for path, data in [(KEY, build), *FILES.items()]:
                    (root / name / path).parent.mkdir(parents=True, exist_ok=True)
                    (root / name / path).write_bytes(data)
            spec_file = root / 'spec.json'
            (root / 'gen.mjs').write_text(GENERATOR, encoding='utf-8')
            spec_file.write_text(json.dumps(dict(BOTH, generator='gen.mjs')), encoding='utf-8')
            _spec, key, files = site_bundle.generated_spec(spec_file, [root / 'a', root / 'b'], [UNLOCK, OTHER_BUILD])
            self.assertEqual((key, files), (KEY, {KEY: [UNLOCK, OTHER_BUILD], **FILES}))
            with self.assertRaisesRegex(ValueError, 'not one of the unlock files'):
                site_bundle.generated_spec(spec_file, [root / 'a', root / 'b'], [UNLOCK, UNLOCK + b'.'])
            with self.assertRaisesRegex(ValueError, 'Every unlock file must be the Upgrade/Key.bin of one of the folders'):
                site_bundle.generated_spec(spec_file, [root / 'a'], [UNLOCK, OTHER_BUILD])
            # The command line pairs one folder with each unlock file.
            for name, value in (('site.json', kits()[0]), ('combined.json', kits()[1])):
                (root / name).write_text(json.dumps(value), encoding='utf-8')
            common = ['seal', '--site', str(root / 'site.json'), '--combined', str(root / 'combined.json'),
                      '--unlock', str(root / 'a' / KEY), '--unlock', str(root / 'b' / KEY), '--label', 'your device folder',
                      '--generated', str(spec_file), '--folder', str(root / 'a'), '--name', 'both', '--out', str(root / 'out')]
            with contextlib.redirect_stdout(io.StringIO()):
                site_bundle.main([*common, '--folder', str(root / 'b'), '--unlock-version', VERSION])
            data = (root / 'out/both.json').read_bytes()
            self.assertEqual(site_bundle.unseal(data, UNLOCK), site_bundle.unseal(data, OTHER_BUILD))
            with contextlib.redirect_stderr(io.StringIO()) as error, self.assertRaises(SystemExit):
                site_bundle.main(common)
            self.assertIn('one --folder per --unlock', error.getvalue())


class BuilderTests(unittest.TestCase):
    def test_a_folder_unlocks_makes_and_fills_what_was_sealed(self):
        site, combined, data = sealed()
        # The chosen folder holds the copy one level down, with other files the builder never reads.
        result = unlock_folder(site, data, device_folder('Parent/Copy', extra=[('user/song.wav', b'never read')]))
        self.assertNotIn('error', result)
        self.assertEqual(result['read'], sorted(f'Parent/Copy/{p}' for p in (KEY, 'content/display/wisp.svg', 'CONTENT/TABLE.BIN')))
        self.assertIn('generated content', result['unfilled'])
        self.assertTrue(result['missing'])
        self.assertEqual(result['digests'], 2)
        expected = {k: v for k, v in combined.items() if k != 'linked'}
        self.assertEqual({k: v for k, v in result['kit'].items() if k != 'linked'}, expected)

    def test_a_changed_or_missing_file_or_a_wrong_result_is_refused(self):
        site, _combined, data = sealed()
        result = unlock_folder(site, data, device_folder(changes={'content/display/wisp.svg': b'<svg>other</svg>'}))
        self.assertIn('content/display/wisp.svg in this folder is not the file', result['error'])
        folder = [e for e in device_folder() if not e[0].endswith('wisp.svg')]
        self.assertIn('lacks content/display/wisp.svg', unlock_folder(site, data, folder)['error'])
        self.assertIn('is not in this folder', unlock_folder(site, data, [e for e in device_folder() if 'Key' not in e[0]])['error'])
        twice = device_folder('A') + device_folder('B')
        self.assertIn('more than once', unlock_folder(site, data, twice)['error'])
        # A generator whose output differs from what was sealed unlocks nothing.
        _site, _combined, wrong = sealed(dict(SPEC, generator=GENERATOR.replace('svg ===', 'svg !==')))
        self.assertIn('did not make what these machines were sealed with (wisp)', unlock_folder(site, wrong, device_folder())['error'])
        # One that fails says its own error.
        _site, _combined, failing = sealed(dict(SPEC, generator='export default async () => { throw new Error("no table"); };'))
        self.assertIn('generator failed: no table', unlock_folder(site, failing, device_folder())['error'])

    def test_the_key_is_looked_for_two_levels_down_in_one_place(self):
        site, _combined, data = sealed()
        self.assertNotIn('error', unlock_folder(site, data, device_folder('Top/A/B')))
        self.assertIn('is not in this folder', unlock_folder(site, data, device_folder('Top/A/B/C'))['error'])
        # The shallowest copy wins; a second at the same level is refused.
        result = unlock_folder(site, data, device_folder('Top/A') + device_folder('Top/X/B', {KEY: b'not the key'}))
        self.assertNotIn('error', result)
        self.assertIn('Top/A/Upgrade/Key.bin', result['read'])
        self.assertIn('more than once', unlock_folder(site, data, device_folder('Top/A') + device_folder('Top/B'))['error'])
        # A copy too deep to count does not get in the way.
        self.assertNotIn('error', unlock_folder(site, data, device_folder('Top/A') + device_folder('Top/X/Y/Z')))


# A grayscale design with its own display units (SDK 1.45): the grey unit holds other bytes under the secret's name,
# made from another file as the grayscale look's, and its artwork is made too.
GREY = bytes(range(140, 156))
GREY_ARTWORK = ARTWORK.replace('#FFFFFF', '#BBBBBB')
GREY_FILES = dict(FILES, **{'content/grey.bin': GREY})
GREY_GENERATOR = """
export default async function generate({files, wanted}) {
  const data = {}, fields = {}, grey = {};
  for (const {machine, symbol, look} of wanted.data)
    ((look === 'grayscale' ? grey : data)[machine] ??= {})[symbol] = files.get(look === 'grayscale' ? 'content/grey.bin' : 'content/table.bin');
  for (const {machine, field} of wanted.fields) (fields[machine] ??= {})[field] = field === 'artwork' ? %s : %s;
  return {data, fields, grayscale: {data: grey}};
}
""" % (json.dumps(ARTWORK), json.dumps(GREY_ARTWORK))


class GrayscaleDesignTests(unittest.TestCase):
    def test_a_design_with_its_own_units_is_sealed_and_made_again_as_its_look(self):
        site, combined = kits()
        wisp = next(m for m in combined['machines'] if m['id'] == 'wisp')
        wisp.update(grayscaleArtwork=GREY_ARTWORK, grayscaleCode=True)
        # Its own preview holds its grey table and the shared one.
        wisp['preview']['grayscale'] = dict(wasm=base64.b64encode(b'\0asm' + GREY + b'mid' + SECRET).decode(), sha256='8' * 64)
        unit = data_elf(secret=GREY)
        combined['graphicsObjects'] = dict(grayscale=[dict(name='wisp/voice.o', owner='wisp', bytes=unit,
                                                           sha256=hashlib.sha256(base64.b64decode(unit)).hexdigest())])
        spec = dict(SPEC, generator=GREY_GENERATOR, files=list(GREY_FILES), grayscaleData=dict(wisp=['wisp_secret']),
                    fields=dict(wisp=['artwork', 'grayscaleArtwork']))
        data = site_bundle.seal(site, combined, UNLOCK, 'your device folder', salt=SALT, iv=IV,
                                generated=(spec, KEY, dict(GREY_FILES)))
        _public, payload = site_bundle.unseal(data, UNLOCK)
        g = payload['generated']
        self.assertEqual(sorted((e['list'], e['sha256']) for e in g['data']),
                         sorted([('objects', hashlib.sha256(SECRET).hexdigest()),
                                 ('graphicsObjects', hashlib.sha256(GREY).hexdigest())]))
        self.assertNotIn(GREY, base64.b64decode(payload['graphicsObjects'][0]['bytes']))
        self.assertEqual(sorted(e['field'] for e in g['fields']), ['artwork', 'grayscaleArtwork'])
        self.assertNotIn('grayscaleArtwork', next(m for m in payload['machines'] if m['id'] == 'wisp'))
        # The original preview holds the original's parts only; the design's, both looks'.
        self.assertEqual(sorted((e.get('preview', ''), e.get('look', ''), e['offset']) for e in g['previews']),
                         [('', '', 4), ('', '', 24), ('grayscale', '', 23), ('grayscale', 'grayscale', 4)])
        grey_preview = base64.b64decode(next(m for m in payload['machines'] if m['id'] == 'wisp')['preview']['grayscale']['wasm'])
        self.assertNotIn(GREY, grey_preview)
        self.assertNotIn(SECRET, grey_preview)
        folder = [(f'Copy/{p}', b) for p, b in {KEY: UNLOCK, **GREY_FILES}.items()]
        result = unlock_folder(site, data, folder)
        self.assertNotIn('error', result)
        self.assertEqual({k: v for k, v in result['kit'].items() if k != 'linked'},
                         {k: v for k, v in combined.items() if k != 'linked'})


    def test_without_grayscale_rules_a_design_keeps_its_units_and_artwork_in_the_payload(self):
        # The design ships sealed: only the original units' parts and fields are made at unlock.
        site, combined = kits()
        wisp = next(m for m in combined['machines'] if m['id'] == 'wisp')
        wisp.update(grayscaleArtwork=GREY_ARTWORK, grayscaleCode=True)
        unit = data_elf(secret=GREY)
        combined['graphicsObjects'] = dict(grayscale=[dict(name='wisp/voice.o', owner='wisp', bytes=unit,
                                                           sha256=hashlib.sha256(base64.b64decode(unit)).hexdigest())])
        data = site_bundle.seal(site, combined, UNLOCK, 'your device folder', salt=SALT, iv=IV,
                                generated=(SPEC, KEY, dict(FILES)))
        _public, payload = site_bundle.unseal(data, UNLOCK)
        self.assertEqual([e['list'] for e in payload['generated']['data']], ['objects'])
        self.assertEqual(payload['graphicsObjects'][0]['bytes'], unit)
        self.assertEqual(next(m for m in payload['machines'] if m['id'] == 'wisp')['grayscaleArtwork'], GREY_ARTWORK)
        result = unlock_folder(site, data, device_folder())
        self.assertNotIn('error', result)
        self.assertEqual({k: v for k, v in result['kit'].items() if k != 'linked'},
                         {k: v for k, v in combined.items() if k != 'linked'})
        # A grayscaleData rule matching none of the design's units is refused, as a data rule is.
        for rules in (dict(wisp=['no_such_symbol']), dict(wisp=['wisp_secret'])):
            with self.subTest(rules=rules):
                design = [] if rules['wisp'] == ['wisp_secret'] else combined['graphicsObjects']['grayscale']
                kit = dict(combined, graphicsObjects=dict(grayscale=design)) if design else \
                    {k: v for k, v in combined.items() if k != 'graphicsObjects'}
                with self.assertRaisesRegex(ValueError, "grayscale design units matches"):
                    site_bundle.seal(site, kit, UNLOCK, 'your device folder', salt=SALT, iv=IV,
                                     generated=(dict(SPEC, grayscaleData=rules), KEY, dict(FILES)))


    def test_a_design_unit_still_holding_a_generated_part_is_refused(self):
        # Its headers recompiled the same data: unless grayscaleData names it there, those bytes would ship sealed.
        site, combined = kits()
        wisp = next(m for m in combined['machines'] if m['id'] == 'wisp')
        wisp.update(grayscaleArtwork=GREY_ARTWORK, grayscaleCode=True)
        unit = data_elf(secret=SECRET)
        combined['graphicsObjects'] = dict(grayscale=[dict(name='wisp/voice.o', owner='wisp', bytes=unit,
                                                           sha256=hashlib.sha256(base64.b64decode(unit)).hexdigest())])
        with self.assertRaisesRegex(ValueError, 'still holds the bytes of wisp_secret'):
            site_bundle.seal(site, combined, UNLOCK, 'your device folder', salt=SALT, iv=IV,
                             generated=(SPEC, KEY, dict(FILES)))
        # Named there too, it is cut from the design unit as well, and the bundle seals.
        data = site_bundle.seal(site, combined, UNLOCK, 'your device folder', salt=SALT, iv=IV,
                                generated=(dict(SPEC, grayscaleData=dict(wisp=['wisp_secret'])), KEY, dict(FILES)))
        _public, payload = site_bundle.unseal(data, UNLOCK)
        self.assertNotIn(SECRET, base64.b64decode(payload['graphicsObjects'][0]['bytes']))


if __name__ == '__main__':
    unittest.main()
