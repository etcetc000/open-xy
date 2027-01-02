// A slot's own functions on the host, which can't run what LoadEntryPoints.hpp writes: one of a few ready-made functions
// of the same type each, which adds the slot after the arguments too.
#pragma once
#include <cstdlib>

template <class F> struct EntryPoint;
template <class R, class... A> struct EntryPoint<R(A...)> {
    typedef R (*Function)(A...);
    struct Bound { R (*shared)(A..., unsigned); unsigned k; };
    static const unsigned kMost = 128;
    static Bound& bound(unsigned i) { static Bound all[kMost]; return all[i]; }
    template <unsigned I> static R call(A... a) { return bound(I).shared(a..., bound(I).k); }
    template <unsigned I> static Function pick(unsigned i) {
        if (i == I) return &call<I>;
        if constexpr (I + 1 < kMost) return pick<I + 1>(i);
        std::abort();
    }
    static unsigned& used() { static unsigned n; return n; }
    Function function;
    void write(R (*shared)(A..., unsigned), unsigned k) {
        bound(used()) = {shared, k};
        function = pick<0>(used()++);
    }
    Function at() const { return function; }
};
