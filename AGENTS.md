# Open-XY contributor instructions

## Choose the repository

- **Machine**
  Start a separate repository with
  `python sdk.py new --repository --id myvoice --name "My Voice" --out ../myvoice`.
  See [first machine](docs/first-machine.md), [UX](docs/ux.md) and the
  [core machines](https://github.com/etcetc000/open-xy-core-machines).
  Keep code, definitions, sound tests and artwork in that repository.
- **Firmware-wide controller or sequencer behavior**
  Use an [extension](docs/extensions.md)
  in its own repository. Reuse an event before requesting another. See Capture
  in the core repository. Use a [controller machine](docs/machines/track-control.md) for an Aux track assignment.
- **Catalog**
  Submit only the applicable catalog entry to `main`, or to
  `staging` if it depends on unreleased SDK work. Follow the [submission
  workflow](docs/catalog.md#submit-a-machine).
- **SDK, docs or builder**
  Start from and target `staging`, except for
  an explicitly stacked change. Read [README](README.md) and
  [CONTRIBUTING](CONTRIBUTING.md). Keep tooling and root tests focused on
  shared contracts. For native work read [the ABI](docs/abi-1.2.1.md)
  and [build guide](docs/build.md).

## Work within the SDK

Read the [architecture](docs/architecture.md), [style](docs/style.md) and
[glossary](docs/glossary.md). Search `sdk/include/opxy` and the
[API reference](https://open-xy.com/docs/api/) before writing helpers.
Build it locally with `python sdk.py docs --strict`.

- Machines use public headers only. Keep implementation headers, platform
  namespaces, extension APIs and firmware addresses out of machine code.
  Platform conditionals, assembly and OS dependencies belong in the platform
  layer. Reviewed machine [native routines](docs/api.md#native-routines)
  have a matching C reference.
- Keep a family-specific implementation in a machine module. Propose a shared
  API for hardware facts or multiple users. For firmware integration use a
  [named hook](docs/extensions.md#named-hook-points). A [local prototype](docs/extensions.md#local-platform-extensions)
  can exercise a missing service before adoption. Unconfirmed features stay
  experimental. Review [protected inputs](sdk/protected.json) with every
  validation change. Only the unmodified SDK verifies firmware.
- Record hardware discoveries in the active profile with confidence and
  provenance. Regenerate the [hardware reference](docs/hardware/README.md).
  Put reusable code in the corresponding text, music, math, DSP, parameters,
  hardware or UI module. Keep files focused and split before about 600 lines.
- Keep labels, units, ranges, choices, defaults and layout in `definition.json`.
  Use generated `parameters.hpp`, typed tracks, track words, divisions and
  normalized values. Preserve stable layouts and meanings within a major
  version. Add, deprecate, then remove at a major boundary.
- Write freestanding C++17 without exceptions, RTTI, OS or standard library
  dependencies, threads, allocation or dynamic static initialization. Audio
  callbacks never block, log, perform I/O, register engines or call graphics.
  Document new interfaces and internal helpers with Doxygen, including units,
  bounds, errors and callback restrictions.

## Verify changes

- Add regression tests. Use `require()` for validation under optimized Python.
  Run `python sdk.py check` on every change. For native changes build locally and follow
  [release verification](docs/build.md#release-verification) with all required fixtures.
- Test a machine or extension with `sdk.py test --machine <folder>` or
  `--extension <folder>`. Offer audition where supported. Maintain `QA.md`
  and recommend a complete device pass on the revision to be submitted.
- Catalog submissions need revision-bound [hardware profiling](docs/profiling.md).
  Run `sdk.py profile report` and copy its complete `cpu` record. Report
  `block_percent` and `peak_percent` separately. Explain any synth workload
  above the recommended 3.5% for either metric. A clipped peak requires a new
  measurement. Host checks establish neither device timing nor recovery.
- Device operations require explicit user instructions. Transfer files using
  `python sdk.py device push <folder>` for backups, readback and rollback.
  Fix transfer problems in `tooling/device.py`.
- Maintain exact stock and tool authentication, allowed edits, entry and loader
  records, protected ranges, reserved memory, occupied-ID guards and complete
  reconstruction. Never change expected hashes to admit a failed build.
- Keep tools and non-firmware outputs in ignored `local/`. Use fresh outputs
  and the allowlisted preview server. Keep device firmware, extracted files,
  stock artwork, user data and firmware packages outside every checkout,
  including ignored directories. Only the authenticated development catalog
  at `profiles/opxy-1.2.1/content/op1_factory.json` belongs here. See
  [private storage](CONTRIBUTING.md#checks). Never bypass commit or push guards.
- Document current behavior once at the owning layer. Record version history
  in the changelog. User instructions take precedence over this file.
