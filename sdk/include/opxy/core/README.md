# Core

Fundamental types and compiler attributes used across the SDK.

The SDK maintainers own this public machine interface.

Include the header for the type you need. These helpers use no heap or exceptions.

| Header under `opxy/core/` | Use |
| --- | --- |
| `Optional.hpp` | `Optional<T>` distinguishes absence from a valid zero. |
| `Result.hpp` | `Result<T, E>` returns a value or a scoped error. Use `Result<void, E>` for an operation with no payload. |
| `Span.hpp` | `Span<T>` borrows contiguous storage. Keep the original array alive. |
| `FixedString.hpp` | `FixedString<N>` holds N bytes plus a terminator. An oversized append returns false and leaves existing text intact. |
| `type_traits.hpp`, `utility.hpp` | Compile-time type queries, move, forwarding and swap for freestanding code. |

```cpp
#include <opxy/core/Result.hpp>
#include <opxy/core/Span.hpp>

enum class ReadError { Missing };
using Reading = opxy::core::Result<int, ReadError>;

constexpr Reading first(opxy::core::Span<const int> samples)
{
    if (samples.empty()) {
        return Reading::failure(ReadError::Missing);
    }
    return Reading::success(samples[0]);
}
```

Check the result before calling `value()` or `error()`. Both `Optional` and
`Result` store trivially copyable payloads inline and return a copy. Prefer a
span for large buffers. Check the bounds before indexing. Host and browser
builds trap invalid access. Device builds omit those checks.
