"""Browser previews of machines kept in their own files (docs/loadable.md#browser-previews).

A kit lists each `.xymod` package by its row in the package index. The row stays small: the labels of the machine's
controls and its icon, which the builder's lists show, and, where the machine has one, its preview file
`<id>.preview.json` beside the package by size and SHA-256. The builder fetches that file only when it shows the
machine's screen or plays it (builder/core.mjs loadPackagePreview), and shows the machine's icon without it.

The file holds the machine's artwork and the browser preview a kit gives a machine it links in
(browser_kit.machine_preview), built from the release the package was built from. A machine on a stock page has
none, as in a kit, nor has an extension.
"""
from concurrent.futures import ThreadPoolExecutor
import dataclasses
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

from .formats import require, sha
from .pipeline import fresh_output, save_json

SCHEMA = 'open-xy.package-preview'
SUFFIX = '.preview.json'
# The most a preview file may hold, as the builder reads it (builder/core.mjs PACKAGE_PREVIEW_MOST).
MOST_BYTES = 4 * 1024 * 1024


def preview_name(machine_id):
    return machine_id + SUFFIX


def listed_files(row):
    """The names of the files an index row lists: its package, its preview file, and those of its grayscale design."""
    return [part['file'] for own in (row, row.get('grayscale') or {}) for part in (own, own.get('preview') or {})
            if 'file' in part]


def document(m, work, preview_cxx):
    """The preview file's contents for machine `m` (compact JSON bytes), its module built below `work`; None for a
    machine without one: an extension, or a machine on a stock page."""
    from . import native
    from .browser_kit import machine_controls, machine_preview
    if m.kind == 'extension' or m.display == 'stock':
        return None
    # Packaging marks a machine as kept in its own file, whose display code is the loader's: a browser module needs
    # the display code a build links in.
    m = dataclasses.replace(m, loadable=False)
    controls = machine_controls(m)
    record = dict(schema=SCHEMA, schema_version=1, id=m.id, artwork=native.page_artwork(m).decode('utf-8'),
                  positions=controls['positions'], pages=controls['pages'])
    # A developer's grayscale design, which the preview shows when grayscale is chosen for all machines. One with its
    # own display code is left out with that code: the preview converts its artwork instead.
    if m.grayscale and not m.grayscale_include:
        record['grayscaleArtwork'] = (m.root / m.grayscale).read_text(encoding='utf-8')
    # One with its own code has a file and a preview file of its own (write_grayscale), which the row lists. Without
    # those the builder keeps the machine in colour (core.keepsColour).
    if m.grayscale_include:
        record['grayscaleCode'] = True
    # A whole-screen canvas draws no stock header (builder/machine-snapshots.mjs).
    if m.definition['resources'].get('display', {}).get('fullCanvas'):
        record['fullCanvas'] = 1
    # The device draws the screen the file carries: a grayscale design's own module is left out.
    built = machine_preview(m, Path(work), preview_cxx, grayscale=False)
    if built is not None:
        if 'grayscaleArtwork' not in record:  # nor is it named by its SHA-256 where the file doesn't hold it
            built = dict(built, graphics={k: v for k, v in built['graphics'].items() if k != 'grayscale_sha256'})
        record['preview'] = built
    data = json.dumps(record, separators=(',', ':')).encode('utf-8')
    require(len(data) <= MOST_BYTES, f'{m.id}: its preview file is larger than {MOST_BYTES} bytes')
    return data


def list_fields(m):
    """What the index row carries for the builder's lists without the preview file: the controls' labels, the
    machine's own icon, and `features` for a synth that plays on an aux track (builder/core.mjs browseKind)."""
    from .adapters import track_control
    from .browser_kit import machine_controls
    if m.kind == 'extension':
        return {}
    control = track_control(m) if m.kind == 'synth' else None
    return dict(controls=machine_controls(m)['controls'], **({'icon': m.icon} if m.icon else {}),
                **({'features': ['auxTrack']} if control and control.get('aux') else {}))


def row_fields(m, data):
    """The index row's fields for machine `m` whose preview file is `data` (or None)."""
    fields = list_fields(m)
    if data is not None:
        fields['preview'] = dict(file=preview_name(m.id), bytes=len(data), sha256=sha(data))
    return fields


def write(out, m, preview_cxx):
    """Write `m`'s preview file into `out`, if it has one; returns its index row's fields. A preview that cannot be
    built raises (ValueError, OSError or subprocess.SubprocessError, naming why): its caller lists the package without
    a preview, never refuses it for want of one."""
    with tempfile.TemporaryDirectory(prefix='opxy-package-preview-') as work:
        data = document(m, work, preview_cxx)
    if data is not None:
        (Path(out) / preview_name(m.id)).write_bytes(data)
    return row_fields(m, data)


def write_grayscale(out, grey, preview_cxx):
    """Write the preview file of a machine's grayscale design with its own display headers (`grey`, native's
    grayscale_machine) into `out`: a preview file as any other, the design's artwork and module in it. Returns its
    listing, the `preview` of the row's `grayscale`."""
    with tempfile.TemporaryDirectory(prefix='opxy-package-preview-') as work:
        data = document(grey, work, preview_cxx)
    name = grey.id + '.grayscale' + SUFFIX
    (Path(out) / name).write_bytes(data)
    return dict(file=name, bytes=len(data), sha256=sha(data))


def discard(out, machine_id):
    """Remove a machine's preview files from `out`: one of a pair that failed lists neither."""
    for name in (machine_id, machine_id + '.grayscale'):
        (Path(out) / (name + SUFFIX)).unlink(missing_ok=True)


def why_none(m):
    """Why a machine has no preview file by what it is, or None."""
    return ('an extension' if m.kind == 'extension' else 'on a stock page' if m.display == 'stock' else None)


def add_previews(packages, out, machines, preview_cxx, *, overwrite=False, jobs=2, only=None):
    """A copy of the verified package folder `packages` in `out` with a preview file for each machine of `machines`
    (by ID: the machine each package was built from) that has one, listed in its index; with `only` (a set of IDs),
    for those alone, the others listed with their controls. Returns the new index and {ID: why it has no preview} for
    each package asked for left without one."""
    from . import native
    from .loadable import verifier
    packages = Path(packages)
    index, _verified = verifier.verify_package_index(packages)
    out = fresh_output(out, overwrite, [packages, *(m.root for m in machines.values())])
    left = {}

    def one(row):
        m = machines.get(row['id'])
        if row['kind'] == 'extension':
            return row['id'], {}, 'an extension'
        if m is None:
            return row['id'], {}, 'its release is not at hand'
        if only is not None and row['id'] not in only:
            return row['id'], list_fields(m), None
        try:
            fields = write(out, m, preview_cxx)
            if row.get('grayscale') and 'preview' in fields:
                with tempfile.TemporaryDirectory(prefix='opxy-grayscale-preview-') as work:
                    grey = native.grayscale_machine(m, Path(work).resolve() / m.id)
                    fields['grayscale'] = dict(row['grayscale'], preview=write_grayscale(out, grey, preview_cxx))
        except (ValueError, OSError, subprocess.SubprocessError) as error:  # its module fails to build: listed without
            discard(out, row['id'])
            return row['id'], list_fields(m), str(error)
        return row['id'], fields, None if 'preview' in fields else why_none(m)

    with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        results = {pid: (fields, reason) for pid, fields, reason in pool.map(one, index['packages'])}
    rows = []
    for row in index['packages']:
        shutil.copyfile(packages / row['file'], out / row['file'])
        fields, reason = results[row['id']]
        row = {key: value for key, value in row.items() if key not in ('controls', 'icon', 'preview')}
        if row.get('grayscale'):
            shutil.copyfile(packages / row['grayscale']['file'], out / row['grayscale']['file'])
            row['grayscale'] = {key: value for key, value in row['grayscale'].items() if key != 'preview'}
        rows.append({**row, **fields})
        if reason is not None and (only is None or row['id'] in only):
            left[row['id']] = reason
    index = dict(index, packages=rows)
    save_json(out / 'index.json', index)
    verifier.verify_package_index(out)
    return index, left
