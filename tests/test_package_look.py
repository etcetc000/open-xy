"""A machine file in another look (builder/core.mjs lookedXymod), checked with the Python verifier."""
import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tooling.loadable import container, packing, verifier
from tooling.pipeline import ROOT
from test_divide import blackfin_compiler

ART = '<g id="echo_art"><rect width="20" height="10" fill="#ff0000"/><circle r="3" stroke="#00ff00" fill="none"/></g>'
RECOLOUR = """
import {readFileSync, writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
const [core, input, output, artwork, graphics] = process.argv.slice(2);
const Core = await import(pathToFileURL(core));
const bytes = new Uint8Array(readFileSync(input));
const looked = await Core.lookedXymod(bytes, {id: 'echo', artwork}, graphics);
writeFileSync(output, looked ?? new Uint8Array());
"""


def recolour(data, artwork=ART, graphics='grayscale'):
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 'recolour.mjs').write_text(RECOLOUR, encoding='utf-8')
        (folder / 'in.xymod').write_bytes(data)
        subprocess.run(['node', str(folder / 'recolour.mjs'), str(ROOT / 'builder/core.mjs'), str(folder / 'in.xymod'),
                        str(folder / 'out.xymod'), artwork, graphics], check=True, capture_output=True, timeout=120)
        return (folder / 'out.xymod').read_bytes() or None


@unittest.skipUnless(blackfin_compiler() and shutil.which('node'), 'needs the pinned Blackfin compiler and Node')
class RecolouredFile(unittest.TestCase):
    def test_a_recoloured_file_passes_the_verifier_and_differs_in_its_artwork_alone(self):
        from test_loadable_machines import linked, package
        display = f'<svg xmlns="http://www.w3.org/2000/svg"><rect id="head" fill="#123456"/>{ART}</svg>'.encode()
        data = packing.with_content(package(linked(), own_page=True), {'display/echo.svg': display})
        verifier.verify_package(data, 'echo')
        grey = recolour(data)
        info = verifier.verify_package(grey, 'echo')
        before, after = container.unpack(data), container.unpack(grey)
        self.assertEqual([s for s in after['sections'] if s[0] != b'CONT'], [s for s in before['sections'] if s[0] != b'CONT'])
        shown = container.decode_cont(container.section_bytes(grey)[b'CONT'])['display/echo.svg'].decode()
        self.assertIn('<rect id="head" fill="#123456"/>', shown)  # the stock part stays as it is
        art = shown[shown.index('<g id="echo_art">'):shown.index('</svg>')]
        self.assertNotIn('#ff0000', art)
        self.assertNotIn('#00ff00', art)
        self.assertEqual(art.replace('fill="', '').replace('stroke="', '').count('#'), 2)
        drop = lambda manifest: {k: v for k, v in manifest.items() if k not in ('content', 'memory')}
        self.assertEqual(drop(after['manifest']), drop(before['manifest']))
        self.assertEqual(after['manifest']['content'], [{'path': 'display/echo.svg', 'bytes': len(shown.encode())}])
        self.assertEqual(info['bytes'], len(grey))
        # In its own look, or with artwork its display doesn't hold, it stays as published.
        self.assertIsNone(recolour(data, graphics='colorful'))
        with self.assertRaises(subprocess.CalledProcessError):
            recolour(data, artwork='<g id="other"/>')


if __name__ == '__main__':
    unittest.main()
