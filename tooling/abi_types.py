"""The types, enumerations and constants the SDK's headers define, and what a declaration reaches through them.

tooling/loadable_abi.py records every definition that a structure, callback or export the loader shares with mods reaches,
so that a change to one of them is seen. The headers are read as text: a definition is found by its name and the
namespaces and structures around it, as a C++ compiler looks a name up, and one it can't find is an error, unless it is
named in OPAQUE."""
import re

from .formats import require

KEYWORDS = {
    'alignas', 'alignof', 'auto', 'bool', 'char', 'class', 'const', 'constexpr', 'decltype', 'default', 'delete', 'double',
    'enum', 'explicit', 'extern', 'false', 'float', 'friend', 'inline', 'int', 'long', 'mutable', 'noexcept', 'nullptr',
    'operator', 'override', 'final', 'private', 'protected', 'public', 'return', 'short', 'signed', 'sizeof', 'static',
    'static_assert', 'static_cast', 'reinterpret_cast', 'const_cast', 'struct', 'template', 'this', 'true', 'typedef',
    'typename', 'union', 'unsigned', 'using', 'virtual', 'void', 'volatile', 'wchar_t', 'char16_t', 'char32_t',
    'size_t', 'namespace',
}
# Types a header only declares, which a mod and the base pass only by pointer and never read the inside of: {name: why}.
OPAQUE = {}
# The language's own type names.
TYPE_WORDS = {'void', 'int', 'char', 'bool', 'short', 'long', 'float', 'double', 'unsigned', 'signed', 'auto', 'wchar_t',
              'char16_t', 'char32_t', 'size_t'}
TOKEN = re.compile(r'::|[A-Za-z_]\w*|0[xX][0-9a-fA-F]+[uUlL]*|\d+[uUlL]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|\S')


def tokens(text):
    return TOKEN.findall(text)


def identifier(token):
    return re.fullmatch(r'[A-Za-z_]\w*', token) is not None


def matching(toks, at, opening, closing):
    """The index of the token that closes the one at `at`."""
    depth = 0
    for i in range(at, len(toks)):
        depth += (toks[i] == opening) - (toks[i] == closing)
        if not depth:
            return i
    raise ValueError(f'Unbalanced {opening} in the SDK\'s headers')


class Definition:
    """One definition: its kind (aggregate, enum, alias, constant, enumerator), name, file, the scope it is in (the
    namespaces and structures around it, outermost first) and its tokens (an aggregate's or enum's body, an alias's or
    constant's value)."""

    def __init__(self, kind, name, path, scope, body, parameters=()):
        self.kind, self.name, self.path, self.scope, self.body, self.parameters = kind, name, path, tuple(scope), body, set(parameters)

    @property
    def key(self):
        return f'{self.path} {"::".join((*[s for s in self.scope if s.startswith("+")], self.name)).replace("+", "")}'

    @property
    def text(self):
        return ' '.join(self.body)


class Headers:
    """Every definition in a set of headers, by name."""

    def __init__(self, files):
        """`files`: {path: code without comments and preprocessor lines}."""
        self.by_name, self.aliases = {}, {}
        for path, text in files.items():
            self.read(path, tokens(text))

    def add(self, definition):
        self.by_name.setdefault(definition.name, []).append(definition)

    def read(self, path, toks, scope=(), start=0, end=None, template=(), params=()):
        """Definitions between `start` and `end` in a namespace or a structure's body (scope: names, a structure's with
        a leading +)."""
        end = len(toks) if end is None else end
        i, statement = start, start
        while i < end:
            t = toks[i]
            if t == 'template' and i + 1 < end and toks[i + 1] == '<':
                close = matching(toks, i + 1, '<', '>')
                template = [toks[j] for j in range(i + 2, close) if identifier(toks[j]) and toks[j + 1] in (',', '>', '=')
                            and toks[j] not in KEYWORDS]
                i = close + 1
                continue
            if t == 'namespace':
                inline = i > start and toks[i - 1] == 'inline'
                j = i + 1
                names = []
                while toks[j] != '{' and toks[j] != '=' and toks[j] != ';':
                    if identifier(toks[j]):
                        names.append(toks[j])
                    j += 1
                if toks[j] == '{':
                    close = matching(toks, j, '{', '}')
                    self.read(path, toks, scope if inline else (*scope, *names), j + 1, close, params=params)
                    i = statement = close + 1
                    continue
                if toks[j] == '=':  # namespace a = b::c;
                    stop = self.statement_end(toks, j, end)
                    self.aliases[names[0]] = [s for s in toks[j + 1:stop] if identifier(s)]
                    i = statement = stop + 1
                    continue
            if t in ('struct', 'class', 'union') and i + 1 < end:
                j = i + 1
                while toks[j] in ('alignas',) or toks[j] == '(':
                    j = matching(toks, j + 1, '(', ')') + 1 if toks[j] == 'alignas' else j + 1
                name = toks[j] if identifier(toks[j]) and toks[j] != 'final' else None
                k = j + (1 if name else 0)
                while k < end and toks[k] not in ('{', ';', '(', ')', ',', '='):
                    k += 1
                if k < end and toks[k] == '{' and name:
                    close = matching(toks, k, '{', '}')
                    self.add(Definition('aggregate', name, path, scope, toks[k + 1:close], (*params, *template)))
                    self.read(path, toks, (*scope, '+' + name), k + 1, close, params=(*params, *template))
                    template = ()
                    i = close + 1
                    continue
            if t == 'enum' and i + 1 < end:
                j = i + 1
                if toks[j] in ('class', 'struct'):
                    j += 1
                name = toks[j] if identifier(toks[j]) else None
                k = j
                while k < end and toks[k] not in ('{', ';'):
                    k += 1
                if k < end and toks[k] == '{':
                    close = matching(toks, k, '{', '}')
                    body = toks[j + (1 if name else 0):close + 1]
                    if name:
                        self.add(Definition('enum', name, path, scope, body))
                    for enumerator, value in enumerators(toks[k + 1:close]):
                        self.add(Definition('enumerator', enumerator, path, scope, value))
                    i = close + 1
                    continue
            if t == 'using' and i + 2 < end and identifier(toks[i + 1]) and toks[i + 2] == '=':
                stop = self.statement_end(toks, i, end)
                self.add(Definition('alias', toks[i + 1], path, scope, toks[i + 3:stop], (*params, *template)))
                template = ()
                i = statement = stop + 1
                continue
            if t == 'typedef':
                stop = self.statement_end(toks, i, end)
                body = toks[i + 1:stop]
                name = typedef_name(body)
                if name:
                    self.add(Definition('alias', name, path, scope, [b for b in body if b != name], (*params, *template)))
                i = statement = stop + 1
                continue
            if t == '{':  # a function's body, an initializer: nothing in it is a definition here
                close = matching(toks, i, '{', '}')
                if toks[statement:i] == ['extern', '"C"']:  # extern "C" { ... }
                    self.read(path, toks, scope, i + 1, close, params=params)
                i = statement = close + 1
                if i < end and toks[i] == ';':
                    i = statement = i + 1
                continue
            if t == ';':
                self.constant(path, toks[statement:i], scope, params)
                statement = i + 1
                template = ()
            i += 1

    @staticmethod
    def statement_end(toks, i, end):
        depth = 0
        for j in range(i, end):
            depth += toks[j] in '({[' and len(toks[j]) == 1
            depth -= toks[j] in ')}]' and len(toks[j]) == 1
            if toks[j] == ';' and depth <= 0:
                return j
        return end

    def constant(self, path, statement, scope, params=()):
        """Constants: `[static] const|constexpr <type> name = value[, name = value];`."""
        if '=' not in statement or not any(s in ('const', 'constexpr') for s in statement[:statement.index('=')]):
            return
        first, *rest = split_top(statement, ',')
        head = first[:first.index('=')] if '=' in first else first
        if '(' in head or len(head) < 2 or not identifier(head[-1]) or head[-1] in KEYWORDS:
            return
        self.add(Definition('constant', head[-1], path, scope, first[len(head) + 1:], params))
        for more in rest:
            if len(more) > 2 and identifier(more[0]) and more[1] == '=':
                self.add(Definition('constant', more[0], path, scope, more[2:]))

    def find(self, name, scope, path, kinds=None):
        """The definitions a name (possibly qualified) used in `scope` of `path` can be."""
        parts = [p for p in name.split('::') if p]
        if len(parts) > 1 and parts[0] in self.aliases:
            parts = [*self.aliases[parts[0]], *parts[1:]]
        found = [d for d in self.by_name.get(parts[-1], ()) if kinds is None or d.kind in kinds]
        if len(parts) > 1:
            return [d for d in found if bare(d.scope)[-(len(parts) - 1):] == tuple(parts[:-1])]
        # As a compiler looks: from the innermost scope outwards; then any of the same file; then any.
        here = bare(scope)
        for n in range(len(here), -1, -1):
            inner = [d for d in found if bare(d.scope) == here[:n]]
            if inner:
                return inner
        return [d for d in found if d.path == path] or found


def bare(scope):
    """A scope's names, a structure's without its mark."""
    return tuple(s.lstrip('+') for s in scope)


def scope_at(text, offset):
    """The namespaces and structures (with a leading +) open at `offset` of `text`."""
    stack = []
    toks = list(re.finditer(r'[A-Za-z_]\w*|::|[{};]', text[:offset]))
    for i, m in enumerate(toks):
        if m[0] == '{':
            label = None
            for back in range(i - 1, max(-1, i - 12), -1):
                word = toks[back][0]
                if word in (';', '{', '}'):
                    break
                if word == 'namespace':
                    names = [w[0] for w in toks[back + 1:i] if w[0] != '::']
                    label = names or ['']
                    break
                if word in ('struct', 'class', 'union') and back + 1 < i and toks[back + 1][0] not in ('{',):
                    label = ['+' + toks[back + 1][0]]
                    break
            stack.append(label)
        elif m[0] == '}' and stack:
            stack.pop()
    return tuple(name for label in stack if label for name in label if name)


def enumerators(toks):
    """(name, value tokens) of each enumerator."""
    out, at = [], 0
    while at < len(toks):
        stop = at
        depth = 0
        while stop < len(toks) and not (toks[stop] == ',' and depth == 0):
            depth += toks[stop] in '(<' and len(toks[stop]) == 1
            depth -= toks[stop] in ')>' and len(toks[stop]) == 1
            stop += 1
        part = toks[at:stop]
        if part and identifier(part[0]):
            out.append((part[0], part[2:] if len(part) > 2 and part[1] == '=' else []))
        at = stop + 1
    return out


def typedef_name(body):
    """The name a typedef gives: inside `(*name)`, else its last identifier."""
    for i in range(len(body) - 2):
        if body[i] == '(' and body[i + 1] == '*' and identifier(body[i + 2]):
            return body[i + 2]
    names = [b for b in body if identifier(b) and b not in KEYWORDS]
    return names[-1] if names else None


def qualified(toks):
    """The tokens, with each `a :: b :: c` joined into one name."""
    out = []
    i = 0
    while i < len(toks):
        if toks[i] == '::' and i + 1 < len(toks):
            if out and identifier(out[-1].split('::')[-1]) and out[-1] not in KEYWORDS:
                out[-1] = out[-1] + '::' + toks[i + 1]
            else:
                out.append('::' + toks[i + 1])
            i += 2
            continue
        out.append(toks[i])
        i += 1
    return out


def split_top(toks, mark):
    """`toks` split at each `mark` outside brackets."""
    parts, depth, current = [], 0, []
    for t in toks:
        if t in ('(', '[', '{', '<'):
            depth += 1
        elif t in (')', ']', '}', '>'):
            depth -= 1
        if t == mark and depth == 0:
            parts.append(current)
            current = []
        else:
            current.append(t)
    parts.append(current)
    return [p for p in parts if p]


def parameter_types(toks):
    """(types, values) a parameter list uses, without the parameters' own names."""
    types, values = [], []
    for parameter in split_top(toks, ','):
        parameter = parameter[:parameter.index('=')] if '=' in parameter else parameter
        more_types, more_values = declarator_types(parameter, named=None)
        types += more_types
        values += more_values
    return types, values


def declarator_types(toks, named=True):
    """(types, values) a declaration uses: the names in its type, its array bounds and template arguments (values), and
    a function pointer's result and parameters. `named`: it has a name (a member); None: it may (a parameter)."""
    toks = qualified(toks)
    types, values = [], []
    # A function pointer: <result> ( * name ) ( parameters ), or ( * ) for a type.
    for i in range(len(toks) - 1):
        if toks[i] == '(' and toks[i + 1] in ('*', '&'):
            close = matching(toks, i, '(', ')')
            inner = toks[i + 2:close]
            rest = toks[close + 1:]
            result_types, result_values = declarator_types(toks[:i] + ['_'], True)
            types += result_types
            values += result_values
            values += [t for t in inner if identifier(t) and t not in KEYWORDS][1:]
            if rest and rest[0] == '(':
                end = matching(rest, 0, '(', ')')
                more_types, more_values = parameter_types(rest[1:end])
                types += more_types
                values += more_values
            return types, values
    body, bounds = [], []
    i = 0
    while i < len(toks):
        if toks[i] == '[':
            close = matching(toks, i, '[', ']')
            bounds += toks[i + 1:close]
            i = close + 1
            continue
        if toks[i] == '<':
            close = matching(toks, i, '<', '>')
            values += [t for t in toks[i + 1:close] if identifier(t.split('::')[-1]) and t not in KEYWORDS]
            body.append('<>')
            i = close + 1
            if i < len(toks) and toks[i].startswith('::'):  # a member of a template: the template is what is named
                i += 1
            continue
        if toks[i] == ':':  # a bit-field's width
            bounds += toks[i + 1:]
            break
        body.append(toks[i])
        i += 1
    names = [t for t in body if identifier(t.split('::')[-1]) and t not in KEYWORDS]
    if names and names[-1] == body[-1]:
        before = body[:-1]
        typed = any(identifier(b.split('::')[-1]) and b not in KEYWORDS or b in TYPE_WORDS for b in before)
        if named or named is None and typed:
            names = names[:-1]
    types += names
    values += [t for t in bounds if identifier(t.split('::')[-1]) and t not in KEYWORDS]
    return types, values


def members(body):
    """(types, values, local names) an aggregate's body uses for its layout. Member functions, static members, static
    assertions and default values are left out: they don't change what a mod and the base read."""
    types, values, local = [], [], set()
    toks = list(body)
    i, statement = 0, []
    while i < len(toks):
        t = toks[i]
        if t == '{':
            close = matching(toks, i, '{', '}')
            head = [s for s in statement if s not in ('public', 'private', 'protected', ':')]
            if head and head[0] in ('struct', 'union', 'class', 'enum'):
                if head[0] == 'enum':
                    local.add(next((s for s in head[1:] if identifier(s) and s not in ('class', 'struct')), ''))
                elif len(head) > 1 and identifier(head[1]):
                    local.add(head[1])
                    inner_types, inner_values, inner_local = members(toks[i + 1:close])
                    types += inner_types
                    values += inner_values
                    local |= inner_local
                else:  # an anonymous union or structure: its members are this one's
                    inner_types, inner_values, inner_local = members(toks[i + 1:close])
                    types += inner_types
                    values += inner_values
                    local |= inner_local
                i = close + 1
                statement = ['nested']  # what follows names its members, as the body's are counted
                continue
            if '(' in statement:  # a function's body
                i = close + 1
                statement = []
                if i < len(toks) and toks[i] == ';':
                    i += 1
                continue
            i = close + 1  # a default value
            statement.append('=')
            continue
        if t == ';':
            types_, values_, local_ = statement_types(statement)
            types += types_
            values += values_
            local |= local_
            statement = []
            i += 1
            continue
        statement.append(t)
        i += 1
    return types, values, local


def statement_types(statement):
    """(types, values, local names) of one member declaration."""
    while len(statement) > 1 and statement[0] in ('public', 'private', 'protected') and statement[1] == ':':
        statement = statement[2:]
    if statement[:1] in (['using'], ['typedef']) and (statement[0] == 'typedef' or '=' in statement):
        name = statement[1] if statement[0] == 'using' else typedef_name(statement[1:])
        rest = statement[3:] if statement[0] == 'using' else [s for s in statement[1:] if s != name]
        types, values = declarator_types(rest, named=False)
        return types, values, {name}
    if not statement or statement[0] in ('static', 'static_assert', 'friend', 'template', 'nested', 'using'):
        return [], [], set()  # no part of the layout
    if '=' in statement:  # a default value
        statement = statement[:statement.index('=')]
    if '(' in statement and statement[statement.index('(') + 1:statement.index('(') + 2] not in (['*'], ['&']):
        return [], [], set()  # a member function, constructor or operator
    first, *rest = split_top(statement, ',')
    types, values = declarator_types(first)
    for more in rest:
        values += declarator_types(['_'] + more)[1]
    return types, values, set()


def uses(d):
    """(types, values, names it defines itself) of a definition."""
    if d.kind == 'aggregate':
        return members(d.body)
    if d.kind == 'enum':
        head = d.body[:d.body.index('{')] if '{' in d.body else []
        types = [t for t in qualified(head) if identifier(t.split('::')[-1]) and t not in KEYWORDS]
        inner = d.body[d.body.index('{') + 1:-1] if '{' in d.body else []
        values = [t for _, value in enumerators(inner) for t in qualified(value) if identifier(t.split('::')[-1])]
        return types, values, set()
    if d.kind == 'alias':
        types, values = declarator_types(list(d.body), named=False)
        return types, values, set()
    values = [t for t in qualified(list(d.body)) if identifier(t.split('::')[-1]) and t not in KEYWORDS]
    return [], values, set()


def builtin(name):
    """A word of the language or the compiler's, or a macro's (the headers' macros are not read)."""
    return name in KEYWORDS or re.fullmatch(r'__\w+__|[A-Z][A-Z0-9_]*[A-Z0-9]', name) is not None


def walk(headers, roots):
    """{key: definition} of every definition the roots reach, and [(name, key of the definition using it)] of the names
    that reach none. `roots`: [(definition, types, values)] for declarations that are no definition of their own."""
    found, unresolved, queue = {}, [], list(roots)
    while queue:
        d, types, values, local = queue.pop()
        scope = (*d.scope, '+' + d.name) if d.kind == 'aggregate' else d.scope
        known = local | set(d.parameters)
        for name, kinds in [*((t, ('aggregate', 'enum', 'alias')) for t in types), *((v, None) for v in values)]:
            first = name.split('::')[0] or name.split('::')[1]
            if builtin(name) or name in known or first in known or name == '_' or not identifier(name.split('::')[-1]):
                continue
            matches = headers.find(name, scope, d.path, kinds)
            if not matches:
                if name.split('::')[-1] not in OPAQUE:
                    unresolved.append((name, d.key))
                continue
            for m in matches:
                if m.key not in found:
                    found[m.key] = m
                    queue.append((m, *uses(m)))
    return found, sorted(set(unresolved))


def unnamed(parameters):
    """A parameter list's tokens without the parameters' names and default values, which a call does not depend on."""
    out = []
    for parameter in split_top(list(parameters), ','):
        parameter = parameter[:parameter.index('=')] if '=' in parameter else parameter
        if parameter and identifier(parameter[-1]) and parameter[-1] not in KEYWORDS and any(
                identifier(p) and p not in KEYWORDS or p in TYPE_WORDS for p in parameter[:-1]):
            parameter = parameter[:-1]
        out.append(' '.join(parameter))
    return ' , '.join(out)
