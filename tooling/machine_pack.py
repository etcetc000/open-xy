"""Custom machines for local catalog import, without stock content or firmware."""
import base64
import json
from pathlib import Path

from . import sealed_pack
from .formats import require, sha
from .sealed_pack import archive


MAX_PACK_BYTES = 64 * 1024 * 1024
FORMAT = 'opxy-machine-pack/2'
# Features a native build supports but a site cannot import from a pack yet (builder/core.mjs
# PACK_FEATURES), each with why: refused at export, not by the site's generic message.
UNSUPPORTED = {'romFloat': 'site kits do not carry the boot ROM entries and addresses for pack '
                           'machines yet (docs/api.md#rom-float)'}


def refuse_unsupported(machines):
    """Refuses a pack machine (a kit entry, with its `id` and `features`) that uses a feature
    the builder cannot import from a pack, naming the feature."""
    for m in machines:
        for feature in m.get('features') or ():
            require(feature not in UNSUPPORTED,
                    f"{m.get('id')} declares {feature}, which a machine pack cannot carry yet: {UNSUPPORTED.get(feature)}")


def write(kit, output, notices=None, seal=None):
    """Called only after the kit's native/browser verification completes.

    A pack carries only its custom machines (the kit's personal ones, of any kind) and
    their own objects, records included: no shared object depends on which machines a
    build holds (tooling/records.py), so the pack extends any site kit of the same release
    and SDK revision whatever its catalog holds, as long as the site's SDK objects were
    built with every service, define and header-tied unit the pack's machines use, or its
    kit carries them built so (builder/core.mjs importMachinePack, variant_build).
    `notices` are the custom machines' own (the site's kit already holds the rest);
    by default the kit's. With `seal` (tooling.sealed_pack.seal's keywords: unlock, label, title,
    author), the pack is written only sealed, as sealed-machines.zip.
    """
    machines = [m for m in kit['machines'] if m['origin'] == 'personal']
    require(machines, 'A machine pack needs at least one custom machine')
    # The kinds the builder imports (builder/core.mjs PACK_CONTROLS).
    for m in machines:
        require(m.get('kind') in ('synth', 'drum', 'sample', 'effect', 'player'),
                f"{m.get('id')} is a {m.get('kind')} machine, which a machine pack cannot carry")
    refuse_unsupported(machines)
    owners = {m['id'] for m in machines}
    # Every kind a native build makes. `build` is what shaped the objects (native.shared_build):
    # the site links them in a build its kit's variants make (core.mjs importMachinePack, variantKit).
    pack = dict(format=FORMAT, version=kit['version'], sdk=kit['sdk'],
                profileSha256=sha(base64.b64decode(kit['profileSource'], validate=True)),
                definitions=kit['definitions'], fixed=kit['fixed'], build=kit['build'], machines=machines,
                objects=[o for o in kit['objects'] if o['owner'] in owners],
                notices=kit['notices'] if notices is None else notices)
    # A heap voice synth's units for the experimental 4 MiB layout (browser_kit.layout_objects), which
    # the site links in place of its standard ones with that layout (core.mjs memoryKit).
    moved = [o for o in kit.get('layoutObjects', {}).get('expanded', []) if o['owner'] in owners]
    if moved:
        pack['layoutObjects'] = dict(expanded=moved)
    data = json.dumps(pack, separators=(',', ':'), ensure_ascii=True).encode('utf-8')
    require(len(data) + 124 <= MAX_PACK_BYTES, 'Machine pack exceeds 64 MiB')
    # One stored entry: bounded parsing in the browser, no archive extraction.
    data = archive('machines.json', data)
    if seal is not None:
        data = sealed_pack.seal(data, **seal)
    path = Path(output) / (sealed_pack.FILE_NAME if seal is not None else 'machines.zip')
    with open(path, 'xb') as out:
        out.write(data)
    return path


def variant_build(site, carried, machines):
    """What a site's SDK objects must have been built with for pack machines, as the builder decides
    it (builder/core.mjs variantBuild): a native build of the site's collection with those machines
    compiles them so (native.shared_build). `site` is its kit's build record, `carried` what the
    site's variants can add (native.carried_variants) and `machines` each pack machine's services,
    defines and header-tied units. A machine may add only what the site has or carries; its own
    objects are the same in any build (native.own_unit_defines). {'target': the site's build with
    all they add (the site's own when they add nothing)} or {'refused': [machine index, 'service' |
    'define' | 'header', what]}."""
    from .native import DEFINE_ORDER, SHARED_HEADERS
    services, defines, headers = set(site['services']), set(site['defines']), set(site['headers'])
    for index, m in enumerate(machines):
        for what, needed, key in (('service', m['services'], 'services'), ('define', m['defines'], 'defines'),
                                  ('header', m['headers'], 'headers')):
            missing = [x for x in needed if x not in site[key] and x not in carried[key]]
            if missing:
                return dict(refused=[index, what, missing[0]])
        services.update(m['services'])
        defines.update(m['defines'])
        headers.update(m['headers'])
    if (len(services) == len(set(site['services'])) and len(defines) == len(set(site['defines'])) and
            len(headers) == len(set(site['headers']))):
        return dict(target=site)
    return dict(target=dict(services=sorted(services), defines=[d for d in DEFINE_ORDER if d in defines],
                            headers=[h for h in SHARED_HEADERS if h in headers]))
