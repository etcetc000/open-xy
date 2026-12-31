# Toolchains

| Task | Needs | Platforms |
| --- | --- | --- |
| Browser preview (`sdk.py preview`, `new`) | Python 3.11+, NumPy, Node 22.12+, Clang with the wasm32 target | Any |
| SDK checks (`sdk.py check`) | Python 3.11+, Node 22.12+ | Any |
| Native firmware (`sdk.py compile`, `build`) | The pinned Blackfin+ binutils and GCC 8 bundle below | Pinned hosts below |
| Release checks, kits and site deploys | Pinned tools, host C++17 and [site tools](builder.md#web-development) | Windows x86_64 or Apple-silicon macOS |

`python sdk.py doctor --preview` checks the preview tools, and
`python sdk.py doctor --toolchain [<dir>]` checks the native binutils.
`python sdk.py toolchain fetch` installs the native tools (below).

## Native tools

The OP-XY CPU is a Blackfin+ (BF707). The native tools come from the
Blackfin+ GNU fork <https://github.com/deanm1278/blackfin-plus-gnu> at commit
`e4408a15b9be6cd911283f103a1a3f69e9a6b8c0`.

| Argument | Contents | Pinned in |
| --- | --- | --- |
| `--toolchain` | `bfin-elf-as`, `-ld`, `-objcopy`, `-objdump` | `tools` of the host in [`profiles/toolchains.json`](../profiles/toolchains.json) |
| `--compiler` | GCC 8 C++ for every machine | `compiler` of the host in the same file |

The fork's GCC needs one code-generation fix for correct output.
[`0001-bfin-loop-end-clobbers-cc.patch`](../tools/gcc/patches/0001-bfin-loop-end-clobbers-cc.patch)
marks the condition flag as clobbered when a hardware loop falls back to a
decrement-and-branch. Without it, GCC can keep a live comparison across that
branch and miscompile the code.
[`tools/gcc/build-gcc.sh`](../tools/gcc/build-gcc.sh) builds the `--compiler`
bundle with that fix under MSYS2 MinGW64.
The `0002` patch only lets the compiler itself build on a Windows host.
[`tools/gcc/build-macos.sh`](../tools/gcc/build-macos.sh) builds both on macOS
with the host fixes in `tools/gcc/patches/macos`: the bundled zlib on current
SDKs, Apple silicon host hooks, and a disassembler sign extension that assumed
a 32-bit `long`.
[`tools/gcc/build-linux.sh`](../tools/gcc/build-linux.sh) builds both on Linux
x86_64 inside the container defined by
[`tools/gcc/linux.Dockerfile`](../tools/gcc/linux.Dockerfile), a Debian
bookworm image whose packages come from one snapshot.debian.org date. It
applies `0001` and the macOS disassembler fix, which every 64-bit host needs,
and links gmp, mpfr, mpc and the C++ runtime statically, so the tools need
only glibc 2.36 or later. The container fixes the source and install paths, so
a rebuild reproduces the pinned files wherever the checkouts live
([build steps](build.md#on-linux)).

## Hosts

| Host | Compiler built by | Output |
| --- | --- | --- |
| `windows-x86_64` (release) | `build-gcc.sh` | Reference module bytes |
| `darwin-arm64` (release) | `build-macos.sh` | Independently reproducible on Apple silicon |
| `linux-x86_64` | `build-linux.sh` | Valid module; not byte-identical to the reference |

GCC 8 sorts with the host C library's `qsort`, which orders equal elements
differently on each host, so some units get a different but equally valid
instruction order. The binutils produce identical bytes on Windows and macOS.
The `release` entry in [the tool pins](../profiles/toolchains.json) names
the Windows reference build. Windows x86_64 and Apple-silicon macOS can
each build a release from source. Verify a package on the platform that
built it. The independent rebuild checks the recorded host, compiler, tools
and output bytes. To switch platforms, start a fresh build.

Every tool file is hash-checked before it runs. Source and install paths are
compiled into the tools, so a rebuild matches its pins only at the same paths.
A host's `build` record in `profiles/toolchains.json`, where present, names the
script, source and output paths and host tools its pins were built with; `build-macos.sh`
refuses other Homebrew versions and `build-linux.sh` other Debian package
versions. A rebuilt tool gets a new reviewed entry and
a new `TOOLCHAINS_SHA256`; never relax a hash to admit it.

Machines that use floating-point or 64-bit arithmetic may need compiler
helpers. The SDK selects only the required arithmetic members and their
dependencies from the hash-checked `lib/gcc/bfin-elf/8.0.0/libgcc.a`; it
keeps the SDK's existing integer division implementations. Browser kits
select the same helpers for each chosen collection. Builds that need no
helpers gain no runtime objects. A machine declaring
[`romFloat`](api.md#rom-float) takes its single-precision operations from the
chip's boot ROM instead; everything else, such as its comparisons and any
`double` or 64-bit arithmetic, still needs these members.

All three compiler profiles pin the Blackfin arithmetic archive. The macOS
and Linux scripts compile it with the Blackfin compiler. They remove debug
paths and normalize archive timestamps and owner IDs for reproducible builds.
The SDK checks the archive before compilation, even when the selected machines
need no arithmetic helpers.

These helpers are part of GCC, licensed under GPL-3.0-or-later with the GCC
Runtime Library Exception. The toolchain download includes the license
texts in `licenses/` and identifies the corresponding source in `SOURCES.md`;
the source archive is published alongside it as described below. Browser kits
that include these helpers bundle the full license and exception in their
notices, from [`runtime.LICENSE`](../sdk/platform/blackfin/runtime.LICENSE).

## Release downloads

`python sdk.py toolchain fetch` downloads this host's archive, checks its
hash and every pinned file, and installs it in `local/toolchain`. Native
commands use that folder when `--toolchain` and `--compiler` are omitted.
`--archive <zip>` installs an archive downloaded by hand. The archive URL and
hash are part of the host's reviewed pins (`download` in
`profiles/toolchains.json`). `linux-x86_64` has no release archive yet: build
its tools into `local/toolchain` ([on Linux](build.md#on-linux)).

The Windows bundle is in the `toolchain-1` release. The macOS bundle with
the arithmetic runtime is in `toolchain-2`. Each release includes these files
for the hosts it supplies.

| Asset | Contents |
| --- | --- |
| `open-xy-toolchain-<host>.zip` | One folder: the pinned binutils and compiler files, the runtime libraries they load, license texts and `SOURCES.md`. Pass it as `--compiler` and its `bin` as `--toolchain`. |
| `open-xy-toolchain-source-<host>.tar` | The corresponding source: the fork at the pinned commit, `tools/gcc` and the source package of every bundled runtime library. |
| `SHA256SUMS` | Hashes of both assets. |

The SDK hash-checks every pinned file wherever the folder is unpacked; the
zip needs no other software on the host. The macOS compiler links gmp, mpfr
and mpc statically and loads only system libraries. Its binaries are ad-hoc
signed, so macOS refuses copies unpacked by Finder from a browser download;
install with `sdk.py toolchain fetch`, which never marks files as
downloaded, passing `--archive` for a zip downloaded by hand. A maintainer on the pinned host
builds the assets with
[`tools/gcc/package_release.py`](../tools/gcc/package_release.py), which takes
the reviewed bundle, a checkout of the fork and the runtime source packages
listed with their hashes in
[`tools/gcc/release-sources.json`](../tools/gcc/release-sources.json). Both
assets are reproducible from the same inputs.

## Build and link pitfalls

Each of these has failed a build that passed somewhere else first.

- **One definition for shared code.** The native build and browser kit use the
  same objects. Within one machine the SDK keeps one copy of identical
  read-only inline definitions, including functions and C++17 constant
  tables. A callback or table shared by the engine and display has one
  address. The SDK checks code, data and relocation targets before sharing
  them. If definitions differ or reference private symbols, put the
  definition in one source file and a declaration in the header.
  Writable inline data, such as a static inside an inline function
  or a non-`const` `inline` variable, stays global and fails to link when two
  files define it: move it to one definition at file scope. A build also fails,
  naming both machines and the symbol, when two machines in its collection
  define the same inline or global symbol, so keep a machine's code in its own
  namespace. Check a set links with `sdk.py compile`, giving every machine
  that will share the firmware.
- **Define tables once.** A `static` table in a header is copied into every
  file that includes it: one machine's memory fell from 242 to 139 KiB when
  its tables became one `extern` definition in one file.
- **Avoid 64-bit and bit-count helpers.** A 64-bit multiply or divide,
  including a widening `(long long)a * b`, and `__builtin_clz` call libgcc
  helpers (`__muldi3`, `__divdi3`, `__clzsi2`). They come from the
  [arithmetic runtime](#hosts) and cost extra [CPU time](api.md#cpu).
  32-bit `/` and `%` link from the
  SDK's [own helpers](../sdk/platform/blackfin/divide.s) but are slow too.
  Keep products in 32 bits or split them, as
  [`q31.hpp`](../sdk/include/opxy/math/Q31.hpp) does, and find a top bit with a
  table or a binary search.
- **Unused functions fail.** Native builds and `sdk.py test`'s host tests use
  `-Wall -Werror`, so an unused `static` function stops the build; the browser
  preview allows it. GCC doesn't warn about an unused `static inline` one.
- **Include what you use.** A generated repository's CI compiles host tests
  with `--host-cxx g++`, where `sdk.py test` defaults to `c++`, often Clang.
  GCC needs `<algorithm>` for `std::sort` where Clang compiled without it.
- **Platform assembly needs a firmware build.** Machines contain no assembly,
  but SDK changes to the platform's `.s` files are not assembled by
  `sdk.py check` without its native inputs: an out-of-range immediate passed
  it and failed only in the firmware build. Build firmware after changing
  them, as [release verification](build.md#release-verification) does.
