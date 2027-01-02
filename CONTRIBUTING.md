# Contributing

## Branch workflow

Start SDK and builder changes from the latest `staging`, the default development
branch, and open your pull request with **`staging` as its base branch**:

```sh
git fetch origin
git switch -c my-change origin/staging
```

When contributing from a fork, use `upstream/staging` after fetching the Open-XY
repository as `upstream`. Target `etcetc000/open-xy:staging` in the pull request.
Merged work is tested at beta.open-xy.com. Maintainers promote reviewed work
with a `staging` → `main` release pull request; `main` is reserved for releases
and [catalog submissions](docs/catalog.md#submit-a-machine), which maintainers
merge from `main` into `staging`. CI rejects other pull requests aimed directly at `main`.
See [Cloudflare deployment](docs/builder.md#cloudflare-deployment).

## Where changes belong

Read [the architecture guide](docs/architecture.md) and [coding conventions](docs/style.md).
New machines use the [v2 templates](docs/first-machine.md). For an existing
machine, keep the saved layout and use the [migration guide](docs/migration/v1-to-v2.md).
If a machine needs a service the SDK lacks, try a protected
[local platform extension](docs/extensions.md#local-platform-extensions) and
[request the API](.github/ISSUE_TEMPLATE/sdk-request.yml) with a minimal reproduction.
Keep the platform change in its own SDK review.

Document public and internal declarations with their units, lifetime and
callback restrictions. Both reference builds must pass with Doxygen 1.18.0.

```sh
python sdk.py docs --strict
python sdk.py docs --strict --internal
```

Start with [Your first machine](docs/first-machine.md), then the
[engine API](docs/api.md) and the [core machines](https://github.com/etcetc000/open-xy-core-machines). Keep changes
in the layer that owns the behavior:

| Change | Location |
| --- | --- |
| A new machine | Its own repository, created with `sdk.py new --repository`; learn from the core machines |
| Oscillator, controls, artwork, presets or lookup tables | The machine's folder |
| Sound tests | The machine's `tests/`, run by `sdk.py test` |
| A hand-written Blackfin routine for a hot loop | The machine's `native/`, beside its C reference ([native routines](docs/api.md#native-routines)) |
| Controller behavior, capture history and extension gestures | The extension's own repository; see [extensions](docs/extensions.md) |
| Callback contract, adapter, build, preview or packaging | SDK |
| Firmware address map, shared memory reservation or compiler profile | Shared platform integration |

A machine folder holds C++ source, `definition.json` (controls, the same
schema for every kind), `machine.json`, artwork and `tests/`. It never holds
build scripts; a new machine is not a reason to add code to `tooling/`. A new
callback contract or native identity still needs SDK work. New machines live
in their own repositories and reach the builder through the [catalog](docs/catalog.md)
([submitting a machine](docs/catalog.md#submit-a-machine)).
This repository holds no machines; Open-XY's own are in the
[core machines](https://github.com/etcetc000/open-xy-core-machines), published the same way.

Firmware facts are declared once. Table sizes, sentinels and relocated
addresses come from [`tooling/stock_tables.py`](tooling/stock_tables.py):
Python imports them, native templates receive them as `@NAME@` values and the
builder reads them from the profile, which `check_profile` holds to the same
declarations. Where a value must stay literal (the hash-pinned linker script, an
untemplated platform source), `tests/test_stock_tables.py` asserts it matches.
A raised limit then changes one declaration, and a copy left behind fails a check.

## Checks

All firmware comes from the user's device. Keep firmware, stock content,
extracted firmware and firmware-containing build outputs **outside every
checkout**, including ignored `local/`. The one exception is the stock
instrument catalog,
[`profiles/opxy-1.2.1/content/op1_factory.json`](profiles/opxy-1.2.1/content/op1_factory.json),
which every build extends and builds read by default. The docs use
`%LOCALAPPDATA%/OPXY-SDK/private/` (Windows),
`~/Library/Application Support/OPXY-SDK/private/` (macOS) or
`~/.local/share/OPXY-SDK/private/` (Linux); pass those external
paths to build commands. `local/` is only for non-firmware development
artifacts. Do not force-add private inputs or generated firmware packages.

`python tools/check_private_files.py --staged` checks the actual index before
a commit. `--history --all-objects` audits all available refs, reflogs and
unreachable objects. CI also checks the current tree and fetched history.
These checks reject private paths and firmware/archive/executable signatures
even when a file has been renamed. They are additional protection, not
permission to put private files in the checkout.

```sh
python sdk.py check
```

The Python checks run whole test modules in parallel, one process per CPU up
to four (`--jobs` sets another number);
`--jobs 1` runs them in a single process, as plain `unittest` does. In a
container with a CPU quota, pass `--jobs` to match it.

With or without `--fail-fast`, a failing module's report prints once, on
stderr, as soon as the module fails; the summary at the end names it. Every
parallel run records each module's time and outcome in
`local/checks/suite-order.json`, separately for public and native runs, and
the next run starts modules in that order: those that failed last time, then
those not recorded yet, then the rest, longest first. Without that file they
start in name order.

`--fail-fast` stops at the first failing module: no other module starts, the
running ones are ended with every process they started (on Windows, through a
job object, so a program whose parent already exited is ended too), and the
summary lists the modules that finished, failed, were ended unfinished or were
not run. With `--jobs 1`, unittest stops at the first failing test.

New C++ files in the SDK follow the [C++ style](docs/style.md); CI checks them
with `python tools/style_check.py`. `python sdk.py docs` builds the Doxygen
reference of the public headers into `local/docs/public` and lists every
undocumented symbol; `--internal` adds the platform sources.

SDK checks cover declared interfaces, storage, generated bindings and packaging.
Sound correctness is the machine maintainer's responsibility: keep sound tests
in the machine's `tests/`, where `python sdk.py test --machine <folder>` compiles
and runs them with the machine's other checks. Native
changes also require the complete [release verification](docs/build.md#release-verification); its
required checks and private fixtures cannot be skipped.

Work is tracked as issues. Each release has a milestone and a matching
[project board](https://github.com/etcetc000/open-xy/projects) named after its
version; maintainers assign new issues to both. Pick an open issue or open one
before larger work, and write `Closes #<issue>` in the pull request. A release merges `staging`, or a `release/<version>` branch cut from it when staging carries later work, into `main`,
is tagged `v<milestone>` with generated release notes, and closes its milestone.
Before it merges, the [catalog canary](docs/catalog.md#catalog-canary) passes on
the commit it ships, and each encrypted bundle's owner reports theirs.

Assign the next available SDK and drawing ABI versions at merge. When
rebasing, update the version gates and [changelog](CHANGELOG.md) together.
Append fields at the previous ABI size and append corresponding arguments
to `PreviewDisplay.tick` in `sdk/browser/display.mjs`. Keep the machine's
typed views independent of the transport layout.

SDK 2.0 follows [Semantic Versioning](https://semver.org) for the machine
contract: a minor version adds API and only appends to ABI structures, a patch
fixes behavior without changing the contract, and only a major version may
break machines. What a machine may use is named by capabilities, each
documented, rather than by a minor number. Once 2.0 reaches beta, SDK 1.x takes
fixes only: new features land in 2.x. Three months after 2.0's release, new and
updated catalog submissions target 2.x; six months after it, SDK 1.x support
is removed, and the maintainers migrate any published machine still on 1.x
before then.

In a PR, explain the behavior, how to try it, compatibility changes and checks
run. For a device observation, include the exact image/asset hashes and what you
actually exercised. Build success is not a hardware timing measurement. New or changed catalog
submissions require the revision-bound [hardware CPU readout](docs/profiling.md),
including both average and worst observed block CPU. Run `sdk.py profile report`
and add its complete `cpu` record to the catalog entry before calling it ready
for submission. Host estimates and an average alone do not satisfy this check.

## Documentation

Document interfaces, invariants and commands once, at their owning layer. Link
to source examples instead of narrating each implementation. Keep research
chronology, abandoned approaches, generated reports and empty qualification
forms out of the public SDK. Git history retains implementation history.

## Choosing an integration point

Use the public SDK for hardware knowledge or a facility needed by two or more
machines. Keep a family-specific implementation in a machine module. Use a
reviewed [hook point](docs/extensions.md#named-hook-points) for firmware integration.
Prototype an unavailable service locally. Keep any feature without a confirmed
public or registered private user experimental until it has a user and a review.
In an SDK pull request, describe the operation another machine could reuse.
Give an example or a small test of that operation. Keep the sound, gestures
and preset choices in the machine. If reuse is uncertain, explain the
constraint and keep the prototype local. A second machine is optional.

Review [the protected inputs](sdk/protected.json) with every validation change.
Only the unmodified SDK may verify firmware.
