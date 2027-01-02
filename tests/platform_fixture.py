"""Place a platform source next to a host fixture's substitute headers."""
import re
from pathlib import Path

from tooling import platform_files

# The sources a project's saving and opening are made of, which read and write through stock's file calls.
PROJECT_UNITS = ('ModNumbers.hpp', *(name for name in platform_files.DOMAINS['project']
                                     if name.startswith(('Project', 'StockString', 'ModId', 'Companion'))))


def host_source(name):
    # Host tests copy a small set of units into one folder. A domain-qualified
    # include must also resolve there so it cannot bypass the stock double.
    source = (platform_files.PLATFORM / platform_files.relative(name)).read_text(encoding='utf-8')
    return re.sub(r'^#include "\.\./\w+/([\w.]+)"', r'#include "\1"', source, flags=re.M)


def copy_unit(folder, name):
    (Path(folder) / name).write_text(host_source(name), encoding='utf-8')
