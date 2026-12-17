"""Render SDK adapter fragments without interpreting substituted C++."""
from functools import lru_cache
from pathlib import Path
import re

from ..formats import require

SLOTS = re.compile(r'@([A-Z][A-Z_0-9]*)@')


@lru_cache(maxsize=64)
def template(name):
    return (Path(__file__).parent / 'templates' / (name + '.cpp.in')).read_text(encoding='utf-8').removesuffix('\n')


def render(name, **values):
    source = template(name)
    require(set(SLOTS.findall(source)) == values.keys(), f'Wrong template arguments for {name}')
    return SLOTS.sub(lambda match: str(values[match[1]]), source)
