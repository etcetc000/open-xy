# Developer tools

`extensions/dev` lets a program on the computer read the OP-XY's screen and state, press keys and
select patterns over USB MIDI, so a build can be tested with no hands on the device. OS 1.2.1 only,
in standard and [full memory](abi-1.2.1.md#full-memory).

It is off unless you name it:

```sh
python sdk.py build --machine ../mymachine --extension extensions/dev --stock-os "STOCK" --out ../builds/mine-001
```

It names the build capability `dev_tools`: one SDK unit and one hook, which no other build links. A
build without it is the same, byte for byte, as if they did not exist. Published kits never hold it:
`sdk.py release` leaves it out and a kit export refuses it, except a personal one.

## Messages

A request is a te-serial frame on route `0x21` in SysEx on the OS's USB MIDI port, as
[`tools/benchmark.py`](../tools/benchmark.py) encodes it. Its answer has the same type and comes on
route `0x12`. A malformed request gets no answer. Numbers are little-endian.

| Type | Request | Answer |
| --- | --- | --- |
| `0xd0` screen | first pixel (u32) | first pixel (u32), width, height (u16 each), up to 120 RGB565 pixels, row by row from the top left |
| `0xd1` keys | 1 on, 0 off | ports switched. On: stock's remote mode takes the port's MIDI as keys and knobs, not notes: control change `n + 5` is key `n` (127 pressed, 0 released), 1 to 4 turn the encoders |
| `0xd2` state | 0, 0 | 0, 0, then the summary: track, screen, instrument page, auxiliary page, Shift held, voices playing, voice limit, project name, transport (1 stopped, 2 playing), pattern token (u32, 0 on an auxiliary track) |
| | 1, track | 1, track, then: 0 engine or 1 effect, its number, its name, player type, its name, eight control values (32 bits each) |
| | 2, first row (u16) | 2, the row's low byte, then: rows, highlighted row, first row (u16 each) and the names from there that fit, for the list on screen |
| | 3, track | 3, track, 1; stock then sends the track's patch as JSON in SysEx `F0 00 20 76 21 72`, 7-bit packed |
| `0xd3` pattern | track, pattern or `0xff` to read | track, 1 if selected, the selected pattern, the track's pattern count (0: no project) |

A name is its length, then its characters. Tracks and patterns count from 0; tracks 8 to 15 are the
auxiliary ones, the sends 14 and 15. How each part reads the OS is in
[the firmware contract](abi-1.2.1.md#developer-tools).
