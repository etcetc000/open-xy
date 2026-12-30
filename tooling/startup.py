"""Generate a target's startup and catalog glue for the services it links."""
from pathlib import Path

from .definitions import ROOT
from .formats import require
from .stock_tables import ENGINE_SENTINEL

TEMPLATE = 'sdk/platform/opxy-1.2.1/runtime/startup.cpp.in'


# Every call into the step-lock handles (LockHandles.cpp, the drum_locks service) from
# units every build links: result, name, parameters and the body without the service.
# The companion's open-xy.locks (size, write, begin, byte, loaded); a padMix kit's or a
# Shift-row synth's held step, which its Shift row edits and shows (held_value, held_set); and the GUI frame,
# which expires a step note's handle that no note start took (frame). Without the
# service each answers 0 or does nothing, as the browser builder's fallback kit_absent does.
LOCK_CALLS = (('u32', 'size', ('void*', 'u32'), 'return 0;'),
              ('void', 'write', ('void*',), ''),
              ('void', 'begin', (), ''),
              ('void', 'byte', ('u32',), ''),
              ('void', 'loaded', ('void*', 'u32'), ''),
              ('u32', 'held_value', ('u32', 'u32', 'u32', 'i32*'), 'return 0;'),
              ('u32', 'held_set', ('u32', 'u32', 'u32', 'u32', 'i32'), 'return 0;'),
              ('void', 'frame', (), ''))


# Every call into players' project state (PlayerProject.cpp, the player_project service) from
# units every build links: the companion's open-xy.players (size, write, begin, entry, id,
# state, byte, end, loaded) and the player_lifecycle service's publication and builds (publish,
# restore). startup.cpp calls the service's entry points in every build, so it is the same
# object whether or not a machine declares projectState; a selection without the service
# resolves them to kit_absent at link time (native.py service_fallbacks), which answers 0.
PLAYER_CALLS = (('u32', 'size', (), 'return 0;'),
                ('void', 'write', ('void*',), ''),
                ('void', 'begin', (), ''),
                ('void', 'entry', ('u32',), ''),
                ('void', 'id', ('const char*', 'u32'), ''),
                ('void', 'state', (), ''),
                ('void', 'byte', ('u32',), ''),
                ('void', 'end', ('u32',), ''),
                ('void', 'loaded', ('void*', 'u32'), ''),
                ('void', 'publish', ('u32',), ''),
                ('void', 'restore', ('u32', 'u32', 'void*'), ''),
                # The tracks' kept copies of other players (room, part, kept, words, install).
                ('u32', 'room', ('u32',), 'return 0;'),
                ('void', 'part', ('u32',), ''),
                ('void', 'kept', ('u32', 'const char*', 'u32'), ''),
                ('void', 'words', (), ''),
                ('void', 'install', (), ''))


def calls(table, wrapper, service, linked):
    """startup.cpp's wrappers `wrapper`<name> of a service's calls `service`<name>: each calls the
    service's when the build links it (`linked`), else answers what the table gives."""
    declarations, text = [], ''
    for result, name, types, empty in table:
        arguments = ', '.join(f'a{i}' for i in range(len(types)))
        declarations.append(f'{result} {wrapper}{name}({", ".join(types)}) __asm__("{wrapper}{name}");')
        if linked:
            declarations.append(f'{result} {service}{name}({", ".join(types)}) __asm__("{service}{name}");')
            parameters = ', '.join(f'{t} a{i}' for i, t in enumerate(types))
            body = ' ' + ('return ' if result != 'void' else '') + f'{service}{name}({arguments}); '
        else:
            parameters, body = ', '.join(types), f' {empty} ' if empty else ''
        text += f'\n{result} {wrapper}{name}({parameters}) {{{body}}}'
    return declarations, text


def render(control=False, aux=False, locks=False, drumline=False, extensions=False, monitor=False, aux_menu=False, checkpoint=False,
           loadable=False, l2=False, stock_voices=False):
    """The startup and catalog glue (startup.cpp.in), which registers the selected machines
    from their records (MachineRecord.hpp) at run time: only the services a build links
    shape it, never its machines.
    control: the build links the control service. Without it, the companion's
    calls into the service do nothing.
    aux: the build links the aux service (aux tracks), which starts after it.
    locks: the build links the step-lock handles (LockHandles.cpp, the drum_locks
    service). Without them, the companion's open-xy.locks calls do nothing.
    drumline: the collection links the drumline service (a drumline_page extension,
    stock Drumline's second page). The shared hooks reach it through
    sdk_drumline_get, defined here: without the service it answers null; with it,
    the service's sdk_drumline_service, which the browser builder resolves to
    kit_absent (null) when the selection leaves the extension out.
    extensions: the build links the extension runtime, which takes the built-in
    extensions first, so hooks can read what they supply (ExtensionParts).
    l2: prepare spare banks on both boards before registration. A kit with the loader off uses kit_absent.
    loadable: the build has run-time loadable synths (loadable.cpp.in). The menu, the
    owned-page check and the preset check then also ask its slots; the step-lock calls
    every build links also reach its loader, "loaded" with each deserialized project and
    "frame" once a GUI frame; the initializers record their runs in its log and the audio
    role's registers its slots after the built-in engines."""
    declarations, screens = [], []
    kept = 'u32 sdk_project_kept(void*) { return 0; }'
    load = []
    if l2:
        declarations.append('void sdk_l2_startup() __asm__("sdk_l2_startup");')
    if checkpoint:
        declarations.append('void sdk_checkpoint_discard() __asm__("sdk_checkpoint_discard");')
        load.append('sdk_checkpoint_discard();')
    if control:
        declarations += ['u32 sdk_control_kept_write(void*) __asm__("sdk_control_kept_write");',
                         'void sdk_control_kept_load(const char*) __asm__("sdk_control_kept_load");']
        kept = 'u32 sdk_project_kept(void* file) { return sdk_control_kept_write(file); }'
        load.append('sdk_control_kept_load(path);')
    kept += '\nvoid sdk_project_loaded(const char*' + (' path' if control else '') + ') {'
    kept += (' ' + ' '.join(load) + ' ' if load else '') + '}'
    loader = {'loaded': 'sdk_loader_project(a0);', 'frame': 'sdk_loader_frame();'} if loadable else {}
    if loadable:
        declarations += ['void sdk_loader_project(void*) __asm__("sdk_loader_project");',
                         'void sdk_loader_frame() __asm__("sdk_loader_frame");',
                         'void sdk_loader_event(u32) __asm__("sdk_loader_event");',
                         'int sdk_loader_catalog(const void*, u32) __asm__("sdk_loader_catalog");',
                         'int sdk_loader_owned(u32) __asm__("sdk_loader_owned");',
                         'u32 sdk_loader_sample_screen(u32) __asm__("sdk_loader_sample_screen");',
                         'int sdk_loader_installed(const void*) __asm__("sdk_loader_installed");',
                         'int sdk_loader_waiting(u32) __asm__("sdk_loader_waiting");']
    for result, name, types, empty in LOCK_CALLS:
        arguments = ', '.join(f'a{i}' for i in range(len(types)))
        if locks:
            declarations.append(f'{result} sdk_step_locks_{name}({", ".join(types)}) __asm__("sdk_step_locks_{name}");')
            parameters = ', '.join(f'{t} a{i}' for i, t in enumerate(types))
            body = ' ' + ('return ' if result != 'void' else '') + f'sdk_step_locks_{name}({arguments}); '
        else:
            parameters, body = ', '.join(types), f' {empty} ' if empty else ''
        if name in loader:
            parameters = ', '.join(f'{t} a{i}' for i, t in enumerate(types))
            body = f' {loader[name]}{body or " "}'
        kept += f'\n{result} sdk_project_locks_{name}({parameters}) {{{body}}}'
    # Always the service's: a declared opt-in, stubbed at link time (PLAYER_CALLS).
    player_declarations, player_calls = calls(PLAYER_CALLS, 'sdk_project_players_', 'sdk_player_project_', True)
    declarations += player_declarations
    kept += player_calls
    if aux:
        require(control, 'The aux service needs the control service')
        declarations.append('void sdk_aux_startup() __asm__("sdk_aux_startup");')
        screens.append('    sdk_aux_startup();')
    menu_fallbacks = []
    if aux_menu and not aux:
        menu_fallbacks.append('extern "C" void sdk_aux_machine_menu() __asm__("sdk_aux_machine_menu");\nvoid sdk_aux_machine_menu() {}\nextern "C" u32 sdk_aux_machine_turn(u32,u32,u32) __asm__("sdk_aux_machine_turn");\nu32 sdk_aux_machine_turn(u32,u32,u32) { return 0; }')
    if aux_menu and not extensions:
        menu_fallbacks.append('extern "C" bool sdk_input_monitor_menu() __asm__("sdk_input_monitor_menu");\nbool sdk_input_monitor_menu() { return false; }\nextern "C" bool sdk_input_monitor_turn(u32,const i32*) __asm__("sdk_input_monitor_turn");\nbool sdk_input_monitor_turn(u32,const i32*) { return false; }')
    if monitor:
        declarations.append('void sdk_input_monitor_startup() __asm__("sdk_input_monitor_startup");')
        screens.append('    sdk_input_monitor_startup();')
    if menu_fallbacks:
        kept += '\n' + '\n'.join(menu_fallbacks)
    if extensions:
        declarations.append('u32 sdk_extensions_built_in() __asm__("sdk_extensions_built_in");')
    declarations.append('const void* sdk_drumline_get() __asm__("sdk_drumline_get");')
    if drumline:
        declarations.append('const void* sdk_drumline_service() __asm__("sdk_drumline_service");')
        declarations.append('const void* sdk_drumline_get() { return sdk_drumline_service(); }')
    else:
        declarations.append('const void* sdk_drumline_get() { return nullptr; }')
    if stock_voices:
        declarations += ['void sdk_stock_voice_startup() __asm__("sdk_stock_voice_startup");',
                         'int sdk_stock_voice_page_owned(u32) __asm__("sdk_stock_voice_page_owned");']
        screens.append('    sdk_stock_voice_startup();')
    # The runtime's hooks (loadable.cpp.in), each a line before the template's own, or nothing.
    hooks = dict(LOADER_SYNTH='    if (stock_gui_role()) sdk_loader_event(2);\n',
                 LOADER_ENGINES='    sdk_loader_event(1);\n',
                 LOADER_SCREEN='    sdk_loader_event(3);\n',
                 LOADER_CATALOG='    if (const int loaded = sdk_loader_catalog(name, id))\n'
                                '        return loaded > 0 ? stock_catalog_insert(catalog, name, id) : 0;\n',
                 LOADER_OWNED='    if (sdk_loader_owned(page)) return 1;\n',
                 LOADER_SAMPLE='    if (const u32 own = sdk_loader_sample_screen(engine)) return own;\n',
                 LOADER_INSTALLED='    if (sdk_loader_installed(name)) return 1;\n',
                 LOADER_WAITING='    if (const int waits = sdk_loader_waiting(engine)) return waits;\n')
    values = dict(DECLARATIONS='\n'.join(declarations), AUX_STARTUP='\n'.join(screens),
                  EXTENSIONS=('    sdk_l2_startup();\n' if l2 else '') +
                             ('    sdk_extensions_built_in();\n' if extensions else ''),
                  ENGINE_SENTINEL=str(ENGINE_SENTINEL), PROJECT_KEPT=kept,
                  **{key: text if loadable else '' for key, text in hooks.items()})
    if stock_voices:
        values['LOADER_OWNED'] += '    if (const int m2 = sdk_stock_voice_page_owned(page)) return m2 == 1;\n'
    source = (ROOT / TEMPLATE).read_text(encoding='utf-8')
    for key, text in values.items():
        require(source.count('@' + key + '@') == 1, 'Startup template placeholder missing')
        source = source.replace('@' + key + '@', text)
    require('@' not in source, 'Unexpanded startup template')
    return source


def generate(directory, control=False, aux=False, locks=False, drumline=False, extensions=False, monitor=False, aux_menu=False, checkpoint=False,
             loadable=False, l2=False, stock_voices=False):
    destination = Path(directory) / 'startup.cpp'
    destination.write_text(render(control, aux, locks, drumline, extensions, monitor, aux_menu, checkpoint, loadable, l2, stock_voices),
                           encoding='utf-8', newline='\n')
    return destination
