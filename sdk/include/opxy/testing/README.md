# Testing

Host test doubles and setters. Link sdk/host/display_doubles.cpp for display data providers.

The SDK maintainers own this public host test interface.

Include `<opxy/testing/ScreenRecorder.hpp>` in a host test. Construct an
`opxy::testing::ScreenRecorder` with a caller-owned character array. After
`display_reset(state)`, call `recorder.render(display, state, input, frame)`.
It resets the frame and preserves the display state across calls. For an
already rendered frame use `recorder.capture(frame)`. Check for success before
parsing `recorder.json()`. Copy the result before reusing the buffer.

The snapshot preserves raw Q10 coordinates, path keys and active points,
node transforms, paint, text and headers in slot order. Glyph frames include
definition indices. Compare parsed JSON, ignoring whitespace. Use
[the starter test](../../../../tests/test_screen_recorder.py) as a reference.
Review changes to expected frames before accepting them.
