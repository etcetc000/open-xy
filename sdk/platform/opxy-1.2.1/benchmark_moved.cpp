// The benchmark of a build with the fast_memory capability: benchmark.cpp for the engine
// object at its moved address (stock.hpp). Linked only with fast_memory, whose benchmark
// hook enters sdk_benchmark_run_moved in place of sdk_benchmark_run.
#define OPXY_BENCHMARK_MOVED
#include "benchmark.cpp"
