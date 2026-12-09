// The on-chip loader's planner (tests/test_l2_loader.py Callees): machine `callee` renders in a loop that calls two of
// its own functions no list names: `shape`, which holds a switch (a jump table), and `native_count`, a hand-written
// routine with writable data, which cannot be copied. Machine `outcall` renders through a hand-written routine that
// itself calls `native_count`: a call out of a fixed object, which has no veneer.
struct Voice { int mode; int phase; int out[16]; };

extern "C" int native_count(int x);
extern "C" int native_out(int x);

__attribute__((noinline)) int shape(Voice& v, int x)
{
    switch (v.mode) {
    case 0: return x;
    case 1: return x * 3 + v.phase;
    case 2: return x ^ v.phase;
    case 3: return x - 7;
    case 4: return x << 2;
    case 5: return v.phase - x;
    case 6: return x >> 1;
    case 7: return x | 5;
    default: return 0;
    }
}

static void render(Voice& v, int count)
{
    for (int k = 0; k < count; ++k) v.out[k & 15] = shape(v, k) + native_count(k);
}

static void render_out(Voice& v, int count)
{
    v.out[0] = native_out(count);
}

extern "C" void (* const callee_vtable[])(Voice&, int) = {0, 0, render, 0};
extern "C" void (* const outcall_vtable[])(Voice&, int) = {0, 0, render_out, 0};
