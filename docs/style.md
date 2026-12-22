# C++ style

The SDK's C++ conventions. They apply to every new C++ file in the SDK and are
recommended for machines. Existing SDK files keep their current style until
they are rewritten; don't reformat a file you are only touching.

[`.clang-format`](../.clang-format) and [`.clang-tidy`](../.clang-tidy) at the
repository root hold the rules that tools can check. A pull request's new C++
files under `sdk/` must pass them:

```sh
pip install clang-format==22.1.8 clang-tidy==22.1.8
python tools/style_check.py            # new files since origin/staging
python tools/style_check.py --fix      # format them in place
python tools/style_check.py <file>...  # check given files
```

Git can report an SDK 1 header split as a set of new files because the old
path now forwards to the new one. For the splits listed in `tools/style_check.py`,
CI formats each whole file and applies clang-tidy to lines with new code.
A split must also change or remove the original file. To inspect inherited
declarations too, pass the file path explicitly. The removed segments header
contains only a migration error and has no compilable declarations.

For platform files that moved into domain folders, the check recognizes
same-name Git renames with at least 20% similarity. The lower threshold
accounts for the added API comments. New files still require both checks.

## Formatting

- Four-space indentation, no tabs, at most 100 columns.
- A function definition's opening brace goes on its own line. Every other
  opening brace (class, struct, enum, namespace, control statement, lambda)
  stays on the line that opens it, and `else` follows the closing brace.
- Every function and control-structure body spans several lines and has
  braces, even for one statement.
- One declaration and one statement per line: no `int x, y;` and no
  `a = 1; b = 2;`.
- Enumerators go one per line, with a trailing comma.

## Naming

| Element | Convention | Example |
| --- | --- | --- |
| Classes, structs, enums, template parameters | PascalCase | `InstrumentTrack`, `Capacity` |
| Functions and methods | camelCase | `firmwareIndex()`, `appendNoteName()` |
| Parameters and local variables | camelCase | `sampleRate`, `noteCount` |
| Private and protected data members | camelCase with a trailing underscore | `pressedAt_` |
| Public data members of plain structs | camelCase | `noteSerial` |
| `constexpr` constants | `k` + PascalCase | `kBlockFrames` |
| Enumerators | PascalCase | `Accidental::Sharp` |
| Namespaces | short lowercase domain names | `opxy::music` |
| Macros | `UPPER_SNAKE_CASE` with an `OPXY_` prefix | `OPXY_ALWAYS_INLINE` |
| SDK C++ headers and sources | PascalCase | `InstrumentTrack.hpp`, `Q31.hpp`, `PlayerButtons.cpp` |

Keep domain directories lowercase. Match the exact filename in each include.
A case-insensitive filesystem can hide a spelling error. Never add two paths
that differ only in case.

Keep the existing names for v1 and flat compatibility headers, the legacy
`player_controls.hpp` path, the compiler header `inttypes.h` and the build
inputs `memory.cpp` and `display_doubles.cpp`. Machine entry points, templates,
assembly and generated fragments keep their own naming conventions.

Machine callbacks keep the names their adapters call (`render`, `process`,
`press`, `display`).

## Declarations and organization

- `#pragma once` in every header.
- One class per `.hpp`/`.cpp` pair, named after the class. Header-only value
  types and free-function modules are normal, because audio loops inline them;
  such a header may hold one primary class and the small types only it uses.
  A large class may span several `.cpp` files by concern, with one header.
- Includes in this order, each group separated by a blank line: the file's own
  header, `<opxy/…>`, the machine's or module's own headers, then the few
  allowed system headers (`<stdint.h>`, `<stddef.h>`).
- `static constexpr` class constants and `inline` functions can be shared by a
  machine's files. Identical read-only definitions share one address
  ([toolchain pitfalls](toolchain.md#build-and-link-pitfalls)).
  Writable inline data, such as a static inside an inline function, must be
  defined once at file scope. Put a large table in one `.cpp` file, `extern`
  in its header, to avoid compiling it in every file.
- `constexpr` functions and constructors wherever possible, and literal types
  for value types, so they work in zero-initialized machine state.
- Fixed-capacity arrays; no heap; no `extern` global singletons in the public
  SDK. Constant string tables are `const char* const`, defined once.
- `OPXY_ALWAYS_INLINE` and `__restrict` for hot paths.
- ABI structures are trivial and standard-layout, `static_assert` their
  `sizeof` and every `offsetof` the browser or firmware relies on, and only
  ever grow at the end.
- `[[nodiscard]]` on functions that return a status.
- Name every number in a public header (`readability-magic-numbers`; powers of
  two and the Q31 and Q15 limits are exempt) and record where each hardware
  constant comes from: `// abi-1.2.1.md#per-key-sends: FX I knob is word 22`.

## Language and platform

- C++17, freestanding: `-std=gnu++17` on the device, `-std=c++17` for previews
  and host tests ([`tooling/language.py`](../tooling/language.py)).
- No exceptions, RTTI, threads, allocation, static constructors or
  destructors, or thread-safe statics.
- No standard-library headers beyond `<stdint.h>` and `<stddef.h>`; the device
  has no `<optional>`, `<array>`, `<string>` or `<vector>`.
- Avoid 64-bit and floating-point arithmetic on audio paths: they call slow
  libgcc helpers ([toolchain pitfalls](toolchain.md#build-and-link-pitfalls)).
- No virtual functions in types kept in machine state, and none on audio paths.
- Audio callbacks do bounded work and never block, log, perform I/O, draw or
  register anything.
- Platform conditionals (`#if defined(__bfin__)`) belong in `sdk/platform`
  and the SDK's own helpers, never in machine code.

## Documentation and comments

- Every API, public or internal, has a Doxygen block (`///` with `@brief`,
  `@param`, `@return`, `@pre`, `@note`, `@see`), and every header a `@file`
  description.
- Explain meaning, units, ranges and OP-XY context; don't restate the
  signature.
- Comments say why; code says what.

## Checking API comments

Run `python sdk.py docs --strict` for the public reference and add
`--internal` to include the platform. Use Doxygen 1.18.0. The release
builder regenerates the public HTML in a clean directory. Keep machine
examples in the [guides](api.md) and document constraints at the declaration.
