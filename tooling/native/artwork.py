"""Open-XY native / artwork."""
import json
import re
import xml.etree.ElementTree as ET
from .. import extensions, screen, stock_content
from ..adapters import aux_preset_files, catalog_entry, check_aux_presets, preset_files
from ..definitions import extended_display, paged
from ..formats import require, sha
from ..loadable import loader_source
from ..machines import by_kind, sample_path
from ..pipeline import read
from ..svg_safety import ARTWORK_LIMIT, NUMBER, validate_nodes, validate_xml
from .settings import extensions_of, subset
from .units import SAMPLE_STUDIO_ASSET, built_in, has_loader


def player_page_ids(prefix):
    """A player page's artwork IDs: input dots, the chord line, output keys and activity dots."""
    return ([f'{prefix}_dot_{i}' for i in range(24)] + [f'{prefix}_text'] +
            [f'{prefix}_key_{i}' for i in range(128)] + [f'{prefix}_played_{i}' for i in range(128)])


def player_header_ids(identity):
    """The two-row header the SDK adds to a paged player's page: eight bar nodes, then sixteen texts."""
    return [f'{identity}_node_{i}' for i in range(8)] + [f'{identity}_text_{i}' for i in range(16)]


def display_ids(prefix, display):
    """Artwork IDs of a display: its nodes (the first are the mutable paths), its
    text slots, then its palette entries."""
    return ([f'{prefix}_node_{i}' for i in range(display['nodes'])] +
            [f'{prefix}_text_{i}' for i in range(display['texts'])] +
            [f'{prefix}_palette_{i}' for i in range(display['palette'])])


def header_ids(prefix):
    """Optional authored header leaves, values then titles, for standalone hosts."""
    return [f'{prefix}_header_{kind}_{i}' for kind in ('value', 'title') for i in range(4)]


def panel_root(fragment, source):
    """An artwork fragment: one well-formed root element, such as <g id="<prefix>_panel">."""
    validate_xml(fragment)
    try:
        return ET.fromstring(fragment)
    except ET.ParseError as error:
        raise ValueError(f'{source} must be one SVG element, such as <g id="..._panel">...</g> ({error})') from None


def glyph_commands(node):
    """A glyph outline: absolute M, L, C and Z only, at most 16 commands, no transform."""
    require(node is not None and node.tag == 'path' and not node.get('transform'),
            'A glyph outline is an untransformed path')
    data = node.get('d', '')
    token = r'[MLCZ]|[-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)'
    require(re.fullmatch(r'[\s,]*', re.sub(token, '', data)) is not None,
            'A glyph outline uses absolute M, L, C and Z only')
    tokens, result, i, closed = re.findall(token, data), [], 0, True
    while i < len(tokens):
        verb = tokens[i]
        i += 1
        require(verb in 'MLCZ' and (not closed or verb == 'M'), 'A glyph contour starts with M')
        n = {'M': 2, 'L': 2, 'C': 6, 'Z': 0}[verb]
        values = tokens[i:i + n]
        i += n
        require(len(values) == n and all(re.fullmatch(NUMBER, v) for v in values), 'A glyph command lacks coordinates')
        require(all(abs(float(v)) <= 8192 for v in values), 'Glyph coordinates are within 8192 pixels')
        result.append((verb, values))
        closed = verb == 'Z'
        require(len(result) <= 16, 'A glyph outline has at most 16 commands')
    require(result, 'A glyph outline is empty')
    return result


def glyph_ids(prefix, display):
    """Each glyph definition's two outlines: <prefix>_glyph_<definition>_<0|1>."""
    return [f'{prefix}_glyph_{d}_{p}' for d in range(display.get('glyphDefinitions', 0)) for p in range(2)]


def check_glyphs(by_id, prefix, display):
    """Glyph outlines, and each instance's two stroke-only nodes reserving 16 distinct points."""
    if not display.get('glyphs'):
        return
    for index, name in enumerate(glyph_ids(prefix, display)):
        commands = glyph_commands(by_id.get(name))
        # The stock parser merges repeated points: the first outline needs two distinct ones.
        points = {(int(float(values[-2]) * 1024), int(float(values[-1]) * 1024)) for _, values in commands if values}
        require(index % 2 or (len(commands) >= 2 and len(points) >= 2), "A glyph's first outline draws something: " + name)
    for index in range(display['glyphStart'], display['glyphStart'] + 2 * display['glyphs']):
        name = f'{prefix}_node_{index}'
        node = by_id.get(name)
        require(node is not None and node.tag == 'path' and node.get('fill') == 'none',
                'A glyph instance node is a path with fill="none": ' + name)
        # The stock parser merges repeated points, so the 16 reserved points are distinct in Q10.
        commands = glyph_commands(ET.Element('path', {'d': node.get('d', '')}))
        require(len(commands) == 16 and [v for v, _ in commands] == ['M'] + ['L'] * 15 and
                len({tuple(int(float(x) * 1024) for x in values) for _, values in commands}) == 16,
                'A glyph instance node reserves M and 15 L to 16 distinct points: ' + name)


def check_extended_outlines(by_id, prefix, display):
    """An extended display's paths: each as its topology reserves them (cubic, quadratic,
    open, segmented or closed), checked before the device only moves their coordinates."""
    points, commands = display['points'], display.get('commands', 0)
    for index, name in enumerate(display_ids(prefix, display)[:display['paths']]):
        node = by_id.get(name)
        verbs = re.findall(r'[A-Za-z]', node.get('d', '')) if node is not None else []
        coordinates = re.findall(NUMBER, node.get('d', '')) if node is not None else []
        cubic, quadratic = bool(display.get('cubic')), bool(display.get('quadratic'))
        segments = bool(display.get('segmentPaths', 0) & (1 << index))
        opened = cubic or bool(display.get('openPaths', 0) & (1 << index))
        if quadratic:
            expected, pairs, topology = ['M'] + ['Q'] * (commands - 1), 2 * commands - 1, 'M and %d Q' % (commands - 1)
        elif cubic:
            expected, pairs, topology = ['M', 'C'], points, 'M and C'
        elif segments:
            expected, pairs, topology = ['M', 'L'] * (points - 1), 2 * (points - 1), '%d M/L pairs' % (points - 1)
        else:
            expected = ['M'] + ['L'] * (points - 1) + ([] if opened else ['Z'])
            pairs, topology = points, 'M, %d L%s' % (points - 1, '' if opened else ' and Z')
        require(node is not None and node.tag == 'path' and verbs == expected and len(coordinates) == 2 * pairs and
                (display.get('affine') or cubic or node.get('fill') == 'none'),
                'Mutable path must contain exactly %s with %d coordinate pairs%s: %s'
                % (topology, pairs, '' if display.get('affine') or cubic else ', unfilled', name))
        if quadratic or cubic:
            continue
        # The stock parser merges repeated points; adjacent segments share their vertex.
        q10 = [(round(float(x) * 1024), round(float(y) * 1024)) for x, y in zip(coordinates[::2], coordinates[1::2])]
        if segments:
            require(all(q10[2 * i + 1] == q10[2 * i + 2] for i in range(points - 2)),
                    'Separate segments share each inner vertex with the next segment: ' + name)
            q10 = q10[::2] + q10[-1:]
        require(len(set(q10)) == points,
                'Mutable outline repeats a point; the device merges repeated points, so keep each distinct: ' + name)


def check_rgba(by_id, prefix, display):
    """A direct-colour display's nodes own explicit paint, which the device recolours in place."""
    for name in display_ids(prefix, display)[:display['nodes']]:
        node = by_id[name]
        require('opacity' not in node.attrib, 'RGBA nodes use fill-opacity and stroke-opacity, not opacity: ' + name)
        for paint in ('fill', 'stroke'):
            value = node.get(paint, 'none')
            require(value == 'none' or re.fullmatch(r'#[0-9A-Fa-f]{6}', value),
                    'RGBA nodes take #RRGGBB or none: ' + name)
            if value != 'none':
                require(0 < float(node.get(paint + '-opacity', '1')) <= 1,
                        'RGBA paint starts visible, its opacity above 0: ' + name)


def check_outlines(by_id, prefix, display):
    """Drawing paths are the first nodes: exactly M, (points - 1) L and Z; filled paths must enclose area."""
    if extended_display(display):
        return check_extended_outlines(by_id, prefix, display)
    points = display['points']
    for name in display_ids(prefix, display)[:display['paths']]:
        node = by_id.get(name)
        commands = re.findall(r'[A-Za-z]', node.get('d', '')) if node is not None else []
        coordinates = re.findall(NUMBER, node.get('d', '')) if node is not None else []
        require(node is not None and node.tag == 'path' and commands == ['M'] + ['L'] * (points - 1) + ['Z'] and
                len(coordinates) == 2 * points,
                'Mutable outline must contain exactly M, %d L and Z: %s' % (points - 1, name))
        # The stock parser merges repeated points, leaving fewer than the frame
        # binds, and the device then no longer reshapes the outline. Points are
        # compared as the Q10 coordinates the device holds.
        pairs = [(round(float(x) * 1024), round(float(y) * 1024)) for x, y in zip(coordinates[::2], coordinates[1::2])]
        require(len(set(pairs)) == points,
                'Mutable outline repeats a point; the device merges repeated points, so keep each distinct: ' + name)
        if node.get('fill') != 'none':
            require(re.fullmatch(r'#[0-9A-Fa-f]{6}', node.get('fill', '')),
                    'Filled mutable paths need an explicit #RRGGBB fill: ' + name)
            area = sum(x * pairs[(i + 1) % points][1] - pairs[(i + 1) % points][0] * y
                       for i, (x, y) in enumerate(pairs))
            require(area != 0, 'Filled mutable paths must enclose area: ' + name)


def check_bindings(by_id, prefix, display):
    """The display's nodes, text slots and outlines in the artwork; returns its palette IDs.
    Every frame sets a bound element's whole transform, so the authored one is a
    plain translation or none: the pose before the first frame."""
    ids = display_ids(prefix, display)
    count = display['nodes'] + display['texts']
    bound, texts, palette = ids[:display['nodes']], ids[display['nodes']:count], ids[count:]
    check_outlines(by_id, prefix, display)
    check_glyphs(by_id, prefix, display)
    if display.get('rgba'):
        check_rgba(by_id, prefix, display)
    for name in bound + texts:
        node = by_id.get(name)
        kind = ('text',) if name in texts else ('path', 'circle')
        require(node is not None and node.tag in kind, 'Authored SVG is missing %s %s' % ('/'.join(kind), name))
        require(re.fullmatch(r'(matrix\(1 0 0 1 (%s) (%s)\))?' % (NUMBER, NUMBER), node.get('transform', '')),
                'Bound elements take transform="matrix(1 0 0 1 x y)" or none: ' + name)
    for name in texts:
        node = by_id[name]
        require(not {'x', 'y'} & set(node.keys()) and len(node.text or '') < 24,
                'Text slots are positioned by their transform and hold at most 23 characters: ' + name)
    for name in header_ids(prefix):
        node = by_id.get(name)
        if node is not None:
            require(node.tag == 'text', 'Header bindings must be text leaves: ' + name)
            require(len(node.text or '') < 24, 'Header bindings hold at most 23 characters: ' + name)
    return palette


def check_palette(by_id, palette):
    """Renderers copy donor paint verbatim; every consumer uses this policy."""
    for name in palette:
        node = by_id.get(name)
        require(node is not None and node.tag in ('path', 'circle') and node.get('fill') not in (None, 'none') and
                node.get('stroke') not in (None, 'none') and float(node.get('stroke-width', '0')) > 0,
                'Bound node needs visible explicit fill and stroke: ' + name)
        require(all(re.fullmatch(r'#[0-9A-Fa-f]{6}', node.get(k)) for k in ('fill', 'stroke')),
                'Palette donors need #RRGGBB fill and stroke: ' + name)


def validate_panel(m, fragment=None):
    """The authored SVG subset plus the display contract's required node bindings."""
    check_variant = fragment is None and getattr(m, 'grayscale', None)
    fragment = read(m.root / 'panel.svg.fragment') if fragment is None else fragment
    require(len(fragment) <= ARTWORK_LIMIT, f'Artwork over {ARTWORK_LIMIT // 1024} KiB: ' + m.source('panel.svg.fragment'))
    nodes = list(panel_root(fragment, m.source('panel.svg.fragment')).iter())
    ids = [node.get('id') for node in nodes if node.get('id')]
    require(len(ids) == len(set(ids)), 'Duplicate authored SVG ID')
    by_id = {node.get('id'): node for node in nodes if node.get('id')}

    def visible(name, tags=('path', 'circle')):
        node = by_id.get(name)
        require(node is not None and node.tag in tags and node.get('fill') not in (None, 'none') and
                node.get('stroke') not in (None, 'none') and float(node.get('stroke-width', '0')) > 0,
                'Bound node needs visible explicit fill and stroke: ' + name)

    if m.display == 'player':
        # A player page: dots that show or hide, and the line its text replaces.
        names = player_page_ids(m.prefix)
        output = names[25:]
        has_output = any(name in by_id for name in output)
        require(not has_output or all(name in by_id for name in output),
                'Player output keyboard needs all 128 keys and activity dots, or none')
        translate = r'matrix\(1 0 0 1 (%s) (%s)\)' % (NUMBER, NUMBER)
        for name in names[:24] + (output if has_output else []):
            visible(name)
            require(re.fullmatch(translate, by_id[name].get('transform', '')),
                    'Player page dots need transform="matrix(1 0 0 1 x y)": ' + name)
        line = by_id.get(names[24])
        require(line is not None and line.tag == 'text' and re.fullmatch(translate, line.get('transform', '')),
                'Player page line must be a text node with transform="matrix(1 0 0 1 x y)"')
    else:
        check_palette(by_id, check_bindings(by_id, m.prefix, m.definition['resources']['display']))
    validate_nodes(nodes)
    if check_variant:
        from ..graphics import validate_grayscale
        validate_grayscale(m, fragment, read(m.root / m.grayscale))
    return fragment


def page_artwork(m):
    """A machine's validated artwork. A paged player's gains the two-row header,
    first in its root group so that it paints under the player's own artwork."""
    fragment = validate_panel(m)
    if m.display != 'player' or not paged(m.definition):
        return fragment
    root = re.match(rb'\s*<g\b[^<>]*(?<!/)>', fragment)
    require(root, "A paged player's artwork needs a <g> root: " + m.source('panel.svg.fragment'))
    header = screen.page_header(m.prefix + '_header', 0).rstrip().encode('utf-8')
    artwork = fragment[:root.end()] + b'\n' + header + fragment[root.end():]
    require(len(artwork) <= ARTWORK_LIMIT, f"A paged player's artwork with its page header is over "
            f'{ARTWORK_LIMIT // 1024} KiB: ' + m.source('panel.svg.fragment'))
    return artwork


def extend_catalog(catalog, profile, machines):
    """Append each machine's entry to its stock list; nothing else changes.

    The insertion offsets are bound to the exact authenticated stock catalog.
    """
    listed = [m for m in machines if catalog_entry(m)]  # aux machines are not in tracks 1-8's list
    groups = dict(engine_types=by_kind(listed, 'synth', 'drum', 'sample'), fx_types=by_kind(listed, 'effect'),
                  seq_types=by_kind(listed, 'player'))
    result, base = catalog, json.loads(catalog)
    for key, at in sorted(profile['stock_catalog_inserts'].items(), key=lambda item: -item[1]):
        result = result[:at] + ''.join(catalog_entry(m) for m in groups[key]).encode('utf-8') + result[at:]
    added = {key: [json.loads(catalog_entry(m).strip().lstrip(',')) for m in group] for key, group in groups.items()}
    require(all(len(entry['default_params']) == 8 for group in added.values() for entry in group), 'Invalid catalog entry')
    require(json.loads(result) == dict(base, **{key: base[key] + added[key] for key in groups}),
            'Unexpected catalog modification')
    return result


def performance_asset(extensions):
    """Coalesce identical shared caption banks and at most one shape bank."""
    bank, shapes = {}, {}
    for ext in extensions:
        if 'performancePanel' not in getattr(ext, 'performance', ()):
            continue
        path = ext.root / 'performance.svg'
        if not path.is_file():
            continue
        with path.open('rb') as source:
            data = source.read(ARTWORK_LIMIT + 1)
        require(len(data) <= ARTWORK_LIMIT and b'<!' not in data, 'Invalid performance artwork')
        validate_xml(data)
        root = ET.fromstring(data)
        require(root.tag == '{http://www.w3.org/2000/svg}svg' and root.get('viewBox') == '0 0 480 220',
                'Invalid panel size')
        for n in root.iter():
            require(n.tag.startswith('{http://www.w3.org/2000/svg}'), 'Invalid panel namespace')
            n.tag = n.tag.rsplit('}', 1)[-1]
        validate_nodes(list(root.iter())[1:])
        current = {n.get('id'): ET.tostring(n) for n in root}
        captions = {f'panel_text_{i}' for i in range(48)} | {f'panel_palette_{i}' for i in range(8)}
        require(captions <= current.keys() and len(current) == len(root), 'Incomplete panel bank')
        # Group by purpose in authored order. The first shape is the opaque
        # background. Placing text before shapes hides every control label.
        ids = [f'panel_{group}_{i}' for group, n in (('palette', 8), ('text', 48)) for i in range(n)]
        common = {k: current.pop(k) for k in ids}
        require(not bank or bank == common, 'Incompatible panel captions')
        bank = common
        if current:
            require(set(current) == {f'panel_node_{i}' for i in range(89)}, 'Incomplete shape bank')
            require(not shapes or list(shapes.items()) == list(current.items()), 'Incompatible panel artwork')
            shapes = current
    if bank:
        result = (b'<svg xmlns="http://www.w3.org/2000/svg" width="480" height="220" viewBox="0 0 480 220">'
                  + b''.join(bank[f'panel_palette_{i}'] for i in range(8))
                  + b''.join(shapes.values())
                  + b''.join(bank[f'panel_text_{i}'] for i in range(48)) + b'</svg>')
        require(len(result) <= ARTWORK_LIMIT, 'Combined performance artwork is too large')
        validate_xml(result)
        # A nested ID can also appear in a different contributor's group.
        merged = list(ET.fromstring(result).iter())[1:]
        ids = [node.get('id') for node in merged if node.get('id')]
        require(len(ids) == len(set(ids)), 'Duplicate merged SVG ID')
        return result


def prepare_assets(catalog, profile, machines):
    """The files below content/ a build installs: stock's catalog with the built-in machines' entries, and their
    artwork and presets. A synth loaded from its own file adds none: its .xymod carries them (loadable_files), and the
    base serves them from there, the generic page's artwork included."""
    from . import extend_catalog
    require(sha(catalog) == profile['stock_catalog_sha256'], 'Stock catalog hash mismatch')
    loader = has_loader(machines)
    machines = subset(machines, built_in(machines))
    outputs = {'content/op1_factory.json': extend_catalog(catalog, profile, machines)}
    owners = {}  # every file a machine or extension adds, by who adds it
    for m in machines:
        if m.display != 'stock':
            outputs[f'content/display/{m.native_name}.svg'] = screen.compose(
                page_artwork(m), full_canvas=bool(m.definition['resources'].get('display', {}).get('fullCanvas')),
                kit=m.kind == 'drum')
        for path, preset in preset_files(m).items():
            outputs[path] = (json.dumps(preset, indent=2) + '\n').encode('utf-8')
        # A sample engine's own samples (SDK 1.10), installed as they are.
        for name, sample in (m.samples or {}).items():
            outputs[sample_path(m.id, name)] = sample.path.read_bytes()
        owners.update({path: 'Machine ' + m.id for path in outputs if path not in owners})
    check_aux_presets(machines)
    for m in machines:
        outputs.update(aux_preset_files(m))
        owners.update({path: 'Machine ' + m.id for path in outputs if path not in owners})
    panel = performance_asset(extensions_of(machines))
    if panel:
        name = 'content/display/performance.svg'
        require(name not in outputs, 'Display asset collision: ' + name)
        outputs[name] = panel
        owners[name] = 'Performance panel'
    for e in extensions_of(machines):
        if e.master_processor is not None:
            path = e.root / e.master_processor['artwork']
            name = 'content/display/' + path.name
            require(name not in outputs, 'Display asset collision: ' + name)
            outputs[name] = extensions.validate_master_artwork(path)
            owners[name] = 'Extension ' + e.id
        if e.sample_studio:
            require(SAMPLE_STUDIO_ASSET not in outputs, 'Display asset collision: ' + SAMPLE_STUDIO_ASSET)
            outputs[SAMPLE_STUDIO_ASSET] = read(e.root / extensions.SAMPLE_STUDIO_ARTWORK)
            owners[SAMPLE_STUDIO_ASSET] = 'Extension ' + e.id
    # The generic page is the base's own (LoadPackage.hpp kGenericPage): an installed file of its name would hide it.
    require(not loader or 'content/display/' + loader_source.GENERIC_ASSET not in outputs,
            'Display asset collision: ' + loader_source.GENERIC_ASSET)
    # Stock's own content is never replaced (tooling.stock_content). The menu file is the
    # one stock file a build writes: stock's, extended.
    for path, owner in owners.items():
        if path != 'content/op1_factory.json':
            stock_content.check_output(path, owner, profile)
    return outputs
