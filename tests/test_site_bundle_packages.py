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
FOLDER = {'content/table.bin': SECRET, 'content/art.svg': ARTWORK.encode(), 'content/presets.json': json.dumps(PRESETS).encode()}

# The bundle's generator: the table, the artwork and the presets from the folder's files.
GENERATOR = """
export default async function generate({files, wanted}) {
  const text = path => new TextDecoder().decode(files.get(path));
  const data = {}, fields = {};
  for (const {machine, symbol} of wanted.data) (data[machine] ??= {})[symbol] = files.get('content/table.bin');
  for (const {machine, field} of wanted.fields)
    (fields[machine] ??= {})[field] = field === 'artwork' ? text('content/art.svg') : JSON.parse(text('content/presets.json'));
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


def made(secret=SECRET, artwork=ARTWORK, presets=PRESETS):
    """What the generator makes from a folder (fill_packages's input)."""
    return dict(data=dict(wisp=dict(wisp_secret=secret)), fields=dict(wisp=dict(artwork=artwork, presets=presets)))


INTERFACE = f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}'


def package(id='wisp', name='Wisp', secret=SECRET, fixups=(), presets=PRESETS, tail=b'', more=None, artwork=True):
    """A whole synth's file: its record, then the secret table, the kept one and `tail`; its artwork, presets and `more`
    in CONT. It states this runtime's interface, as a file using its newest exports does."""
    image = bytes(RECORD) + secret + KEPT + tail
    part = dict(image=image, bss=0, align=32, entries=[0], imports=[], fixups=list(fixups))
    head = container.manifest(id, name, 'synth', licence='MIT', own_page=artwork, description=f'A {name.lower()}.')
    data = container.pack(head, [(b'MACH', container.encode_part(part))])
    files = {f'display/{name}.svg': screen.compose(ARTWORK.encode())} if artwork else {}
    files.update({f'presets/{id}/{n}.json': (json.dumps(p, indent=2) + '\n').encode() for n, p in presets.items()})
    fields = container.unpack(packing.with_content(data, {**files, **(more or {})}))
    fields['manifest']['imports'] = {xymod.IMPORT: INTERFACE}
    return container.pack(sections=fields.pop('sections'), **fields)


def folder(packages, places=True, source=None):
    """A packages folder as tooling/native/loaded.py package_machines writes it, with its places records."""
    out = scratch('opxy-bundle-packages-')
    records = []
    for id, data in packages.items():
        (out / f'{id}.xymod').write_bytes(data)
        verified = verifier.verify_package(data, id)
        records.append(package_record(SimpleNamespace(id=id), data, verified, source))
        if places:
            record = dict(id=id, sha256=verified['sha256'],
                          symbols=dict(MACH=[['wisp_secret', RECORD, len(SECRET)], ['wisp_kept', RECORD + len(SECRET), 8]]),
                          artwork=dict(path=f'display/{container.unpack(data)["manifest"]["name"]}.svg',
                                       offset=screen.template().index(b'</svg>'), size=len(ARTWORK)),
                          presets=sorted(PRESETS))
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


def seal(directory, generated=True, site=None, **options):
    """A bundle of the folder's packages; with generated content from FOLDER."""
    return site_bundle.seal_packages(site or site_kit(), directory, UNLOCK, 'your device folder', places_of(directory),
                                     salt=SALT, iv=IV, generated=(SPEC, KEY, dict(FOLDER)) if generated else None, **options)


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
  console.log(JSON.stringify({packages: kit.packages.packages, bytes: Object.fromEntries(await Promise.all(bytes.map(async ([id, d]) => [id, await d]))),
    digests: b.generatedDigests(payload), unfilled}));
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
        # A default the packer made, which the machine does not own, may be missing from the record.
        self.sealed(record=dict(presets=['bright-air']), spec=dict(SPEC, fields=dict(wisp=['presets'])))
        aux = package(more={'aux_presets/wisp/one.json': b'{"platform": "OP-XY", "type": "wisp", "version": 1}\n'})
        with self.assertRaisesRegex(ValueError, 'aux presets'):
            self.sealed(aux)
        with self.assertRaisesRegex(ValueError, 'no artwork to generate'):
            self.sealed(package(artwork=False))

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
