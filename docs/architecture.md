# Where SDK changes belong

A machine calls the public SDK. A generated adapter connects that contract to
the browser, host or firmware implementation. The same machine can therefore
run in a workbench without importing firmware headers.

| Layer | Owners and responsibilities |
| --- | --- |
| Machine repository | Sound, state, presets, artwork, `definition.json`, `machine.json`, tests and family modules |
| Public SDK | [C++ headers](https://github.com/etcetc000/open-xy/tree/staging/sdk/include/opxy), [reference](https://open-xy.com/docs/api/), [control schema](parameters.md), [starter templates](https://github.com/etcetc000/open-xy/tree/staging/sdk/templates) and host test helpers |
| Platform | [Adapters](../tooling/adapters/README.md), [firmware services](https://github.com/etcetc000/open-xy/tree/staging/sdk/platform), [browser transports](https://github.com/etcetc000/open-xy/tree/staging/sdk/browser), [host implementations](https://github.com/etcetc000/open-xy/tree/staging/sdk/host), [firmware profiles](https://github.com/etcetc000/open-xy/tree/staging/profiles) and [linker](https://github.com/etcetc000/open-xy/tree/staging/linker) |

## Find a module

| Need | Start here |
| --- | --- |
| Fixed storage, optional results, spans | [core](../sdk/include/opxy/core/README.md) |
| Tracks, key IDs, sample timing | [Hardware tables and provenance](hardware/README.md) |
| Units, choices, stable slots and captions | [Parameters](parameters.md) |
| Voice, kit, player, sample, effect or track callbacks | [Machine guides](api.md) |
| Strings, numbers, notes and time divisions | `opxy/text`, `opxy/music`, `opxy/time` |
| Fixed-point arithmetic, tables, filters | `opxy/math` and `opxy/dsp` |
| Retained graphics and UI state | [Display](display.md) and `opxy/ui` |
| Playback, saving and restoration | [Player lifecycle](player-lifecycle.md) and [project companions](projects.md) |
| Host doubles and recorded frames | `opxy/testing` in host tests |
| Shared controllers | [Extensions](extensions.md), with `opxy/extension` available to extension code |
| Native memory placement and services | [Platform CPU capabilities](cpu-capabilities.md) |

The compiler records include edges in the actual generated translation unit.
A machine can include its own files, generated controls and public headers.
Only the SDK may use its implementation headers, private namespaces or platform
code. A player and its display can share a translation unit. Never make a
standalone compile of the display a prerequisite.

## Proposing a change

1. Search the [glossary](glossary.md), reference and public headers first.
2. Keep one machine's behavior in its repository. Put a family implementation
   shared among related machines in a [machine module](api.md#sharing-a-machine-module).
3. Propose a public API for a hardware fact or a facility shared by independent
   machines. Add hardware evidence to the active profile with confidence and
   provenance. Use a [named hook](extensions.md#named-hook-points) when the
   feature needs a firmware event.
4. If the API is missing, a [local prototype](extensions.md#local-platform-extensions)
   lets the machine author test the idea before the SDK accepts it. Submit the
   smallest reusable change separately using the [SDK request](../.github/ISSUE_TEMPLATE/sdk-request.yml).
   After review, migrate the machine to the published interface and remove
   the prototype before distribution.

Each manifest selects its contract independently. The adapter owns layout
conversion, including construction of the typed display view and player
snapshots. The [migration guide](migration/v1-to-v2.md) covers coexistence
and compatibility checks.
