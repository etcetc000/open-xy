# Player lifecycle

SDK maintainers own this internal module. It handles the state kept across player
selection, reset, pattern loops and project loads. The sequencer and GUI share
the handoff rules in the parent player service. Public callbacks are described
in `opxy/player/Lifecycle.hpp`.
