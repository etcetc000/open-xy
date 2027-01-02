"""The startup loader's source for the host tests: its files (sdk/platform/opxy-1.2.1/loadable) as the one unit they are."""
import re

from tooling import platform_files
from tooling.loadable import loader_source

FOLDER = platform_files.PLATFORM / 'loadable'
TEMPLATE = platform_files.PLATFORM / loader_source.TEMPLATE


def statements(text):
    """The code with each statement on one line, and no braces around a single one: what a test looks for in it does not
    depend on where clang-format (docs/style.md) breaks a line."""
    out, held, depth = [], '', 0
    for line in text.split('\n'):
        words = re.sub(r'("(?:\\.|[^"\\])*")|(?<=\S) {2,}', lambda m: m[1] or ' ', line.strip())
        if held and words.startswith('#'):  # a macro's use ends without a mark
            out.append(held)
            held, depth = '', 0
        if held and words.startswith('//'):  # a comment between an enum's values or a list's entries
            out.append(held)
            held, depth = '', 0
        if not held and (not words or words[0] == '#' or words.startswith('//')) or out and out[-1].endswith('\\'):
            out.append(line)
            continue
        code, slashes, comment = re.sub(r'"(?:\\.|[^"\\])*"', lambda m: m[0].replace('//', '\0'), words).partition(' //')
        code, comment = code.replace('\0', '//'), (slashes + comment).replace('\0', '//')
        depth += code.count('(') - code.count(')')
        gap = '' if held.endswith(('(', '= {')) else ' '
        held = f'{held}{gap}{code}' if held else line[:len(line) - len(line.lstrip())] + code
        if words == '{' and out and not out[-1].endswith(('{', '}', ';')) and held.strip() == '{':
            held = out.pop() + ' {'
        if held.endswith('= {') and not comment:
            continue
        if depth <= 0 and (code.endswith((';', '{', '}', ':')) or comment and code.endswith(',')) or not code:
            out.append(held + comment)
            held, depth = '', 0
    text = '\n'.join([*out, held] if held else out)
    head, one = r'(?:(?:if|for|while) \(.*\)|else(?: if \(.*\))?|do)', r'[^\n{}/]*;(?: //[^\n]*)?'
    for _ in range(3):
        text = re.sub(rf'^( *)((?:\}} )?{head}) \{{\n +({one})\n *\}}(?= else|$)', r'\1\2 \3', text, flags=re.M)
        text = re.sub(r'^( *)((?:if|else if) \(.*;(?: //[^\n]*)?) else', r'\1\2\n\1else', text, flags=re.M)
    return re.sub(rf'^([^ \n/].*\) \{{)\n +([^\n{{}}/]*;)\n\}}$', lambda m: f'{m[1]} {m[2]} }}' if len(m[1] + m[2]) < 125 else m[0], text, flags=re.M)


def unit(generated=None):
    """The unit's text, each of the loader's files in the place that includes it. With `generated`, what loader_source.generate
    wrote, a build's values are in their places too, instead of their OPXY_LOAD_ macros."""
    text = (generated or TEMPLATE).read_text(encoding='utf-8')
    head, tables, rest = text.partition('#define OPXY_LOAD_EACH(f)')
    rest = re.sub(r'^#include "(Load\w+\.hpp)"\n', lambda m: (FOLDER / m[1]).read_text(encoding='utf-8'), rest, flags=re.M)
    if generated:
        values = dict(re.findall(r'^#define (OPXY_LOAD_\w+) (.*)$', head, flags=re.M))
        folder = values['OPXY_LOAD_FOLDER'].strip('"')
        rest = rest.replace('OPXY_LOAD_FOLDER "', '"' + folder).replace('" OPXY_LOAD_FOLDER', folder + '"')
        rest = re.sub(r'\bOPXY_LOAD_[A-Z_]+\b(?!\()', lambda m: values.get(m[0], m[0]), rest)
    return statements(head + tables + rest)


def piece(name):
    """The lines between `// BEGIN name` and `// END name`, for a test that runs them on the host."""
    return unit().split(f'// BEGIN {name}\n')[1].split(f'// END {name}')[0]
