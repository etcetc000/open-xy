"""All domain units are accounted for and each domain documents responsibility."""
import unittest
from tooling import platform_files as files


class PlatformFiles(unittest.TestCase):
    def test_sdk_filenames_are_portable(self):
        sdk = files.ROOT / 'sdk'
        legacy = {'platform/blackfin/freestanding/inttypes.h', 'platform/blackfin/memory.cpp',
                  'platform/opxy-1.2.1/player_controls.hpp', 'host/display_doubles.cpp'}
        names = {}
        for path in sdk.rglob('*'):
            relative = path.relative_to(sdk).as_posix()
            self.assertNotIn(relative.casefold(), names, f'Case collision with {relative}')
            names[relative.casefold()] = relative
            if path.suffix in ('.cpp', '.hpp', '.h', '.cc') and relative not in legacy:
                if path.parent in (sdk / 'include/opxy', sdk / 'include/opxy/v1'):
                    continue
                self.assertRegex(path.name, r'^[A-Z][A-Za-z0-9]*\.', relative)

    def test_each_source_has_one_domain(self):
        self.assertEqual(sum(map(len, files.DOMAINS.values())), len(files.PATHS))
        actual = {p.relative_to(files.PLATFORM).as_posix() for p in files.PLATFORM.rglob('*')
                  if p.is_file() and p.name != 'README.md'}
        protocol = {'telemetry/' + name for name in ('Protocol.cpp', 'Protocol.hpp', 'Queue.hpp',
                                                      'RingCursors.hpp', 'XyStock.hpp')}
        # One legacy host test reaches through sdk/include to this former path.
        shim = files.PLATFORM / 'player_controls.hpp'
        self.assertEqual(shim.read_text(encoding='utf-8').splitlines()[-1], '#include "player/PlayerControls.hpp"')
        self.assertEqual(actual, set(files.PATHS.values()) | protocol | {shim.name})

    def test_sdk_domain_ownership(self):
        api = files.ROOT / 'sdk/include/opxy'
        folders = [files.ROOT / sub for sub in ('sdk/src', 'tooling/machines', 'tooling/adapters',
                                                'tooling/adapters/templates', 'tooling/native')]
        for folder in [*folders, *(p for p in api.rglob('*') if p.is_dir())]:
            with self.subTest(folder=folder):
                readme = (folder / 'README.md').read_text(encoding='utf-8')
                self.assertIn('maintainers', readme)
                self.assertRegex(readme, r'(?i)public|internal')

    def test_domain_ownership(self):
        for folder in files.INCLUDES[1:]:
            with self.subTest(folder=folder):
                readme = (folder / 'README.md').read_text(encoding='utf-8')
                self.assertIn('maintainers', readme)
                self.assertIn('internal', readme)
