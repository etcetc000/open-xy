"""Bundles of machine files (opxy-site-bundle/4): loadable packages sealed for a site whose OS loads machines from
files, with generated content left out of the files and made again at unlock (docs/catalog.md#bundles-of-machine-files)."""
import base64
import contextlib
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import zlib

from tooling import screen, site_bundle
from tooling.loadable import container, packing, reference_loader, verifier, xymod
from tooling.machines import reserved_name
from tooling.native.loaded import package_record

ROOT = Path(__file__).resolve().parents[1]
UNLOCK = b'the device file that unlocks it' * 4
SALT, IV = bytes(range(32)), bytes(range(100, 112))
KEY = 'Upgrade/Key.bin'
SECRET = bytes(range(40, 72))           # a data symbol the bundle leaves out
KEPT = b'kept-tbl'                      # one it carries
RECORD = reference_loader.MACHINE_RECORD_BYTES
ARTWORK = '<g id="wisp_panel"><path d="M0,0 L1,1" fill="#FFFFFF" /></g>\n'
# Its own presets: one named past ASCII (Python escapes it), the default, whose parameters the manifest repeats.
PRESETS = {'default': {'type': 'Wisp', 'version': 4, 'engine': {'params': [1, 2, 3, 4, 5, 6, 7, 8]}},
           'bright-air': {'type': 'Wisp', 'version': 4, 'name': 'Brîght', 'engine': {'params': [9, 2, 3, 4, 5, 6, 7, 8]}}}
# A grayscale design of the artwork, which only a preview file holds.
GREY = '<g id="wisp_grey"><path d="M5,5 L9,9" fill="#777777" /></g>\n'
FOLDER = {'content/table.bin': SECRET, 'content/art.svg': ARTWORK.encode(), 'content/presets.json': json.dumps(PRESETS).encode(),
          'content/grey.svg': GREY.encode()}

# The bundle's generator: the table, the artwork and the presets from the folder's files.
GENERATOR = """
export default async function generate({files, wanted}) {
  const text = path => new TextDecoder().decode(files.get(path));
  const data = {}, fields = {};
  for (const {machine, symbol} of wanted.data) (data[machine] ??= {})[symbol] = files.get('content/table.bin');
  for (const {machine, field} of wanted.fields)
    (fields[machine] ??= {})[field] = field === 'artwork' ? text('content/art.svg') :
      field === 'grayscaleArtwork' ? text('content/grey.svg') : JSON.parse(text('content/presets.json'));
  return {data, fields};
}
"""
SPEC = dict(generator=GENERATOR, key=KEY, files=list(FOLDER), data=dict(wisp=['wisp_secret']),
            fields=dict(wisp=['artwork', 'presets']))


SCRATCH = []


def scratch(prefix):
    """A fresh folder, removed after this module's tests."""
    SCRATCH.append(Path(tempfile.mkdtemp(prefix=prefix)))
    return SCRATCH[-1]


def tearDownModule():
    for path in SCRATCH:
        shutil.rmtree(path, ignore_errors=True)


def made(secret=SECRET, artwork=ARTWORK, presets=PRESETS, grey=GREY):
    """What the generator makes from a folder (fill_packages's input)."""
    return dict(data=dict(wisp=dict(wisp_secret=secret)),
                fields=dict(wisp=dict(artwork=artwork, presets=presets, grayscaleArtwork=grey)))


INTERFACE = f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}'


def package(id='wisp', name='Wisp', secret=SECRET, fixups=(), presets=PRESETS, tail=b'', more=None, artwork=True, art=ARTWORK):
    """A whole synth's file: its record, then the secret table, the kept one and `tail`; its artwork, presets and `more`
    in CONT. It states this runtime's interface, as a file using its newest exports does."""
    image = bytes(RECORD) + secret + KEPT + tail
    part = dict(image=image, bss=0, align=32, entries=[0], imports=[], fixups=list(fixups))
    head = container.manifest(id, name, 'synth', licence='MIT', own_page=artwork, description=f'A {name.lower()}.')
    data = container.pack(head, [(b'MACH', container.encode_part(part))])
    files = {f'display/{name}.svg': screen.compose(art.encode())} if artwork else {}
    files.update({f'presets/{id}/{n}.json': (json.dumps(p, indent=2) + '\n').encode() for n, p in presets.items()})
    fields = container.unpack(packing.with_content(data, {**files, **(more or {})}))
    fields['manifest']['imports'] = {xymod.IMPORT: INTERFACE}
    return container.pack(sections=fields.pop('sections'), **fields)


# A preview module (tooling/package_preview.py): its secret table compiled in again, between other bytes.
WASM = b'\0asm\1\0\0\0' + bytes(range(200, 230)) + SECRET + b'wasm-tail-bytes!'


def preview(id='wisp', artwork=ARTWORK, wasm=WASM, digest=None, grey=None):
    """A machine's preview file as the packer writes it: compact JSON, its artwork, grayscale design and module."""
    record = dict(schema='open-xy.package-preview', schema_version=1, id=id, artwork=artwork, positions=[[0, 0]], pages=False,
                  **({'grayscaleArtwork': grey} if grey else {}),
                  preview=dict(wasm=base64.b64encode(wasm).decode('ascii'), sha256=hashlib.sha256(wasm).hexdigest(),
                               graphics=dict(nodes=['wisp_node_0'], asset_sha256=digest or hashlib.sha256(artwork.encode()).hexdigest(),
                                             **({'grayscale_sha256': hashlib.sha256(grey.encode()).hexdigest()} if grey else {})),
                               defaults=[0]))
    return json.dumps(record, separators=(',', ':')).encode('ascii')


def folder(packages, places=True, source=None, previews=None, art=ARTWORK):
    """A packages folder as tooling/native/loaded.py package_machines writes it, with its places records and with
    `previews` (ID -> preview file bytes) beside its files."""
    out = scratch('opxy-bundle-packages-')
    records = []
    for id, data in packages.items():
        (out / f'{id}.xymod').write_bytes(data)
        verified = verifier.verify_package(data, id)
        records.append(package_record(SimpleNamespace(id=id, title=None), data, verified, source))
        if id in (previews or {}):
            (out / f'{id}.preview.json').write_bytes(previews[id])
            records[-1].update(controls=['Tone'], preview=dict(file=f'{id}.preview.json', bytes=len(previews[id]),
                                                                sha256=hashlib.sha256(previews[id]).hexdigest()))
        if places:
            record = dict(id=id, sha256=verified['sha256'],
                          symbols=dict(MACH=[['wisp_secret', RECORD, len(SECRET)], ['wisp_kept', RECORD + len(SECRET), 8]]),
                          artwork=dict(path=f'display/{container.unpack(data)["manifest"]["name"]}.svg',
                                       offset=screen.template().index(b'</svg>'), size=len(art.encode())),
                          presets=sorted(PRESETS), made_default=False)
            (out / f'{id}.places.json').write_text(json.dumps(record), encoding='utf-8')
    interface = f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}'
    (out / 'index.json').write_text(json.dumps(dict(
        schema=verifier.INDEX_SCHEMA, schema_version=1, device=xymod.DEVICE, format=xymod.STANDARD, interface=interface,
        imports={xymod.IMPORT: interface}, packages=records)), encoding='utf-8')
    return out


def places_of(directory):
    return {p.name[:-len('.places.json')]: json.loads(p.read_text(encoding='utf-8')) for p in Path(directory).glob('*.places.json')}


def site_kit(**loader):
    """A loader-base site kit: one built-in machine, one package of its own, reserved numbers for `wisp`."""
    loader = {**dict(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}', format=xymod.STANDARD, device=xymod.DEVICE,
                     capabilities=list(xymod.CAPABILITIES)), **loader}
    return dict(format='opxy-browser-kit/1', version='0.0.9', machines=[dict(id='pluck', prefix='pluck', kind='effect')],
                extensions=[], objects=[], fixed={}, loader=loader,
                reserved=[dict(machine=reserved_name('wisp'), numbers=dict(engine=250, page=250))],
                packages=dict(schema=verifier.INDEX_SCHEMA, schema_version=1, device=xymod.DEVICE, format=xymod.STANDARD,
                              interface=loader['interface'], imports={xymod.IMPORT: loader['interface']},
                              packages=[dict(id='ember', file='ember.xymod')]))


def seal(directory, generated=True, site=None, spec=SPEC, files=None, record=None, **options):
    """A bundle of the folder's packages; with generated content from FOLDER (or `files`), and `record` added to the
    places record of wisp."""
    places = places_of(directory)
    if record:
        places['wisp'].update(record)
    return site_bundle.seal_packages(site or site_kit(), directory, UNLOCK, 'your device folder', places, salt=SALT, iv=IV,
                                     generated=(spec, KEY, dict(files or FOLDER)) if generated else None, **options)


def node(script, *arguments):
    source = "import * as b from './builder/site-bundle.mjs'; import {readFileSync} from 'node:fs';\n" + script
    result = subprocess.run(['node', '--input-type=module', '-e', source, *map(str, arguments)], cwd=ROOT,
                            capture_output=True, text=True, encoding='utf-8')
    if result.returncode:
        raise AssertionError(result.stderr)
    return json.loads(result.stdout)


# The builder's unlock of a format-4 bundle by its folder: key, payload, made, filled, spliced. Prints the spliced
# kit's packages, each bundle file's SHA-256 (as bundledFile holds it), and what generatedDigests names; or the error.
UNLOCK_SCRIPT = """
const [kitPath, bundlePath, folderPath] = process.argv.slice(1);
const site = JSON.parse(readFileSync(kitPath, 'utf8'));
const listed = JSON.parse(readFileSync(folderPath, 'utf8'));
const hex = async bytes => [...new Uint8Array(await crypto.subtle.digest('SHA-256', bytes))].map(b => b.toString(16).padStart(2, '0')).join('');
try {
  const bundle = await b.readBundle(site, new Uint8Array(readFileSync(bundlePath)));
  const files = new Map(listed.map(([path, text]) => [path, Uint8Array.from(Buffer.from(text, 'base64'))]));
  const payload = await b.openBundle(bundle, await b.bundleKey(bundle, files.get(bundle.listing.unlock.folder)));
  let unfilled = null;
  try { b.spliceBundle(site, payload); } catch (error) { unfilled = error.message; }
  const content = await b.makeGenerated(payload, files);
  bundle.payload = await b.fillGenerated(payload, content);
  const kit = b.spliceBundle(site, bundle.payload);
  const bytes = await Promise.all(kit.packages.packages.map(async p => [p.id, (d => d && hex(d))(b.bundledFile([bundle], p))]));
  const greys = kit.packages.packages.filter(p => p.grayscale).map(p => ({id: p.id, ...p.grayscale, previewFile: p.grayscale.preview}));
  const grayscale = Object.fromEntries(await Promise.all(greys.map(async g => [g.id, [await hex(b.bundledFile([bundle], g)),
    g.preview ? await hex(b.bundledPreview([bundle], g)) : null]])));
  const previews = Object.fromEntries(await Promise.all(kit.packages.packages.filter(p => p.preview).map(async p =>
    [p.id, await hex(b.bundledPreview([bundle], {...p, previewFile: p.preview}))])));
  console.log(JSON.stringify({packages: kit.packages.packages, bytes: Object.fromEntries(await Promise.all(bytes.map(async ([id, d]) => [id, await d]))),
    digests: b.generatedDigests(payload), unfilled, previews, grayscale}));
} catch (error) { console.log(JSON.stringify({error: error.message})); }
"""


class Sealing(unittest.TestCase):
    def setUp(self):
        self.data = package()
        self.directory = folder(dict(wisp=self.data))
        self.index = json.loads((self.directory / 'index.json').read_text(encoding='utf-8'))

    def test_a_bundle_of_whole_files_opens_and_adds_them_to_the_sites_packages(self):
        public, payload = site_bundle.unseal(seal(self.directory, generated=False), UNLOCK)
        self.assertEqual(public['format'], 'opxy-site-bundle/4')
        self.assertEqual(public['machines'], [dict(id='wisp', name='Wisp', kind='synth', description='A wisp.')])
        self.assertEqual(public['requires'], dict(
            device=xymod.DEVICE, format=xymod.STANDARD, ids=['wisp'], interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}',
            needs=['content.artwork', 'content.catalog', 'content.presets'], reserved={reserved_name('wisp'): dict(engine=250, page=250)}))
        # Its index entry carries no content list (it names the presets): that is its file's, put back on splicing.
        entry = payload['packages'][0]['entry']
        self.assertNotIn('content', entry)
        self.assertEqual(base64.b64decode(payload['packages'][0]['bytes']), self.data)
        kit = site_bundle.splice(site_kit(), payload)
        self.assertEqual([p['id'] for p in kit['packages']['packages']], ['ember', 'wisp'])
        self.assertEqual(kit['packages']['packages'][1], self.index['packages'][0])

    def test_generated_parts_are_zeros_in_the_payload_and_nowhere_in_it(self):
        bundle = seal(self.directory)
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        plain = site_bundle.canonical(payload)
        holed = base64.b64decode(payload['packages'][0]['bytes'])
        name, preset = 'bright-air', (json.dumps(PRESETS['bright-air'], indent=2) + '\n').encode()
        for part in (SECRET, ARTWORK.encode(), json.dumps(ARTWORK).encode()[1:-1], preset, json.dumps(preset.decode())[1:-1].encode(),
                     name.encode(), b'[1, 2, 3, 4, 5, 6, 7, 8]', b'Br\\u00eeght'):
            self.assertNotIn(part, plain)
            self.assertNotIn(part, holed)
        self.assertIn(KEPT, holed)
        places = payload['generated']['places']
        self.assertEqual(sorted({(p.get('symbol') or p.get('field') or 'crc ' + p['checksum'], p.get('part')) for p in places}),
                         [('artwork', None), ('crc CONT', None), ('crc MACH', None), ('crc file', None), ('presets', 'file'),
                          ('presets', 'name'), ('presets', 'params'), ('wisp_secret', None)])
        # Each name sits in CONT and in the manifest's content list; every place is zeros.
        self.assertEqual(sum(p.get('part') == 'name' for p in places), 4)
        self.assertTrue(all(not any(holed[p['offset']:p['offset'] + p['size']]) for p in places))
        # Only places: no part's digest, and the file's own digest is the entry's.
        self.assertTrue(all(set(p) <= {'machine', 'offset', 'size', 'symbol', 'field', 'part', 'preset', 'checksum'} for p in places))
        self.assertEqual(sorted(payload['generated']), ['files', 'generator', 'places'])
        # What the generator makes puts the file back byte for byte.
        filled = site_bundle.fill_packages(payload, made())
        self.assertEqual(base64.b64decode(filled['packages'][0]['bytes']), self.data)

    def test_the_same_bytes_elsewhere_in_the_file_are_left_out_too(self):
        # A copy of the secret table after the kept one (a constant the compiler placed twice).
        data = package(tail=SECRET)
        _public, payload = site_bundle.unseal(seal(folder(dict(wisp=data))), UNLOCK)
        holed = base64.b64decode(payload['packages'][0]['bytes'])
        self.assertEqual(data.count(SECRET), 2)
        self.assertNotIn(SECRET, holed)
        self.assertEqual(len([p for p in payload['generated']['places'] if p.get('symbol') == 'wisp_secret']), 2)
        self.assertEqual(base64.b64decode(site_bundle.fill_packages(payload, made())['packages'][0]['bytes']), data)

    def test_a_fix_up_in_a_generated_symbol_and_text_a_browser_writes_otherwise_are_refused(self):
        fixed = folder(dict(wisp=package(fixups=[(RECORD + 4, xymod.WORD, xymod.BASE_PART, 0, 0)])))
        with self.assertRaisesRegex(ValueError, 'a fix-up writes into wisp_secret'):
            seal(fixed)
        for value in (0.5, {'3': 1}):
            presets = dict(PRESETS, default=dict(PRESETS['default'], extra=value))
            with self.subTest(value=value), self.assertRaisesRegex(ValueError, 'a browser writes otherwise'):
                seal(folder(dict(wisp=package(presets=presets))))
        with self.assertRaisesRegex(ValueError, 'no places record'):
            seal(folder(dict(wisp=self.data), places=False))
        extension = folder(dict(wisp=self.data))
        index = json.loads((extension / 'index.json').read_text(encoding='utf-8'))
        index['packages'][0]['kind'] = 'extension'
        (extension / 'index.json').write_text(json.dumps(index), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'Unsupported|not extensions|index metadata'):
            seal(extension)

    def test_a_wrong_file_a_changed_payload_or_other_content_unlocks_nothing(self):
        bundle = seal(self.directory)
        with self.assertRaisesRegex(ValueError, 'does not unlock'):
            site_bundle.unseal(bundle, UNLOCK + b'!')
        document = json.loads(bundle)
        sealed = bytearray(base64.b64decode(document['payload']))
        sealed[40] ^= 1
        document['payload'] = base64.b64encode(bytes(sealed)).decode()
        with self.assertRaisesRegex(ValueError, 'does not unlock'):
            site_bundle.unseal(json.dumps(document).encode(), UNLOCK)
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        for other in (made(secret=bytes(32)), made(artwork=ARTWORK.replace('1,1', '2,2')),
                      made(presets=dict(PRESETS, default=dict(PRESETS['default'], version=5)))):
            with self.assertRaisesRegex(ValueError, 'did not make what these machines were sealed with'):
                site_bundle.fill_packages(payload, other)
        # A changed file in the folder: its index entry's SHA-256 is no longer the file's.
        changed = folder(dict(wisp=self.data))
        (changed / 'wisp.xymod').write_bytes(package(secret=bytes(reversed(SECRET))))
        with self.assertRaisesRegex(ValueError, 'index metadata does not match'):
            seal(changed)

    def test_it_opens_against_later_kits_whose_loader_takes_it_and_no_other(self):
        requires = json.loads(seal(self.directory))['requires']
        later = site_kit(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR + 3}')
        later.update(version='0.1.0', format='opxy-browser-kit/9', objects=[dict(name='sdk/new.o', owner=None, sha256='1' * 64)],
                     machines=[*later['machines'], dict(id='glow', prefix='glow', kind='synth')], profileSource='e30=')
        self.assertIsNone(site_bundle.unmet(later, requires))
        no_loader = site_kit()
        del no_loader['loader']
        reserved = site_kit()
        reserved['reserved'][0]['numbers']['engine'] = 249
        taken = site_kit()
        taken['packages']['packages'].append(dict(id='wisp'))
        built_in = site_kit()
        built_in['machines'].append(dict(id='wisp', prefix='wisp', kind='synth'))
        for kit, missing in ((no_loader, 'loader'), (site_kit(interface=f'{xymod.ABI_MAJOR + 1}.0'), 'interface'),
                             (site_kit(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR - 1}'), 'interface'),
                             (site_kit(capabilities=['memory.voices']), 'content.artwork'), (site_kit(device='other'), 'device'),
                             (site_kit(format=5), 'format'), (reserved, reserved_name('wisp')), (taken, 'wisp'), (built_in, 'wisp')):
            with self.subTest(missing=missing):
                self.assertEqual(site_bundle.unmet(kit, requires), missing)
        # It is sealed only for a site that takes it.
        with self.assertRaisesRegex(ValueError, 'does not take these packages \\(interface\\)'):
            seal(self.directory, site=site_kit(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR - 1}'))

    def test_the_command_seals_a_folder_of_files_and_checks_it_against_a_later_site(self):
        out = scratch('opxy-bundle-out-')
        site, unlock_folder = out / 'kit.json', out / 'device'
        site.write_text(json.dumps(site_kit()), encoding='utf-8')
        for path, data in {**FOLDER, KEY: UNLOCK}.items():
            (unlock_folder / path).parent.mkdir(parents=True, exist_ok=True)
            (unlock_folder / path).write_bytes(data)
        (out / 'generator.mjs').write_text(GENERATOR, encoding='utf-8')
        (out / 'spec.json').write_text(json.dumps(dict(SPEC, generator='generator.mjs')), encoding='utf-8')
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            site_bundle.main(['seal', '--site', str(site), '--packages', str(self.directory), '--unlock',
                              str(unlock_folder / KEY), '--label', 'your device folder', '--generated', str(out / 'spec.json'),
                              '--folder', str(unlock_folder), '--name', 'files', '--out', str(out / 'bundles')])
        bundle = (out / 'bundles/files.json').read_bytes()
        self.assertIn(hashlib.sha256(bundle).hexdigest(), printed.getvalue())
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        self.assertEqual(base64.b64decode(site_bundle.fill_packages(payload, made())['packages'][0]['bytes']), self.data)
        later = site_kit(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR + 1}')
        site.write_text(json.dumps(later), encoding='utf-8')
        with contextlib.redirect_stdout(io.StringIO()) as said:
            site_bundle.main(['check', '--site', str(site), '--bundle', str(out / 'bundles/files.json')])
        self.assertIn('holds everything the bundle relies on', said.getvalue())
        # Privately, against the original files: what of the generated content is still in it.
        with contextlib.redirect_stdout(io.StringIO()) as said, self.assertRaises(SystemExit) as exited:
            site_bundle.main(['leftovers', '--bundle', str(out / 'bundles/files.json'), '--unlock', str(unlock_folder / KEY),
                              '--packages', str(self.directory)])
        self.assertEqual(exited.exception.code, 1)  # the short runs of JSON keys every preset has
        self.assertRegex(said.getvalue(), r'wisp presets at \d+ \(\+\d+\): \d+ bytes in wisp\.xymod as sealed at \d+')
        with self.assertRaises(SystemExit):
            with contextlib.redirect_stderr(io.StringIO()):
                site_bundle.main(['seal', '--site', str(site), '--combined', str(site), '--packages', str(self.directory),
                                  '--unlock', str(unlock_folder / KEY), '--label', 'x', '--name', 'y', '--out', str(out)])


class Confidentiality(unittest.TestCase):
    """What could give a left-out part away: checksums over it, rules that match nothing, a stale record, small parts."""

    def setUp(self):
        self.data = package()

    def sealed(self, data=None, spec=SPEC, record=None, **folder_options):
        directory = folder(dict(wisp=data or self.data), **folder_options)
        places = places_of(directory)
        if record:
            places['wisp'].update(record)
        bundle = site_bundle.seal_packages(site_kit(), directory, UNLOCK, 'l', places, salt=SALT, iv=IV,
                                           generated=(spec, KEY, dict(FOLDER)))
        return site_bundle.unseal(bundle, UNLOCK)[1]

    def test_the_checksums_over_a_hole_are_holes_too_and_come_back_computed(self):
        payload = self.sealed()
        holed = base64.b64decode(payload['packages'][0]['bytes'])
        sections = site_bundle.package_sections(holed)
        sums = sections[b'SUMS'][0]
        words = {holed[sums + 4 + 8 * k:sums + 8 + 8 * k].decode(): struct.unpack_from('<I', holed, sums + 8 + 8 * k)[0]
                 for k in range(struct.unpack_from('<I', holed, sums)[0])}
        original = {tag: zlib.crc32(body) for tag, body in container.section_bytes(self.data).items()}
        # Each section holding a hole has no CRC left; the rest keep theirs. The head's is gone; so is the entry's.
        self.assertEqual({t: w for t, w in words.items() if w != original[t.encode()]}, {'MACH': 0, 'CONT': 0})
        self.assertEqual(holed[12:16], bytes(4))
        self.assertNotIn('crc32', payload['packages'][0]['entry'])
        filled = site_bundle.fill_packages(payload, made())
        self.assertEqual(base64.b64decode(filled['packages'][0]['bytes']), self.data)
        entry = site_bundle.splice(site_kit(), filled)['packages']['packages'][-1]
        self.assertEqual(entry['crc32'], f"{struct.unpack_from('<I', self.data, 12)[0]:08x}")

    def test_a_rule_that_matches_no_symbol_is_refused_and_named(self):
        # wisp_table is not in the record: a table in code, or without a size.
        with self.assertRaisesRegex(ValueError, "matches 'wisp_table'"):
            self.sealed(spec=dict(SPEC, data=dict(wisp=['wisp_secret', 'wisp_table'])))

    def test_the_presets_are_the_files_own_and_every_asked_field_has_a_hole(self):
        with self.assertRaisesRegex(ValueError, 'does not list the presets its file holds'):
            self.sealed(record=dict(presets=['default']))
        # The machine's own default must be listed: only one the packer made (made_default) is left out of the record.
        with self.assertRaisesRegex(ValueError, 'does not list the presets its file holds'):
            self.sealed(record=dict(presets=['bright-air']), spec=dict(SPEC, fields=dict(wisp=['presets'])))
        made = self.sealed(record=dict(presets=['bright-air'], made_default=True), spec=dict(SPEC, fields=dict(wisp=['presets'])))
        # A default the packer made is the definition's, left whole, and so are the parameters the manifest repeats.
        self.assertFalse(any(e.get('part') == 'params' for e in made['generated']['places']))
        with self.assertRaisesRegex(ValueError, 'does not list the presets its file holds'):
            self.sealed(record=dict(presets=['bright-air', 'default'], made_default=True))
        aux = package(more={'aux_presets/wisp/one.json': b'{"platform": "OP-XY", "type": "wisp", "version": 1}\n'})
        with self.assertRaisesRegex(ValueError, 'aux presets'):
            self.sealed(aux)
        with self.assertRaisesRegex(ValueError, 'no artwork to generate'):
            self.sealed(package(artwork=False))

    def test_a_part_over_a_checksum_is_refused(self):
        with mock.patch.object(site_bundle, 'checksum_places', lambda data, holes: [(holes[0][0], dict(checksum='MACH'))]):
            with self.assertRaisesRegex(ValueError, 'cover a checksum of its file'):
                self.sealed()

    def test_where_the_file_came_from_stays_out_of_the_payload(self):
        source = dict(id='wisp', repository='https://example.com/r', tag='v1', commit='a' * 40, path='m', maintainer='someone')
        payload = self.sealed(source=source)
        self.assertFalse({'source', 'origin'} & set(payload['packages'][0]['entry']))
        self.assertNotIn(b'example.com', site_bundle.canonical(payload))

    def test_leaving_out_fewer_than_16_bytes_in_all_is_refused(self):
        small = dict(MACH=[['wisp_small', RECORD, 4], ['wisp_secret', RECORD, len(SECRET)]])
        with self.assertRaisesRegex(ValueError, 'wisp would leave out only 4 bytes'):
            self.sealed(record=dict(symbols=small), spec=dict(SPEC, data=dict(wisp=['wisp_small']), fields={}))

    def test_leftovers_finds_generated_content_in_other_forms(self):
        # A good seal leaves only short runs of what every preset and page has: keys, quotes, attribute names.
        found = site_bundle.leftovers(self.sealed(), dict(wisp=self.data))
        self.assertTrue(found and max(length for _w, _a, length, _h, _t in found) < 16)
        # The default preset's integers as int16 words, kept in the part's data, are found in that form.
        words = struct.pack('<9h', 4, *PRESETS['default']['engine']['params'])
        planted = package(tail=words)
        found = site_bundle.leftovers(self.sealed(planted), dict(wisp=planted))
        self.assertEqual(found[0][2:4], (len(words), 'wisp.xymod as sealed'))
        self.assertTrue(found[0][0].endswith('int16'))

    def test_a_loader_without_an_interface_takes_nothing(self):
        kit = site_kit()
        del kit['loader']['interface']
        self.assertEqual(site_bundle.unmet_packages(kit, json.loads(seal(folder(dict(wisp=self.data))))['requires']), 'interface')


class Previews(unittest.TestCase):
    """A machine's preview file rides in the bundle (format 5), its generated parts left out as strictly as its file's."""

    def setUp(self):
        self.data, self.preview = package(), preview()

    def sealed(self, text=None, generated=True, **options):
        directory = folder(dict(wisp=self.data), previews=dict(wisp=text or self.preview))
        return site_bundle.unseal(seal(directory, generated=generated, **options), UNLOCK)

    def browser(self, bundle, files=FOLDER):
        """What the builder makes of a bundle, unlocked with a folder of `files` (UNLOCK_SCRIPT)."""
        work = scratch('opxy-bundle-browser-')
        paths = [work / name for name in ('kit.json', 'bundle.json', 'folder.json')]
        paths[0].write_text(json.dumps(site_kit()), encoding='utf-8')
        paths[1].write_bytes(bundle)
        paths[2].write_text(json.dumps([[p, base64.b64encode(d).decode()] for p, d in {**files, KEY: UNLOCK}.items()]),
                            encoding='utf-8')
        return node(UNLOCK_SCRIPT, *paths)

    def test_a_grayscale_design_is_left_out_with_its_digest_or_the_seal_refused(self):
        text = preview(grey=GREY)
        with self.assertRaisesRegex(ValueError, 'grayscale design of its artwork, which the unlock folder must make too'):
            self.sealed(text)
        spec = dict(SPEC, fields=dict(wisp=['artwork', 'presets', 'grayscaleArtwork']))
        directory = folder(dict(wisp=self.data), previews=dict(wisp=text))
        bundle = seal(directory, spec=spec)
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        holed = base64.b64decode(payload['packages'][0]['preview'])
        self.assertNotIn(site_bundle.json_text(GREY), holed)
        self.assertNotIn(hashlib.sha256(GREY.encode()).hexdigest().encode(), holed)
        self.assertIn(dict(checksum='grayscaleArtwork'),
                      [{k: v for k, v in e.items() if k == 'checksum'} for e in payload['generated']['places'] if 'file' in e])
        filled = site_bundle.fill_packages(payload, made())
        self.assertEqual(base64.b64decode(filled['packages'][0]['preview']), text)
        self.assertEqual(self.browser(bundle)['previews'], dict(wisp=hashlib.sha256(text).hexdigest()))
        # A design with its own display code is only a SHA-256 in the preview, which nothing in the folder makes.
        document = json.loads(text)
        del document['grayscaleArtwork']
        with self.assertRaisesRegex(ValueError, "SHA-256 of a grayscale design it doesn't hold"):
            self.sealed(json.dumps(document, separators=(',', ':')).encode('ascii'))
        # Asked for, a preview must have one; and a preview's own holes are not too few to guess.
        with self.assertRaisesRegex(ValueError, 'no grayscale design in its preview'):
            self.sealed(spec=spec)
        tiny = preview(grey='<g/>')
        with self.assertRaisesRegex(ValueError, "preview would leave out only 4 bytes"):
            self.sealed(tiny, spec=dict(SPEC, data={}, fields=dict(wisp=['grayscaleArtwork'])))

    def test_a_preview_whose_module_holds_a_part_otherwise_is_sealed_without_its_module(self):
        half = len(SECRET) // 2
        split = WASM.replace(SECRET, SECRET[:half] + b'\x00\x41\x80\x08\x0b\x10' + SECRET[half:])
        text = preview(wasm=split)
        notes = []
        directory = folder(dict(wisp=self.data), previews=dict(wisp=text))
        bundle = seal(directory, notes=notes)
        self.assertEqual(notes, ['wisp: its preview is sealed without its playable module (its picture still shows): '
                                 'wisp_secret not found whole in it'])
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        holed = base64.b64decode(payload['packages'][0]['preview'])
        self.assertNotIn(b'"preview":', holed)
        self.assertNotIn(SECRET[:half], holed)
        self.assertNotIn(hashlib.sha256(split).hexdigest().encode(), holed)
        record = json.loads(text)
        del record['preview']
        stripped = json.dumps(record, separators=(',', ':')).encode()
        self.assertEqual(payload['packages'][0]['entry']['preview'],
                         dict(file='wisp.preview.json', bytes=len(stripped), sha256=hashlib.sha256(stripped).hexdigest()))
        self.assertEqual(base64.b64decode(site_bundle.fill_packages(payload, made())['packages'][0]['preview']), stripped)
        self.assertEqual(self.browser(bundle)['previews'], dict(wisp=hashlib.sha256(stripped).hexdigest()))

    def test_non_ascii_artwork_and_a_paged_players_digest_come_back_in_python_and_the_browser(self):
        art = '<g id="wisp_panel"><text>Brîght ☼</text><path d="M0,0" fill="#FFFFFF" /></g>\n'
        cut = [art.index('<path'), len('<path d="M0,0" fill="#FFFFFF" />')]
        raw = art.encode()
        cut = [len(art[:cut[0]].encode()), cut[1]]
        digest = hashlib.sha256(raw[:cut[0]] + raw[cut[0] + cut[1]:]).hexdigest()
        data, text = package(art=art), preview(artwork=art, digest=digest)
        directory = folder(dict(wisp=data), previews=dict(wisp=text), art=art)
        files = dict(FOLDER, **{'content/art.svg': raw})
        bundle = seal(directory, files=files, record=dict(artwork=dict(places_of(directory)['wisp']['artwork'], digest_cut=cut)))
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        self.assertIn(dict(checksum='artwork', cut=cut),
                      [{k: v for k, v in e.items() if k in ('checksum', 'cut')} for e in payload['generated']['places']
                       if e.get('checksum') == 'artwork'])
        self.assertNotIn(digest.encode(), base64.b64decode(payload['packages'][0]['preview']))
        filled = site_bundle.fill_packages(payload, made(artwork=art))
        self.assertEqual([base64.b64decode(filled['packages'][0][k]) for k in ('bytes', 'preview')], [data, text])
        got = self.browser(bundle, files)
        self.assertEqual((got['bytes']['wisp'], got['previews']['wisp']),
                         (hashlib.sha256(data).hexdigest(), hashlib.sha256(text).hexdigest()))

    def test_the_preview_is_sealed_with_its_parts_and_digests_left_out_and_comes_back_whole(self):
        public, payload = self.sealed()
        self.assertEqual(public['format'], 'opxy-site-bundle/5')
        entry = payload['packages'][0]['entry']
        self.assertEqual(entry['preview'], dict(file='wisp.preview.json', bytes=len(self.preview),
                                                sha256=hashlib.sha256(self.preview).hexdigest()))
        holed = base64.b64decode(payload['packages'][0]['preview'])
        module = site_bundle.preview_wasm(holed)
        wasm = base64.b64decode(holed[module[0]:module[1]])
        # The table, the artwork and both digests are gone; nothing else changed.
        self.assertNotIn(SECRET, wasm)
        self.assertNotIn(site_bundle.json_text(ARTWORK), holed)
        self.assertNotIn(hashlib.sha256(WASM).hexdigest().encode(), holed)
        self.assertNotIn(hashlib.sha256(ARTWORK.encode()).hexdigest().encode(), holed)
        self.assertEqual(len(holed), len(self.preview))
        shown = [e for e in payload['generated']['places'] if 'file' in e]
        self.assertEqual(sorted((e['file'], e.get('symbol') or e.get('field') or 'digest ' + e['checksum']) for e in shown),
                         [('preview', 'artwork'), ('preview', 'digest artwork'), ('preview', 'digest wasm'),
                          ('preview.wasm', 'wisp_secret')])
        filled = site_bundle.fill_packages(payload, made())
        self.assertEqual(base64.b64decode(filled['packages'][0]['preview']), self.preview)
        self.assertEqual(base64.b64decode(filled['packages'][0]['bytes']), self.data)
        # What is left of the generated content are short runs of what every page has.
        self.assertLess(max(f[2] for f in site_bundle.leftovers(payload, dict(wisp=self.data))), 16)
        # Spliced, its listing is the bundle's: the builder never asks the site for it.
        self.assertEqual(site_bundle.splice(site_kit(), filled)['packages']['packages'][-1]['preview']['bundled'], True)

    def test_a_preview_whose_artwork_or_digest_is_not_its_files_is_refused(self):
        with self.assertRaisesRegex(ValueError, "preview's artwork is not its file's"):
            self.sealed(preview(artwork=ARTWORK.replace('FFFFFF', 'EEEEEE')))
        with self.assertRaisesRegex(ValueError, "artwork digest is not of what it names"):
            self.sealed(preview(digest='0' * 64))
        with self.assertRaisesRegex(ValueError, 'not one the packer wrote'):
            self.sealed(json.dumps(json.loads(self.preview)).encode())

    def test_leftovers_looks_in_the_preview(self):
        planted = preview(wasm=WASM + struct.pack('<9h', 4, *PRESETS['default']['engine']['params']))
        _public, payload = self.sealed(planted)
        found = site_bundle.leftovers(payload, dict(wisp=self.data))
        self.assertEqual(found[0][2:4], (18, "wisp's preview module as sealed"))

    def test_without_generated_content_the_preview_is_sealed_whole_and_a_folder_without_previews_seals_format_4(self):
        public, payload = self.sealed(generated=False)
        self.assertEqual((public['format'], base64.b64decode(payload['packages'][0]['preview'])), ('opxy-site-bundle/5', self.preview))
        public, _payload = site_bundle.unseal(seal(folder(dict(wisp=self.data)), generated=False), UNLOCK)
        self.assertEqual(public['format'], 'opxy-site-bundle/4')

    def test_the_builder_makes_the_preview_byte_for_byte_and_holds_it(self):
        directory = folder(dict(wisp=self.data), previews=dict(wisp=self.preview))
        work = scratch('opxy-bundle-browser-')
        paths = [work / name for name in ('kit.json', 'bundle.json', 'folder.json')]
        paths[0].write_text(json.dumps(site_kit()), encoding='utf-8')
        paths[1].write_bytes(seal(directory))
        paths[2].write_text(json.dumps([[p, base64.b64encode(d).decode()] for p, d in {**FOLDER, KEY: UNLOCK}.items()]), encoding='utf-8')
        got = node(UNLOCK_SCRIPT, *paths)
        self.assertNotIn('error', got)
        self.assertEqual(got['previews'], dict(wisp=hashlib.sha256(self.preview).hexdigest()))
        self.assertEqual(got['bytes']['wisp'], hashlib.sha256(self.data).hexdigest())
        self.assertEqual(got['packages'][-1]['preview']['bundled'], True)
        self.assertEqual(sorted(got['digests']), sorted([hashlib.sha256(self.data).hexdigest(), hashlib.sha256(self.preview).hexdigest()]))


# A grayscale design with its own display code: other artwork, its own tail (the code), the secret table it shares.
DESIGN_WASM = WASM.replace(b'wasm-tail-bytes!', b'grey-tail-bytes!')


class GrayscaleFiles(unittest.TestCase):
    """The file of a grayscale design with its own display code rides beside its machine's own (format 6), without the
    parts the folder makes for the machine, and comes back whole."""

    def setUp(self):
        self.data, self.preview = package(), preview()
        self.grey = package(art=GREY, tail=b'grey display code')
        self.shown = preview(artwork=GREY, wasm=DESIGN_WASM)

    def folder(self, grey=None, symbols=None):
        """The packages folder with the design's file, preview file and places record, as package_machines writes them."""
        grey = self.grey if grey is None else grey
        out = folder(dict(wisp=self.data), previews=dict(wisp=self.preview))
        digest = lambda data: dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
        (out / 'wisp.grayscale.xymod').write_bytes(grey)
        (out / 'wisp.grayscale.preview.json').write_bytes(self.shown)
        index = json.loads((out / 'index.json').read_text(encoding='utf-8'))
        index['packages'][0]['grayscale'] = dict(
            file='wisp.grayscale.xymod', **digest(grey), crc32=f"{struct.unpack_from('<I', grey, 12)[0]:08x}",
            memory=container.unpack(grey)['manifest']['memory'], preview=dict(file='wisp.grayscale.preview.json', **digest(self.shown)))
        (out / 'index.json').write_text(json.dumps(index), encoding='utf-8')
        record = places_of(out)['wisp']
        record.update(sha256=digest(grey)['sha256'], artwork=dict(record['artwork'], size=len(GREY.encode())))
        if symbols is not None:
            record['symbols'] = dict(MACH=symbols)
        (out / 'wisp.grayscale.places.json').write_text(json.dumps(record), encoding='utf-8')
        return out

    def test_it_is_sealed_without_the_generated_parts_and_comes_back_whole(self):
        public, payload = site_bundle.unseal(seal(self.folder()), UNLOCK)
        self.assertEqual(public['format'], 'opxy-site-bundle/6')
        grey = payload['packages'][0]['grayscale']
        self.assertEqual(set(grey['entry']), {'file', 'bytes', 'sha256', 'memory', 'preview'})
        self.assertNotIn('grayscale', payload['packages'][0]['entry'])
        held, shown = base64.b64decode(grey['bytes']), base64.b64decode(grey['preview'])
        module = site_bundle.preview_wasm(shown)
        for name, part in PRESETS.items():
            self.assertNotIn((json.dumps(part, indent=2) + '\n').encode(), held, name)
        self.assertNotIn(SECRET, held)
        self.assertNotIn(SECRET, base64.b64decode(shown[module[0]:module[1]]))
        # The design's own artwork is no part the folder makes: it stays, sealed.
        self.assertIn(GREY.encode(), held)
        self.assertTrue(all(p['look'] == 'grayscale' for p in payload['generated']['places'] if 'look' in p))
        filled = site_bundle.fill_packages(payload, made())
        self.assertEqual(base64.b64decode(filled['packages'][0]['grayscale']['bytes']), self.grey)
        self.assertEqual(base64.b64decode(filled['packages'][0]['grayscale']['preview']), self.shown)
        self.assertEqual(base64.b64decode(filled['packages'][0]['bytes']), self.data)
        row = site_bundle.splice(site_kit(), filled)['packages']['packages'][-1]['grayscale']
        self.assertEqual((row['crc32'], row['preview']['bundled']), (f"{struct.unpack_from('<I', self.grey, 12)[0]:08x}", True))
        # Leftovers looks in it too: only the short runs every preset and page has.
        self.assertLess(max(f[2] for f in site_bundle.leftovers(payload, dict(wisp=self.data))), 16)

    def test_a_part_the_design_changes_stays_and_is_noted(self):
        other = bytes(reversed(SECRET))
        notes = []
        _public, payload = site_bundle.unseal(seal(self.folder(package(secret=other, art=GREY)), notes=notes), UNLOCK)
        self.assertIn(other, base64.b64decode(payload['packages'][0]['grayscale']['bytes']))
        self.assertTrue(any('keeps the parts its display code changes: wisp_secret' in n for n in notes), notes)

    def test_a_missing_record_or_other_presets_are_refused(self):
        out = self.folder()
        (out / 'wisp.grayscale.places.json').unlink()
        with self.assertRaisesRegex(ValueError, "no places record of its grayscale design's file"):
            seal(out)
        changed = {**PRESETS, 'default': dict(PRESETS['default'], version=5)}
        with self.assertRaisesRegex(ValueError, 'other presets than its own'):
            seal(self.folder(package(art=GREY, presets=changed)))

    def test_the_index_check_holds_it_to_its_listing(self):
        out = self.folder()
        verifier.verify_package_index(out)
        (out / 'wisp.grayscale.xymod').write_bytes(package(art=GREY, tail=b'other'))
        with self.assertRaisesRegex(ValueError, 'does not match wisp.grayscale.xymod'):
            verifier.verify_package_index(out)
        (out / 'wisp.grayscale.xymod').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing package file'):
            verifier.verify_package_index(out)

    def browser(self, bundle, files=FOLDER):
        work = scratch('opxy-bundle-browser-')
        paths = [work / name for name in ('kit.json', 'bundle.json', 'folder.json')]
        paths[0].write_text(json.dumps(site_kit()), encoding='utf-8')
        paths[1].write_bytes(bundle)
        paths[2].write_text(json.dumps([[p, base64.b64encode(d).decode()] for p, d in {**files, KEY: UNLOCK}.items()]),
                            encoding='utf-8')
        return node(UNLOCK_SCRIPT, *paths)

    def test_the_builder_makes_both_files_and_both_previews_byte_for_byte(self):
        digests = [hashlib.sha256(d).hexdigest() for d in (self.data, self.preview, self.grey, self.shown)]
        got = self.browser(seal(self.folder()))
        self.assertNotIn('error', got)
        self.assertEqual((got['bytes']['wisp'], got['previews']['wisp']), tuple(digests[:2]))
        self.assertEqual(got['grayscale']['wisp'], digests[2:])
        self.assertEqual(sorted(got['digests']), sorted(digests))
        row = got['packages'][-1]['grayscale']
        self.assertEqual((row['file'], row['crc32'], row['preview']['bundled']),
                         ('wisp.grayscale.xymod', f"{struct.unpack_from('<I', self.grey, 12)[0]:08x}", True))
        # Without generated content both are sealed whole.
        work = scratch('opxy-bundle-whole-')
        (work / 'kit.json').write_text(json.dumps(site_kit()), encoding='utf-8')
        (work / 'bundle.json').write_bytes(seal(self.folder(), generated=False))
        (work / 'unlock').write_bytes(UNLOCK)
        whole = node("""
const [site, bundleBytes, key] = process.argv.slice(1).map(path => readFileSync(path));
const kit = JSON.parse(site), bundle = await b.readBundle(kit, new Uint8Array(bundleBytes));
bundle.payload = await b.openBundle(bundle, await b.bundleKey(bundle, new Uint8Array(key)));
const {grayscale} = b.spliceBundle(kit, bundle.payload).packages.packages.at(-1);
const hex = async bytes => Buffer.from(await crypto.subtle.digest('SHA-256', bytes)).toString('hex');
console.log(JSON.stringify([await hex(b.bundledFile([bundle], {id: 'wisp', ...grayscale})),
  await hex(b.bundledPreview([bundle], {id: 'wisp', ...grayscale, previewFile: grayscale.preview}))]));
""", work / 'kit.json', work / 'bundle.json', work / 'unlock')
        self.assertEqual(whole, digests[2:])

    def test_an_earlier_format_does_not_take_one(self):
        with mock.patch.object(site_bundle, 'GRAYSCALE_FORMAT', site_bundle.PREVIEWS_FORMAT):
            bundle = seal(self.folder())
        self.assertEqual(self.browser(bundle), dict(error='Unsupported site bundle'))


class Browser(unittest.TestCase):
    """The builder (builder/site-bundle.mjs) opens what Python seals, and derives the same bytes from a field."""

    def setUp(self):
        self.data = package()
        self.directory = folder(dict(wisp=self.data))
        self.work = scratch('opxy-bundle-browser-')

    def unlock(self, kit, bundle, files):
        paths = [self.work / name for name in ('kit.json', 'bundle.json', 'folder.json')]
        paths[0].write_text(json.dumps(kit), encoding='utf-8')
        paths[1].write_bytes(bundle)
        paths[2].write_text(json.dumps([[p, base64.b64encode(d).decode()] for p, d in files.items()]), encoding='utf-8')
        return node(UNLOCK_SCRIPT, *paths)

    def test_the_builder_opens_makes_and_splices_a_python_sealed_bundle(self):
        bundle = seal(self.directory)
        got = self.unlock(site_kit(), bundle, {**FOLDER, KEY: UNLOCK})
        self.assertNotIn('error', got)
        expected = json.loads((self.directory / 'index.json').read_text(encoding='utf-8'))['packages'][0]
        self.assertEqual(got['packages'], [dict(id='ember', file='ember.xymod'), expected])
        self.assertEqual(got['bytes'], dict(ember=None, wisp=hashlib.sha256(self.data).hexdigest()))
        self.assertEqual(got['digests'], [expected['sha256']])
        self.assertRegex(got['unfilled'], 'generated content has not been made')

    def test_a_synth_for_an_aux_track_is_listed_as_a_controller_and_opens(self):
        path = self.directory / 'index.json'
        index = json.loads(path.read_text(encoding='utf-8'))
        index['packages'][0]['features'] = ['auxTrack']
        path.write_text(json.dumps(index), encoding='utf-8')
        bundle = seal(self.directory)
        self.assertEqual(site_bundle.listing(bundle)['machines'][0]['kind'], 'controller')
        got = self.unlock(site_kit(), bundle, {**FOLDER, KEY: UNLOCK})
        self.assertNotIn('error', got)
        self.assertEqual([got['packages'][1][k] for k in ('kind', 'features')], ['synth', ['auxTrack']])
        index['packages'][0]['features'] = ['other']
        path.write_text(json.dumps(index), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'invalid features in the index'):
            seal(self.directory)

    def test_the_builder_refuses_another_folder_a_kit_that_cannot_take_it_and_a_taken_id(self):
        bundle = seal(self.directory)
        other = dict(FOLDER, **{'content/presets.json': json.dumps(dict(PRESETS, default=dict(PRESETS['default'], version=5))).encode()})
        self.assertRegex(self.unlock(site_kit(), bundle, {**other, KEY: UNLOCK})['error'], 'not the file these machines were made from')
        no_loader = site_kit()
        del no_loader['loader']
        taken = site_kit()
        taken['packages']['packages'].append(dict(id='wisp'))
        for kit in (no_loader, site_kit(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR - 1}'),
                    site_kit(interface=f'{xymod.ABI_MAJOR + 1}.0'), taken):
            self.assertEqual(self.unlock(kit, bundle, {**FOLDER, KEY: UNLOCK})['error'],
                             'This bundle was made for another release of this site.')
        later = site_kit(interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR + 2}')
        later['version'] = '0.2.0'
        self.assertNotIn('error', self.unlock(later, bundle, {**FOLDER, KEY: UNLOCK}))

    def test_a_generator_that_makes_other_content_unlocks_nothing(self):
        bundle = json.loads(seal(self.directory))
        # Same folder files, other made parts: only the whole file's SHA-256 can tell, and it does.
        spec = dict(SPEC, generator=GENERATOR.replace("files.get('content/table.bin')", 'new Uint8Array(32)'))
        other = site_bundle.seal_packages(site_kit(), self.directory, UNLOCK, 'your device folder', places_of(self.directory),
                                          salt=SALT, iv=IV, generated=(spec, KEY, dict(FOLDER)))
        self.assertRegex(self.unlock(site_kit(), other, {**FOLDER, KEY: UNLOCK})['error'], r'did not make what .* \(wisp\)')
        del bundle

    def test_a_fields_bytes_are_the_same_in_python_and_the_browser(self):
        values = dict(artwork='<g id="ä">\u2028\x7f</g>', presets={
            'z': {'type': 'Wisp', 'a': [], 'b': {}, 'c': None, 'd': True, 'e': 'tab\t"q"\\ \x01 \ud83c\udfb5', 'f': -3},
            'a-b': {'type': 'Wisp'}, 'a': {'type': 'Wisp'}, 'default': {'engine': {'params': [0, 32767, 5, 6, 7, 8, 9, 10]}}})
        places = [dict(field='artwork'), dict(field='presets', part='params')] + \
            [dict(field='presets', part=part, preset=k) for k in range(4) for part in ('file', 'name')]
        python = [site_bundle.field_bytes('wisp', values[p['field']], p).hex() for p in places]
        browser = node("const [v, p] = process.argv.slice(1).map(JSON.parse);"
                       "console.log(JSON.stringify(p.map(place => Buffer.from(b.fieldBytes('wisp', v[place.field], place)).toString('hex'))));",
                       json.dumps(values), json.dumps(places))
        self.assertEqual(browser, python)
        # The order is the files' (by path): 'a-b' before 'a'.
        self.assertEqual(site_bundle.field_bytes('wisp', values['presets'], dict(field='presets', part='name', preset=0)), b'a-b')


class Packer(unittest.TestCase):
    """The packer writes what sealing needs only when asked, beside the file it leaves alone."""

    def test_places_name_a_parts_data_symbols_its_artwork_and_its_presets(self):
        from test_divide import blackfin_compiler
        compiler = blackfin_compiler()
        if not compiler:
            self.skipTest('No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
        from machine_fixtures import fixture
        from tooling import native
        from tooling.native.artwork import page_artwork
        from tooling.pipeline import resolve_toolchain
        synth, kit = fixture('probesynth'), fixture('probekit16')
        out = scratch('opxy-places-') / 'packages'
        index = native.package_machines(out, *resolve_toolchain(compiler.parent, compiler.parents[1]), [synth, kit], places=True)
        files = {m.id: (out / f'{m.id}.xymod').read_bytes() for m in (synth, kit)}
        records = places_of(out)
        self.assertEqual({id: r['sha256'] for id, r in records.items()}, {p['id']: p['sha256'] for p in index['packages']})
        self.assertEqual({id: r['sha256'] for id, r in records.items()}, {id: hashlib.sha256(d).hexdigest() for id, d in files.items()})
        # A synth in parts names its audio part's symbols; a whole machine its part's.
        self.assertTrue(records['probesynth']['symbols']['AUDP'])
        self.assertEqual(set(records['probekit16']['symbols']), {'MACH'})
        for id, record in records.items():
            sections = site_bundle.package_sections(files[id])
            for tag, symbols in record['symbols'].items():
                _at, image, _written = site_bundle.part_image(files[id], sections[tag.encode()][0])
                self.assertTrue(all(0 <= offset and offset + size <= image for _name, offset, size in symbols))
        data, record = files['probesynth'], records['probesynth']
        cont = site_bundle.cont_places(data, site_bundle.package_sections(data)[b'CONT'][0])
        art = record['artwork']
        at = cont[art['path']][2] + art['offset']
        self.assertEqual(data[at:at + art['size']], page_artwork(synth))
        # A table no fix-up writes into seals and comes back byte for byte.
        data = files['probekit16']
        image_at, _image, written = site_bundle.part_image(data, site_bundle.package_sections(data)[b'MACH'][0])
        name, offset, size = next((n, o, s) for n, o, s in records['probekit16']['symbols']['MACH']
                                  if s >= site_bundle.SMALLEST_SOURCE and any(data[image_at + o:image_at + o + s]) and
                                  not any(a < o + s and o < b for a, b in written))
        part = data[image_at + offset:image_at + offset + size]
        spec = dict(generator='export default () => ({})', key=KEY, files=['t.bin'], data={'probekit16': [name]})
        bundle = site_bundle.seal_packages(site_kit(), out, UNLOCK, 'label', places_of(out), generated=(spec, KEY, {'t.bin': b't'}))
        _public, payload = site_bundle.unseal(bundle, UNLOCK)
        kit_file = next(p for p in payload['packages'] if p['entry']['id'] == 'probekit16')
        self.assertNotIn(part, base64.b64decode(kit_file['bytes']))
        filled = site_bundle.fill_packages(payload, dict(data={'probekit16': {name: part}}, fields={}))
        self.assertEqual({p['entry']['id']: base64.b64decode(p['bytes']) for p in filled['packages']}, files)


if __name__ == '__main__':
    unittest.main()
