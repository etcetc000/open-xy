"""Projects on a test's card: what is in a project file, and the pair of files Open-XY up to 0.9 saved."""
import base64
import json
import zlib

from tooling import project_file, projects


def opened(song):
    """A project file's contents, to look at or to change."""
    return project_file.read(song.read_bytes())


def stored(song, project):
    """Write a project file with changed contents, which need not follow the format's rules. A part can be its text."""
    manifest = {'schema': project_file.SCHEMA, 'schema_version': project_file.SCHEMA_VERSION, 'mods': project.mods}
    entries = [(project_file.PROJECT, project.data), (project_file.MANIFEST, projects.canonical_json(manifest))]
    entries += [(project_file.part_name(name), (part if isinstance(part, str) else json.dumps(part)).encode())
                for name, part in project.parts.items()]
    song.write_bytes(project_file.pack(entries))


def states(project):
    """What each track's player kept, by track: (player ID, bytes)."""
    return {int(track): (entry['player'], base64.b64decode(entry['state']))
            for track, entry in project.parts[projects.PLAYERS]['tracks'].items()}


def as_pair(song, project, part=False):
    """The same project as `song`, an `.xy`, with its companion; `part` puts the players in a file of their own."""
    song.write_bytes(project.data)
    numbers = {kind: {mod['id']: mod[kind] for mod in project.mods if kind in mod} for kind in project_file.KINDS}
    layout = {name: {kind: number, 'page': 1} for kind in ('engine', 'effect') for name, number in numbers[kind].items()}
    layout.update({name: {'player': number, 'page': 1} for name, number in numbers['player'].items()})
    document = json.loads(projects.companion(project.data, layout))
    sections = document['sections']
    sections.update(project.parts)
    if part:
        players = {**document, 'sections': {projects.PLAYERS: sections.pop(projects.PLAYERS),
                                            'open-xy.part': {'version': 1}}}
        raw = projects.canonical_json(players)
        projects.part_path(song).write_bytes(raw)
        sections[projects.PARTS] = {'version': 1, 'players': {'bytes': len(raw), 'crc32': '%08x' % zlib.crc32(raw)}}
    song.with_suffix('.oxy').write_bytes(projects.canonical_json(document))
    return document


LEFT_OUT = 'popup:saving drops mod data:0'


def told(lines):
    """A fixture's output without the notice that something was left out, and whether it was there."""
    return [line for line in lines if line != LEFT_OUT], LEFT_OUT in lines
