# Build your own firmware

Compile machine units as freestanding C++17. The native compiler uses the
GNU dialect. The linker includes requested SDK library units once per build.
Use [machine modules](api.md#sharing-a-machine-module) for code shared within
a family. Follow the [one-definition rule](toolchain.md) in every unit.

`sdk.py build` statically links every machine in the collection into exact
stock OS 1.2.1, using the [firmware ABI](abi-1.2.1.md), and checks the result.
It runs on Windows x86_64, Apple-silicon macOS and Linux x86_64. To choose among the curated
machines without building, use the [browser builder](builder.md) instead. A
machine reaches the firmware by joining the collection; read the
[caveats](../README.md) before installing.

Commands use `python`; on macOS it is usually `python3`. Building needs only
Python 3.11+, no virtual environment or packages (copying to the device with `device push` also needs comtypes on Windows or the libusb library on macOS and Linux, see [install](#5-install)); the browser preview in
[your first machine](first-machine.md) has its own prerequisites.

## 1. Install the tools

```sh
python sdk.py toolchain fetch
```

It downloads the pinned [toolchain](toolchain.md) for this computer, checks it
and installs it in `local/toolchain`, which every native command uses when
`--toolchain` and `--compiler` are omitted. To install the matching
[release archive](toolchain.md#release-downloads) from disk, run
`python sdk.py toolchain fetch --archive <zip>`.

If your macOS or Linux compiler predates the arithmetic runtime, move the old
`local/toolchain` directory aside first. On macOS, fetch the updated bundle.
On Linux, use a fresh output directory for the rebuild below.

### On Linux

Linux x86_64 has no download yet; build the pinned tools with Docker instead,
from the checkout (it takes several minutes). The tools then run on any
x86_64 distribution with glibc 2.36 or later, such as Debian 12, Ubuntu 24.04,
Fedora 37 or Arch; Ubuntu 22.04 and musl-based distributions such as Alpine
are too old or incompatible. The `z` mount option lets the container read and
write the checkout on SELinux hosts such as Fedora, and changes nothing elsewhere.

```sh
git init local/blackfin-plus-gnu
git -C local/blackfin-plus-gnu fetch --depth 1 https://github.com/deanm1278/blackfin-plus-gnu e4408a15b9be6cd911283f103a1a3f69e9a6b8c0
git -C local/blackfin-plus-gnu checkout FETCH_HEAD
mkdir local/toolchain-build
docker build -t open-xy-toolchain-linux - < tools/gcc/linux.Dockerfile
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD":/opt/opxy-toolchain/open-xy:ro,z \
  -v "$PWD/local/blackfin-plus-gnu":/opt/opxy-toolchain/fork:z \
  -v "$PWD/local/toolchain-build":/opt/opxy-toolchain/out:z \
  open-xy-toolchain-linux /opt/opxy-toolchain/open-xy/tools/gcc/build-linux.sh \
  /opt/opxy-toolchain/fork /opt/opxy-toolchain/out/blackfin
mv local/toolchain-build/blackfin local/toolchain
```

Native commands then use `local/toolchain` and check every tool against the
`linux-x86_64` pins ([how it is built](toolchain.md#native-tools)).

## 2. Copy the OS from your OP-XY

On an OP-XY running OS 1.2.1, hold COM while switching it on to open te-boot.
It must show "3. dev menu"; if not, enable it with the
[builder's dev menu helper](builder.md#dev-menu). Then:

1. Press track 3 for "3. dev menu"; the next screen is the factory menu.
2. Press track 3 for "3. mtp file transfer (windows)", or track 2 for
   "2. mtp file transfer (mac)", and wait for "mtp mode active". Open the
   device in File Explorer, or in OpenMTP on a Mac (quit Field Kit first).
   On Linux, use track 3 and open the device in your file manager; GNOME
   Files lists it as "OP XY". The file manager needs MTP support (gvfs on
   GNOME or Cinnamon, kio-extras on KDE).
3. Copy the OS into a folder outside every checkout:

```text
stock-1.2.1/
  os.ldr               from /upgrade/firmware/blackfin/bin/os.ldr
```

4. Press track 2 for "2. exit".

If MTP fails to connect or freezes, follow the builder’s
[MTP troubleshooting guide](builder.md#mtp-troubleshooting-on-macos). It offers a fresh OS 1.2.1 setup and separates missing-OS recovery from
a drive format that erases user data.

For example, keep the folder in `%LOCALAPPDATA%/OPXY-SDK/private/` on Windows,
`~/Library/Application Support/OPXY-SDK/private/` on macOS or
`~/.local/share/OPXY-SDK/private/` on Linux. All firmware comes
from your device; the build accepts only the exact stock OS, and an encrypted
`.tfw` is a different format. The stock instrument catalog the build extends,
`op1_factory.json`, is in this repository
([`profiles/opxy-1.2.1/content/op1_factory.json`](../profiles/opxy-1.2.1/content/op1_factory.json)) and is the
default `--stock-content`; pass another folder holding the same file to use
your own copy.

## 3. Add your machine

Start from [your first machine](first-machine.md); `sdk.py new` needs no
preview tools. A machine is a folder that can live anywhere, such as its own
repository. Its `machine.json` names the SDK version it targets (`"sdk": "^2.0"`)
and, for a sample engine, the stock sampler it forks; the build gives its
numbers ([identity](rules.md#identity), [fields](rules.md#registration-boundary)).
Names are saved in presets and never change once published.

Projects save machine numbers, which a build takes from a layout: every package
holds `layout.json`, the numbers its firmware has given out. Pass it to your next
build with `--layout <previous package>/layout.json`, and every machine keeps its
numbers, even after you add or drop others.

Every build command takes the collection:

| Option | Machines built |
| --- | --- |
| `--collection <file>` | The file's `{"path": "<folder>"}` entries, relative to the file. An entry may have `"version": "<text>"`, which projects saved with that mod's data name. `sdk.py catalog fetch` writes one with every [published machine](catalog.md) |
| `--machine <folder>` | The machine in `<folder>`, after the collection's; repeatable |

A build needs at least one machine; the SDK holds none of its own.

All selected machines share 2032 KiB ([memory and limits](rules.md#memory-and-limits));
`compile` shows each machine's share. To make room, list fewer machines in your
own collection file, or pass `--memory expanded` to `compile` or `build`: the
builder's experimental 3.84 MiB option (3920 KiB for machines), which takes 1888 KiB
more from the stock application heap and may be unstable under heavy use
([capacity](builder.md#capacity-and-machine-numbers)). It is off by default, and a
build without it is unchanged. The package's `manifest.json` and `layout.json`
record it as the builder does, so a later build with that `--layout` keeps it
unless `--memory standard` says otherwise; its OS equals the builder's for the
same selection, heap voices included (they go to module memory with this option,
[heap voices](rules.md#memory-and-limits)), and `sdk.py profile benchmark` takes its
profiling packages.

`--memory full` is a second experimental option, for OS 1.2.1 only, and replaces
`expanded` rather than adding to it. It moves the stock OS to low memory, so the module and
one heap for samples, the OS and the C library share about 220 MiB on each processor. The
module takes what it needs and the heap gets the rest
([full memory](abi-1.2.1.md#full-memory)). It is off by default too, except in a base with the
[startup loader](loadable.md), which takes `full` or `standard`; `layout.json` keeps it the same way, and `verification.json` lists the heap's address and size (`pool_base`,
`pool_bytes`).

`python sdk.py compile --machine <folder> --out <out>` then builds the module
alone, without stock files, and prints each machine's memory use: a quick check
before the full build. Like build outputs, keep `<out>` outside the checkout.
The SDK builds a machine whose `sdk` has its major version and an equal or
older minor version.

## 4. Build

```sh
python sdk.py build --machine <folder> --stock-os <stock-1.2.1>/os.ldr --out <builds>/mine-001
```

The package records its collection, so verifying or exporting it needs no
collection options.

SDK `build` and `compile` keep stock per-voice diagnostic profiling enabled by
default. Pass `--profiling off` to bypass its oscillator, filter and whole-voice
timing bookkeeping, matching firmware generated by the website. Use
`--profiling on` (the default) for development and hardware profiling. The
package records this choice; `verify` rebuilds the same mode.
To collect the measurements, follow [hardware CPU profiling](profiling.md).

This flag leaves the OS clocks, deadline checks, coarse timing counters and
diagnostic transport intact. It does not include private experimental probes.

Use a new `--out` folder for every build, also outside the checkout; a failed
build leaves none behind. The build fails on any check below; on success it
prints its results as JSON, then the files to install from `<out>/candidate/`.

## 5. Install

### With XY Forever

On an OP-XY that runs [XY Forever](https://github.com/trappar/xy-forever), use its `xyf` command, which copies the
build and starts it:

```sh
python -m pip install xy-forever
xyf stock-os
xyf dev ../builds/mine-001
```

`xyf stock-os` copies the stock OS from your OP-XY; `xyf dev` checks builds against it, so run it once first.
`xyf dev` starts the build once, and the next normal start goes back to the OS that was set to start. `--persist` makes the
build the one that starts. [Its guide](https://github.com/trappar/xy-forever/blob/main/clients/python/README.md) has the rest.

Do not use te-boot's "5. write os to boot partition" there: XY Forever is what the boot partition holds, so writing a
build replaces it, and it has to be installed again. `device push` alone only copies files and installs no OS.

### Without XY Forever

| File under `candidate/` | Device path |
| --- | --- |
| `os.ldr` | `/os.ldr` |
| `content/op1_factory.json` | `/content/op1_factory.json` |
| `content/display/<machine>.svg`, one per synth | `/content/display/<machine>.svg` |
| `content/presets/<machine>/`, one per instrument (not effect): an init preset and the machine's [own](rules.md#presets) | `/content/presets/<machine>/` |
| `content/samples/<machine>/`, for a sample engine shipping [its own samples](rules.md#own-samples) | `/content/samples/<machine>/` |
| `open-xy/`, in a build with [machine files](loadable.md) | `/open-xy/` |

1. Open file transfer as in step 2 and copy the files to the paths above,
   replacing existing files. Keep the device's other content, and never replace
   one of stock's own files other than `os.ldr` and `content/op1_factory.json`:
   stock looks up elements in its own screens and halts at boot when one is
   missing. The build refuses a machine named after stock content
   ([Registration boundary](rules.md#registration-boundary)), so none of its files
   lands on one of stock's.
   `python sdk.py device push <out>/candidate` does this instead:
   it backs up each file it replaces, reads
   every copied file back and restores the backups if anything fails, keeping
   them and a record under the private folder. It never writes the boot partition.
   Push copies what it is given and does not check names, because it is also how
   a stock file is put back: a package built before the SDK refused stock names
   can still replace a stock file. Restore it from the backup push keeps.
   On Windows it needs `python -m pip install comtypes==1.4.17`. On macOS and Linux it
   speaks MTP over libusb, which needs only the library (`brew install libusb`, or
   `apt install libusb-1.0-0`), the device in "mtp file transfer (mac)" mode and no
   other app holding it (Field Kit, OpenMTP, Android File Transfer, the browser
   builder); on Linux, a udev rule may be needed for access to the USB device.
   To copy without backups or device readback, pass `--no-backup --no-verify`
   together. This replaces every supplied file and records each write, but
   cannot restore earlier files if interrupted.
2. Once copying finishes, switch the OP-XY off, hold COM while switching it on,
   release COM at te-boot and press track 3 for "3. dev menu". Writing the OS
   straight from file transfer can fail, especially once soundpacks are installed.
3. Press track 5 for "5. write os to boot partition", keeping the OP-XY on power.
   When "firmware written ok!" appears, switch it off and on.

The firmware writer reads `/os.ldr`, not the upgrade directory. The browser
builder's packages also add each instrument's presets
(`content/presets/<machine>/`: an init preset and the machine's
[own](rules.md#presets)).
`module.elf` and `module.bin` are development artifacts, not installable
images. Build commands never write to a device; hardware profiling sends
explicit diagnostic commands but does not install firmware. To select machines and
install through the browser builder's guide instead, export a
[personal kit](builder.md#export-a-kit) of your collection.

## On the device

Each of these cost someone a round of installing:

- **Build from the device's layout.** Pass the `layout.json` of the firmware
  the OP-XY is running, which a builder install leaves at the device's root,
  not one from another build. Otherwise machines get other numbers, and
  projects that [don't say which machines they use](projects.md#companions) open the wrong ones.
- **Write the OS from a fresh boot menu** ([not with XY Forever](#with-xy-forever)). A plain restart keeps the old OS,
  and writing straight from file transfer can fail once soundpacks are
  installed. After copying, switch off, hold COM while switching on,
  then press track 3 and track 5, and switch off and on after "firmware written ok!".
- **`producer_factory … not registered` is not proof.** The device's log in
  `/logs` shows it at every boot, even when every machine works. A machine
  missing from the menu is what shows the old OS is still running.
- **Copying never deletes.** Presets made for a machine's old controls stay on
  the device and sound wrong until you delete them. Factory presets of machines
  a build leaves out stay too; the firmware hides them
  ([presets](abi-1.2.1.md#presets)).
- **Effects get a quiet send.** An effect receives a much quieter signal than
  a synth's output ([effects](machines/effect.md#effects)): one tuned on the host blew out
  at a 1 to 2% send on the device. Test effects on the device at low send
  settings.
- **The stock LFO needs voices or a selected track.** It moves a machine that
  plays no voices only while that machine's track is selected
  ([#238](https://github.com/etcetc000/open-xy/issues/238)).

## What a build checks

| Check | Responsibility |
| --- | --- |
| Stock/tool hashes, exact edit intervals, entry/loader preservation, protected ranges | Shared platform/packager |
| Linked memory bounds, relocations, audio-callback recursion and stack depth, and complete output reconstruction | Shared infrastructure; the selected machines share one module limit |
| Callback layout, registration/name ownership, artwork format | SDK adapters and integration checks |
| Audio arithmetic, sound references, animation sequences and port fidelity | Selected engine's checks |

Host checks do not model device scheduling, interrupts, caches, stock graphics
or recovery, and do not guarantee a recoverable device.

## Release verification

Build and verify a published package on the same [release platform](toolchain.md#hosts),
either Windows x86_64 or Apple-silicon macOS. To check an existing package, run

```sh
python sdk.py check --native-package <builds>/mine-001 --stock-os <stock-1.2.1>/os.ldr --stock-content profiles/opxy-1.2.1/content
```

It rebuilds the package independently (`sdk.py verify`) and runs the fixture
tests that need the package and stock files; missing inputs or skipped tests
fail. Qualification uses the pinned Blackfin tools, host fixtures and browser parity tests.
It requires no vendor simulator. The native Python suite has a six-hour limit on macOS
to accommodate repeated browser kit exports. Other steps keep the two-hour limit.
The sample-service fixtures
need a host C++17 compiler (`--host-cxx`, default `g++`) on PATH. A changed
source requires a new package, not a manually changed manifest. Public `check`
ignores inherited fixture variables. A personal build doesn't need this step.

A passing run on a clean checkout records what it ran with in
`local/checks/native-suite.json`, keeping only the latest pass:

- the checked-out tree (`git rev-parse HEAD^{tree}`), not the commit, so a
  merge commit of the same files counts;
- the base tree: the tree of `git merge-base HEAD origin/staging`, as this
  checkout last fetched `origin/staging`. `tests/test_stock_l1_loads.py` and
  `tests/test_hot_code.py` compare what this tree builds with what the base
  builds;
- the SHA-256 of the stock OS and of the stock content's factory catalog;
- a digest of every file under the Blackfin toolchain and under the compiler;
- the `--host-cxx` name.

A pass is reused only when all of these match, except that the base may
differ when the current base is the tree itself: right after a merge, those two
tests compare the tree with itself.

Clean means the checkout is exactly its commit, by the repository's own
`.gitignore` files and nothing local:

- `git status` lists no edits, staged or not, and no untracked files;
- no tracked file is marked skip-worktree or assume-unchanged, and the
  checkout is not sparse;
- no untracked file is hidden only by `.git/info/exclude` or a global
  `core.excludesFile`;
- the only ignored files are under the root `local/`, `node_modules/`,
  `build/` and `dist/` folders, or in `__pycache__/` folders outside
  `extensions/` (an extension's folder is read whole, ignored files too).

A run on any other checkout neither reuses nor records. The record never
vouches for a package: only `tests/test_native_package.py` reads it (a test
in `tests/test_checks.py` keeps it so), and a reused run runs that again on
the package in hand. A kit's own
passing check counts too; any other run of the whole native suite removes the
record, while a reused run leaves it. `sdk.py kit` (and so `sdk.py release`) checks the package
it has just built without `sdk.py verify`: `sdk.py build` already recompiles
every package it writes and compares the result. It runs the whole fixture
suite unless you pass `--reuse-check` and that record matches, in which case it
runs only the package's own tests (`tests/test_native_package.py`).

The record does not cover anything else on the host. Pass `--reuse-check`
only when none of these changed since the check:

- the Python interpreter's version (the suite uses only the standard library);
- Node's version (the suite's Node tests use only `builder/`, not
  `node_modules`);
- the `clang++`, `g++` and `node` found on PATH (only the `--host-cxx` name is
  recorded) and the DLLs the Blackfin tools load from PATH;
- `OPXY_WASM_CXX`, which the checks pass through.

### Rerunning a release after a fix

A release that fails is fixed on a branch, and the fix lands through a GitHub
merge commit. That commit is new, but when the branch was already up to date
with `staging` its tree is the branch's tree, so the branch's passing check
counts for it:

1. Fetch, bring the fix branch up to date with `origin/staging` (merge or
   rebase it in) and push it. Any later change to `staging` before the merge
   changes the merged tree, and the release then runs the whole suite.
2. In the checkout the release runs from (the record is that checkout's own
   `local/checks`), fetch `origin/staging`, check out the fix branch with no
   local edits and run `python sdk.py kit` with the same `--stock-os`,
   `--stock-content`, `--toolchain`, `--compiler` and `--host-cxx` the release
   will use, or `python sdk.py check --native-package <package>` with those
   inputs. It must pass in full. Its base is the `staging` the branch is up to
   date with.
3. Merge the PR into `staging`.
4. Back on `staging`, pulled to the merge, run
   `python sdk.py release --reuse-check` with the same inputs. The pull updates
   `origin/staging`, so the base is the merge itself. If the tree, stock files
   or tools differ, it says so and runs the whole suite.

The branch's check compared its tree with the `staging` it started from; after
the merge the two history-dependent tests would compare the tree with itself,
so the branch's run is the stricter one. A tree reached another way, such as
a fix cherry-picked onto a newer `staging`, has another base and runs the
whole suite.

`--fail-fast` on `sdk.py check`, `sdk.py kit` or `sdk.py release` stops the
Python checks at the first failing test module and ends the modules still
running ([contributing](../CONTRIBUTING.md)). A run it stops fails and records
no pass; a fail-fast run that passes ran every module, and records as usual.
A personal kit runs no release checks and refuses `--fail-fast`.

### Module reuse

`sdk.py check`, `sdk.py kit` and `sdk.py release` skip a test module that
passed earlier with exactly the same inputs
([`tooling/check_cache.py`](../tooling/check_cache.py)). Each module's process
traces what it reads, the folders it lists and whether it starts a program.
A module is reused only when all of these match:

- the context: the checkout's path, public or native run, Python and the
  platform, every Python file in `tests/` (each module's process imports them
  all), the environment (fixture files and folders by their contents), the
  compilers and other programs PATH finds (a compiler driver also by its `-v`
  report and the assembler, linker and runtime library it resolves, so a
  binutils or runtime update behind an unchanged driver counts; a report that
  cannot be read in full turns reuse and recording off for the run);
- the name of every file and folder in the checkout, ignored ones too (a test
  may only ask whether a file exists), outside `.git`, `__pycache__`,
  `local/checks` and `node_modules` (its lock file stands for it);
- the contents of every file and the names in every folder its Python read;
- for a module that starts any program, which no trace can follow: the
  contents of every file in the checkout, ignored ones such as
  `local/toolchain` too, and git's view (HEAD's and the index's files, the base
  tree, git's settings except other branches': every worktree of the
  repository shares those, so a branch made anywhere would otherwise discard
  the run). Only the contents of `docs/` and of the Markdown files
  at the root are left out: no program the tests start reads them
  (`tests/test_check_cache.py` guards this), and a module whose Python reads
  one is keyed on it.

A failure is never recorded, and neither is a module that reaches the network
or the package's own tests (`tests/test_native_package.py`, which always run).
Passes are written only when the suite ends, and only if the context (each
compiler driver asked again), the names, the contents and git's view are still
those it began with: an edit during the run records nothing.
The records live outside the checkout (`%LOCALAPPDATA%/OPXY-SDK/check-cache`,
`~/.cache/opxy-sdk/check-cache`, or `OPXY_CHECK_CACHE`), expire after 21 days
and are capped at four per module and 128 MiB. The suite prints what it reused
and ran; `--report <file>` (`sdk.py kit --check-report`) writes it as JSON, and
`sdk.py release` writes `checks.json` beside the kit.

`--full` (`sdk.py kit --full-check`, `sdk.py release --full-check`) runs every
module and refreshes the records. CI (`CI` set) and `--jobs 1` always run
every module. Changing a file a program-starting module could read, such as
any SDK source or test, reruns every such module: most of the suite's time.

### Kept units

With `OPXY_BUILD_CACHE` naming a folder, every firmware C++ unit a build,
kit or compile compiles is kept there, and a later compile of the same unit
copies it instead (`tooling/object_cache.py`). Its key is everything that
decides the unit's files: the reviewed compiler files by contents (a compiler
that differs from `profiles/toolchains.json` never uses the cache), the
assembler, the driver's arguments but the output path, the hot functions it
renames, GCC's environment variables, and the unit as the preprocessor sees it
(the driver run again with `-E`), which holds every header it includes and
every macro. Kept per unit: the object, its assembly and its stack-usage
file. Each entry is written whole, so a stopped build keeps every unit it
finished. The folder is trimmed as a build ends, at most once an hour: entries unused for 30 days,
then the least recently used beyond 200,000 entries or 4 GiB
(`OPXY_BUILD_CACHE_MAX_DAYS`, `_MAX_ENTRIES`, `_MAX_BYTES`).

A unit's key needs no preprocessor run once it is known: each unit also keeps
its reads, the files its preprocessed text named by contents and the names in
every folder an include of it could be found in (its `-I` folders, its own
folder and each read file's folder; the checkout's outside `.git`, `local` and
`node_modules`). While all of them are unchanged, the recorded key stands, as
ccache's direct mode works; a changed file, or a new file that could shadow an
included one, runs the preprocessor again; a package's verification always runs
it. A unit whose sources changed as the
preprocessor ran records nothing. The same folder keeps per-machine results of
a kit export, each under a key of everything it read: a machine's browser
preview (its module and the contract checks it passed), a grayscale design's
units (by the machine's files, the SDK, the files outside the machine their compiles read in either look and the native objects they must match), each on-chip loader
analysis of a link (by every object, assembly file, module and map it reads,
the profile, the machines and the tooling), and which objects passed the
truncated-relocation check. So a kit export after a change to one machine
compiles, previews and analyses only what that change reaches. These records
are trimmed with the units: entries by bytes as above, the small reads and
check records by age and count.

The key also holds the source of the code that marks and assembles a unit, so
a change to it compiles every unit again. A unit whose assembly includes a file
(`.include`, `.incbin`) is never kept. A package's verification takes a kept
unit only when an earlier verification proved that entry as it is now; every
other unit compiles again, and its fresh files must equal its kept entry's, so
a stale entry fails the build, linked or not (delete the folder and build
again). Once the whole package compares equal, the entries it found equal are
marked proven. With the cache on, it prints how many units it compiled again
and how many proven ones it took. The units only a kit export
compiles (the larger layout's, grayscale designs', unit sources and the on-chip
loader's) have no such second compile.
