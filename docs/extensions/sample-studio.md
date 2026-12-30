# Sample Studio

This platform extension is experimental. Check [the extension contract](../extensions.md) before relying on its hooks.

The `sample_studio` capability lets an extension put an editor inside stock's
sample library. The extension supplies an editor, which takes the library's
keys, encoders and screen on the main board, and a player, which runs beside the
master bus on the audio board. The SDK owns every firmware site and gives both
sides services through [`opxy/extension/SampleStudio.hpp`](../../sdk/include/opxy/extension/SampleStudio.hpp).
The extension holds no firmware address.

[Sample Studio](https://github.com/mmockett/OP-XY-SampleStudio) is the
extension built on it: trim, slice, retime and process, played live and saved
beside the original.

## The extension

`extension.json` declares the capability. It takes no fields yet:

```json
{
  "id": "sample_studio",
  "name": "Sample Studio",
  "description": "...",
  "claims": [],
  "actions": [],
  "sample_studio": {}
}
```

`extension.cpp` exports the two tables. The folder also holds the artwork the
editor draws, `sample_studio.svg`, which the build installs as
`content/display/sample_studio.svg`.

```cpp
#include <opxy/extension/Extension.hpp>
#include <opxy/extension/SampleStudio.hpp>

namespace opxy { namespace extensions { namespace sample_studio {
extern constexpr Hooks hooks = Hooks();
extern const studio::Editor editor = {press, release, turn, frame};
extern const studio::Player player = {receive, mixer_begin, voice, track_gain, track_level, master};
}}}
```

One extension per build declares it, and it can sit beside a master processor:
the two share the master EQ call and the B3 receiver through one handler (see
[firmware sites](#firmware-it-uses)). The build also needs a sample-family machine or a
`drumline_page` extension, for the samples service. A build with the startup
loader has both and links these services always, since a
[`.xymod` file](../loadable.md#extensions) may supply the editor and player.

## The editor

| Callback | When |
| --- | --- |
| `press(key, shift)` | A key in the library: M1 to M4, the encoder clicks, Sample. |
| `release(key)` | Its release. |
| `turn(encoder, detents)` | An encoder turn: 0 to 3 are the four encoders; any other position the library reports comes too. |
| `frame(elapsed)` | Every frame of the browser screen; stock draws the ones the library doesn't own. |

Each returns whether it took the input. What it doesn't take goes to stock's
library, unchanged. `frame` returns true when it drew the frame. The browser
screen is shared with stock's other browsers: the editor hears all its frames,
so it knows at once when the library has left, but while the library isn't on
top stock draws the frame whatever `frame` returns, and the surface draws
nothing. It can call
`stock_frame()` first to draw over stock's library, or return false to leave
the frame to stock.

The editor draws on a retained surface over the library. `surface_ready(ids, ...)`
binds the artwork's node, text and palette IDs (called with other IDs or counts,
it binds again), and `surface_present(frame)`
shows a `studio::Surface` frame: up to 32 mutable paths of 64 points, 96 nodes,
32 texts and 8 palette entries. Only the bound slots are drawn, and the rest may
stay empty. A frame whose bound slots are out of range is not drawn at all.

Its services:

- the library: whether it is on top or busy, its highlighted file, the
  audition, listing the folder again, and stock's preset browser;
- the track: the selected track and key, its sample engine, whether it is a
  drum track (drum sampler, Drumline or a synthesis kit), note starts and held
  notes, Shift, the project tempo;
- a key's sample, as stock's region entry: path, length, region, level,
  direction and tuning; putting a file on a key as stock's library does; sending
  the table to the voices;
- stock's sample cache: a cached sample borrowed by its key, and its PCM;
- the card, on the worker: open, read, write, rename, remove (stock's unlink;
  `remove_file` answers whether the file was deleted), make a folder;
- stock's background worker (`post`), its heap and its popup;
- `send(channel, value)`: a message to the player, channels 0 to 14.

## The player

| Callback | When |
| --- | --- |
| `receive(channel, value)` | A message the editor sent. |
| `mixer_begin()` | Each block, before the send effects run. |
| `voice(stereo, track)` | Each voice's finished block, before its track's sum. |
| `track_gain(track, gain)` | The gain stock gives a track this block. |
| `track_level(track, level)` | A track's dry level this block. |
| `master(left, right)` | The master bus after its EQ, before the compressor. |

None of these may allocate, block or touch a file: post that work. The player's
services are the sample pool, with its capacity and the headroom stock keeps for
its own loads; pinning a cached sample while it plays; and the two send effects'
input buses for this block.

Both sides have the clock, the cycle counter, a store barrier, the device log
and `post`.

## Firmware it uses

All OS 1.2.1, in [`profiles/opxy-1.2.1.json`](../../profiles/opxy-1.2.1.json):

- service `sample_studio`: five entry branches in the library controller
  (press, Shift press, release, turn) and the browser screen's frame
  (`sample_studio_hooks.s`, `SampleStudioHost.cpp`);
- service `master_bus`: the master EQ call, and the audio board's B3 receiver
  through the shared `parameter_receive` record. IDs 146 to 160 go to the
  player and never to stock; every other ID goes on, to stock's setter
  (`SampleStudioAudio.cpp`). With the device identity in the build, its
  receiver runs first and hands the studio every number it doesn't own. The B3
  ranges are stock's 0 to 3, the master processor's 128 to 137, the device
  identity's 138 to 145 and Sample Studio's 146 to 160. Beside a master
  processor, the shared handler (`MasterBus.cpp`) runs the master processor's
  stage, which is stock's EQ while it has none selected, then the player, as
  stock's EQ then the player without one. So the studio's dry audition is never
  filtered by a master processor, as it is never EQ'd, while its send returns,
  already on the bus, are, as every track's are. Prints record the player's dry
  audio and the send returns, never the master bus, so a master processor
  never reaches a saved file. The handler is compiled only for a collection with
  both (a build with the startup loader counts as one), whose two units then name their entries apart; a selection with one of
  them resolves the other's to `kit_absent`, and a collection with one of them
  builds as before;
- service `mixer`: four sites in stock's mixer (a track's voice loop, each
  rendered voice, the track gain and the send loops' end), shared with the
  per-key sends (`mixer_hooks.s`, `Mixer.cpp`). A build with the mixer and no
  studio resolves the player's entry points to `kit_absent`, and one with the
  studio and no per-key sends resolves theirs.

Without a `sample_studio` extension, the `sample_studio` and `master_bus` sites
aren't linked, and the mixer only for a `padMix` kit or a `drumline_page`
extension.

The browser builder does the same: it links the studio when its extension is
chosen, installs its artwork, refuses a second studio, and asks for a sample
engine or Drumline page 2.
