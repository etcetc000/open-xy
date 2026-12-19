/// @file
/// @brief Compose the Q10 matrices used by retained display nodes.
#pragma once
#include <opxy/ui/ExtendedFrame.hpp>

namespace opxy::ui::affine {
/// Translate by the signed Q10 displacement.
/// @see gem for moving groups of paths.
/// @param x Position in Q10 pixels.
/// @param y Position in Q10 pixels.
/// @return Matrix with the requested Q10 offset and no rotation.
constexpr draw::Matrix translate(i32 x, i32 y)
{
    return {draw::unit, 0, 0, draw::unit, x, y};
}

/// Scale each local axis independently. Negative factors reflect it.
/// @see gem for affine nodes.
/// @param x Position in Q10 pixels.
/// @param y Position in Q10 pixels.
/// @return Matrix with independent horizontal and vertical scale.
constexpr draw::Matrix scale(i32 x, i32 y)
{
    return {x, 0, 0, y, 0, 0};
}

/// Compute a Q10 row with floor rounding and signed saturation. Split the
/// products before addition so even two minimum-by-minimum products fit.
/// @see gem for transformed path coordinates.
/// @param a Q10 matrix coefficient.
/// @param x Position in Q10 pixels.
/// @param b Q10 matrix coefficient.
/// @param y Position in Q10 pixels.
/// @param offset Displacement from the beginning.
/// @return One Q10 output coordinate including translation.
constexpr i32 row(i32 a, i32 x, i32 b, i32 y, i32 offset)
{
    const i64 ax = static_cast<i64>(a) * x;
    const i64 by = static_cast<i64>(b) * y;
    const i64 fraction = ax % draw::unit + by % draw::unit;
    const i64 total = ax / draw::unit + by / draw::unit + offset + fraction / draw::unit -
                      (fraction % draw::unit < 0);
    constexpr i32 kMax = 2147483647;
    return total > kMax ? kMax : total < -kMax - 1 ? -kMax - 1 : static_cast<i32>(total);
}

/// Transform a local point into frame coordinates.
/// @see gem for counted paths.
/// @param m Transform to apply.
/// @param p Local point to transform.
/// @return Transformed Q10 point.
constexpr draw::Point apply(draw::Matrix m, draw::Point p)
{
    return {row(m.a, p.x, m.c, p.y, m.x), row(m.b, p.x, m.d, p.y, m.y)};
}

/// Apply inner first, then outer, rounding once per resulting component.
/// @see gem for nested transforms.
/// @param outer Radius of the drawing in local units.
/// @param inner Radius of the drawing in local units.
/// @return Combined transform with the inner operation applied first.
constexpr draw::Matrix compose(draw::Matrix outer, draw::Matrix inner)
{
    const auto origin = apply(outer, {inner.x, inner.y});
    return {row(outer.a, inner.a, outer.c, inner.b, 0),
            row(outer.b, inner.a, outer.d, inner.b, 0),
            row(outer.a, inner.c, outer.c, inner.d, 0),
            row(outer.b, inner.c, outer.d, inner.d, 0),
            origin.x,
            origin.y};
}
} // namespace opxy::ui::affine
