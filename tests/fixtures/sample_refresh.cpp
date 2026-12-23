#include <cstdlib>
static void host_barrier() {}
#include "Barrier.hpp"
#include "SampleRefresh.hpp"

static void check(bool ok) { if (!ok) std::abort(); }

int main() {
    using namespace opxy;
    using namespace opxy::platform;
    AnalysisGate gate{};
    SampleAnalysis a{}, b{};
    {
        AnalysisRead read(gate, &a);
        check(!read.hidden && !gate.begin(&a));
        check(gate.begin(&b));
        gate.finish();
    }
    check(gate.begin(&a));
    { AnalysisRead read(gate, &a); check(read.hidden); }
    gate.finish();
    RefreshJob job{};
    DrumPanel panel{};
    SampleRefresh request{{1, 2, 3, 4}};
    check(!job.submit(0, 1, request) && !job.submit(1, 1, SampleRefresh{}));
    check(job.submit(1, 1, request) && job.restart);
    check(!job.submit(2, 1, request));
    job.complete(&a, 102);
    check(job.submit(1, 1, request) && job.restart);
    job.complete(&a, 37);
    job.read(2, 1, panel);
    check(panel.progress == 0);
    job.read(1, 1, panel);
    check(panel.progress == 37 && panel.previous.values[3] == 4);
    check(job.submit(1, 1, request) && !job.restart);
    panel = {};
    job.read(1, 1, panel);
    check(panel.progress == 37 && !job.finished());
    job.complete(&a, 100);
    check(job.finished());
    check(!job.submit(1, 1, request));
    job.retire(&a);
    check(job.submit(1, 1, request) && job.restart);
    job.complete(&b, 100);
    request.values[3]++;
    check(job.submit(1, 1, request) && job.restart);
    job.complete(&b, 101);
    check(job.finished());
    check(!job.submit(1, 1, request));
    check(job.submit(2, 1, request) && job.restart);
    job.complete(&b, 0);
    check(job.submit(2, 2, request) && job.restart);
    job.complete(&b, 101, true);
    check(!job.finished());
    check(!job.submit(2, 2, request));
    job.retire(&a);
    check(job.submit(2, 2, request) && job.restart);
    job.complete(&b, 12);
    check(job.submit(2, 2, request) && !job.restart);
    job.retire(&b);
    job.complete(&b, 102);
    check(job.progress == 0);
    check(job.submit(2, 2, request) && job.restart);
}
