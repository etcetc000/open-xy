# UI

Store display state across frames and reset it on track changes.

- `NoteTracker.hpp` exposes the same note tracker in `ui` and `draw`.
- `ui::easing::remaining` in `easing.hpp` gives the remaining Q16 fraction
  of a page transition. Use elapsed ticks, 1024 per second.
- `ui::LevelMeter::read` in `LevelMeter.hpp` turns the display's stock
  output and input levels into linear Q10 lengths.
- `ui::Waveform::outline` in `Waveform.hpp` fills a counted path with
  the upper and lower sample envelope. Use 4 to 192 points in pairs.
  It covers the whole sample, respects reverse and clears unloaded data.
- `ui::affine` in `affine.hpp` composes draw matrices. To scale then move
  a shape, pass the translation first and the scale second to `compose`.

For golden frames, give `testing::ScreenRecorder` a character buffer.
Call `render` with the display callback, retained state, input and frame.
Check its return value before comparing `matches` with reviewed JSON.
See [the component tests](../../../../tests/cpp/components.cpp) for an
example that keeps state between frames.

The SDK maintainers own this public machine interface.
