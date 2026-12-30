# Player lifecycle

A player keeps sequencer state per track. The GUI reads an advisory snapshot.
Include `<opxy/player/Player.hpp>` for the player contract and `<opxy/player/Lifecycle.hpp>`
for lifecycle support. Lifecycle, project state, saved Shift values, pattern loops
and control updates are stable. The optional timed `step` and device-wide
`globalState` need matching experimental declarations on SDK 2.

- On a press, fill the plan for that root. Release ends the root. An update can
  replace or extend a held chord. It cannot revive a released root.
- The sequencer drains at most eight updates per event or step. With
  `controlUpdates` it also drains while idle after a control change.
- Reset clears held inputs. With `lifecycle`, the player can recover its reset
  state on the same track. Keep project serialization independent of the
  callback view. The stored project schema and machine IDs still govern reload.
- The v2 control snapshot is 188 bytes. The optional instrument, Shift presses,
  encoder turns and note source occupy fixed locations and default to zero.
  Ask `hasTrackInstrument()`, `hasShiftButtons()`, `hasEncoderTurns()` and
  `hasNoteSource()` before interpreting them. Read Shift with `isShiftHeld()`.
  These are temporary callback values. Eight simultaneous copies cost 1,504
  bytes, 608 more than eight minimal legacy snapshots. The SDK does not reserve
  eight permanent copies.
- A v2 standard player page needs schema 2 descriptors. The SDK fills
  `Display::values` before calling `display`. Override only the captions that
  need custom text, with at most seven bytes plus a terminator. The artwork
  still binds `<name>_dot_<k>` and `<name>_text`. A drawing player instead
  gets a `PlayerScreenInput` after its State and Controls.

See the [player reference](machines/player.md#note-players) for resource sizes and callback order.
