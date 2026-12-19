"""Relative links in the repository's Markdown resolve to files inside it."""
from pathlib import Path
import json
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


class DocumentationTests(unittest.TestCase):
    def test_relative_markdown_links_resolve_inside_repository(self):
        documents = [ROOT / name for name in ('README.md', 'CONTRIBUTING.md', 'AGENTS.md')]
        for directory in ('docs', 'machines', 'sdk', '.github'):
            documents.extend(p for p in (ROOT / directory).rglob('*.md')
                             if not p.is_relative_to(ROOT / 'docs/refactoring'))
        for document in documents:
            for target in re.findall(r'\]\(([^)]+)\)', document.read_text(encoding='utf-8')):
                if target.startswith(('http://', 'https://', '#', 'mailto:')):
                    continue
                relative = target.split('#', 1)[0]
                resolved = (document.parent / relative).resolve()
                with self.subTest(document=document.relative_to(ROOT), target=target):
                    self.assertTrue(resolved.is_relative_to(ROOT), 'Public docs must not link outside the repository')
                    self.assertTrue(resolved.is_file(), 'Missing local documentation target')

    def test_current_guides_use_public_contract(self):
        table = json.loads((ROOT / 'sdk/migration/v1_to_v2.json').read_text(encoding='utf-8'))
        legacy = set(table['headers']) | set(table['symbols']) | set(table['review'])
        legacy.update(('display_parameter_reset', 'opxy::v1', 'opxy/v1', 'draw::Input', 'draw::EncoderInput'))
        pattern = re.compile(r'(?<!\w)(?:' + '|'.join(map(re.escape, sorted(legacy))) + r')\b')
        guides = [ROOT / name for name in ('README.md', 'AGENTS.md', 'CONTRIBUTING.md')]
        guides.extend(path for path in (ROOT / 'docs').rglob('*.md')
                      if path.relative_to(ROOT / 'docs').parts[0] not in ('migration', 'refactoring'))
        for path in guides:
            text = path.read_text(encoding='utf-8')
            with self.subTest(guide=path.relative_to(ROOT)):
                self.assertEqual(pattern.findall(text), [])
                self.assertNotRegex(text, r'"sdk"\s*:\s*"1\.')
                self.assertNotRegex(text, r'"display"\s*:\s*"(?:enum|percent)"')
                for header in re.findall(r'<(opxy/[\w/]+\.hpp)>', text):
                    self.assertTrue((ROOT / 'sdk/include' / header).is_file(), header)
