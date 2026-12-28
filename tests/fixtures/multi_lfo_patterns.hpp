// Stock GUI double. Most fixtures use one pattern per track.
namespace opxy { namespace platform { namespace multi_lfo {
PatternView testView = {nullptr, {}, {}, {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1}};
bool testLoading, testLinked;
bool patternView(PatternView& out)
{
    out = testView;
    if (!testLinked) {
        for (u32 t = 0; t < tracks; ++t) out.selected[t] = out.current[t];
    }
    return !testLoading;
}
} } }
