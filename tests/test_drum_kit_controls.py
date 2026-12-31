"""The drum-kit controls (SDK 1.23): padVolume, padRandom and ampEnvelope; trackEnvelope (SDK 1.44).

Their validation and version gate, what a kit's generated code gets from them (and that a
kit without them gets what it had), the adapter's audio on the host, the services and
fallbacks a build selects, and the fixture kit that declares them. The GUI side runs in
tests/fixtures/drum_gui.cpp (test_drum_services, with OPXY_KIT_CONTROLS)."""
from tooling import platform_files
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

from machine_fixtures import FOLDER, fixture
from test_drum_voices import CORE, DRIVER, ENGINE, FILTER_STOCK
from test_divide import blackfin_compiler
from test_sample_services import HOST_CXX
from tooling.adapters import generate_drum_callbacks, generate_screen, generate_voice, kit_amp_defaults, kit_controls
from tooling.definitions import KIT_CONTROLS_SDK, TRACK_ENVELOPE_SDK, validate_definition
from tooling.formats import require
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'

PREFIX = DRIVER[:DRIVER.index('int main() {')] + r'''
volatile unsigned char sdk_drum_released;
// Stock's drum sampler step tables (DrumKitVoice.hpp), as host doubles: each attack
// step 1/16 of full scale a frame, each fade step 1/32. The synth ADSR decay table: each
// factor 0x7f000000 a frame (about 0.605 a block).
opxy::i32 host_attack_steps[128], host_fade_steps[64], host_decay_steps[128];
void block(unsigned id, const opxy::i32* region, opxy::i32* output) {
    reinterpret_cast<Render>(const_cast<void*>(table(id)[3]))(objects[id], output, region, offsets);
}
opxy::i32 flat(unsigned id, const opxy::i32* region) {
    opxy::i32 output[opxy::block_frames];
    block(id, region, output);
    for (auto sample : output) if (sample != output[0]) return -2;
    return output[0];
}
opxy::i32 marked_key[8];
void setup() {
    for (unsigned i = 0; i < opxy::block_frames; ++i) fixture_amplitude[i] = 0x7fffffff;
    for (unsigned i = 0; i < 8; ++i) offsets[i] = 0x40000000;
    for (unsigned i = 0; i < 64; ++i) { host_attack_steps[i] = 0x08000000; host_fade_steps[i] = 0x04000000; }
    for (unsigned i = 64; i < 128; ++i) host_attack_steps[i] = 0x08000000;
    for (unsigned i = 0; i < 128; ++i) host_decay_steps[i] = 0x7f000000;
    for (unsigned i = 0; i < 256; ++i) objects[i] = probe_factory(i, i % 8);
    const opxy::u8 controls[8] = {64, 64, 64, 64, 64, 64, 64, 64};
    marked_key[0] = kMarked;
    opxy::platform::drum_pack(5, controls, marked_key + 1);
}
const opxy::i32 one = opxy::q31::multiply(2 << 16, 0x7fffffff);   // voice 1's sample at unity
bool near(opxy::i32 a, opxy::i32 b) { return a - b <= 1 && b - a <= 1; }
// A gain (Q27) as the adapter applies it: the Q31 product, scaled back by 16.
opxy::i32 scaled(opxy::i32 sample, opxy::i32 gain) { return opxy::q31::multiply(sample, gain) << 4; }
'''

VOLUME_DRIVER = PREFIX + r'''
int main() {
    setup();
    opxy::i32 key[8];
    for (unsigned i = 0; i < 8; ++i) key[i] = marked_key[i];
    // 0 dB, a cut and a boost (Q27, word 7), each from the note's first block.
    key[7] = 1 << 27;
    note(1, 53);
    CHECK(flat(1, key) == one);
    key[7] = 2 << 27;
    note(1, 53);
    CHECK(flat(1, key) == scaled(one, 2 << 27) && near(flat(1, key) / 16, 2 * one / 16));
    CHECK(flat(1, key) == scaled(one, 2 << 27));   // held: the same gain, no ramp
    key[7] = 1 << 26;
    note(1, 53);
    CHECK(flat(1, key) == scaled(one, 1 << 26) && near(flat(1, key) / 16, one / 32));
    // A turn while the note sounds ramps over one block to the new gain.
    key[7] = 4 << 27;
    opxy::i32 output[opxy::block_frames];
    block(1, key, output);
    CHECK(output[0] > one / 2 && output[0] < one && output[63] == scaled(one, 4 << 27));
    for (unsigned i = 1; i < 64; ++i) CHECK(output[i] >= output[i - 1]);
    CHECK(flat(1, key) == scaled(one, 4 << 27));
    // A key the kit has not marked plays at 0 dB, whatever its level byte says.
    opxy::i32 unmarked[8] = {0, 0, 0, 0, 0, 0, 0, 4 << 27};
    note(1, 53);
    CHECK(flat(1, unmarked) == one);
    // Silence stays silent; a boost saturates at full scale.
    key[7] = 0;
    note(1, 53);
    CHECK(flat(1, key) == 0);
    negative_output = true;
    key[7] = 10 << 27;
    note(255, 53);
    CHECK(flat(255, key) == scaled(-opxy::q31::multiply(256 << 16, 0x7fffffff), 10 << 27));
    negative_output = false;
    // A full-scale sample boosted saturates.
    opxy::i32 loud[opxy::block_frames];
    for (unsigned i = 0; i < 64; ++i) fixture_amplitude[i] = 0x7fffffff;
    typedef opxy::platform::DrumKitVoice<1, false> Volume;
    CHECK(Volume::pad_scale(0x40000000, 10 << 27) == 0x7fffffff);
    CHECK(Volume::pad_scale(-0x40000000, 10 << 27) == opxy::i32(0x80000000u));
    (void)loud;
    // No random: the controls play as stored.
    note(1, 53);
    flat(1, key);
    for (unsigned i = 0; i < 8; ++i) CHECK(raw(i) == 64);
    return 0;
}
'''

RANDOM_DRIVER = PREFIX + r'''
int main() {
    setup();
    opxy::i32 key[8];
    for (unsigned i = 0; i < 8; ++i) key[i] = marked_key[i];
    key[6] = 0x7fffffff;   // a full random (word 6)
    unsigned moved = 0, notes = 0;
    opxy::u32 first[8], previous[8] = {};
    for (unsigned n = 0; n < 16; ++n) {
        note(1, 53);
        flat(1, key);
        unsigned same = 0;
        for (unsigned i = 0; i < 8; ++i) {
            first[i] = raw(i);
            CHECK(first[i] >= 64 - 32 && first[i] <= 64 + 32);
            moved += first[i] != 64;
            same += first[i] == previous[i];
            previous[i] = first[i];
        }
        notes += same < 8;
        // Each block of the note plays the same offsets.
        flat(1, key);
        for (unsigned i = 0; i < 8; ++i) CHECK(raw(i) == first[i]);
    }
    CHECK(moved > 64 && notes >= 15);
    // A tenth of full: within 3 steps either way.
    key[6] = 0x7fffffff / 10;
    for (unsigned n = 0; n < 16; ++n) {
        note(1, 53);
        flat(1, key);
        for (unsigned i = 0; i < 8; ++i) CHECK(raw(i) >= 64 - 4 && raw(i) <= 64 + 4);
    }
    // None, and a key the kit has not marked: the controls as stored.
    key[6] = 0;
    note(1, 53);
    flat(1, key);
    for (unsigned i = 0; i < 8; ++i) CHECK(raw(i) == 64);
    opxy::i32 unmarked[8] = {0, 0, 0, 0, 0, 0, 0x7fffffff, 1 << 27};
    note(1, 53);
    flat(1, unmarked);
    for (unsigned i = 0; i < 8; ++i) CHECK(raw(i) == 53);   // the key's defaults (ENGINE)
    // Offsets are clamped at both ends.
    const opxy::u8 low[8] = {0, 0, 0, 0, 127, 127, 127, 127};
    opxy::platform::drum_pack(5, low, key + 1);
    key[6] = 0x7fffffff;
    for (unsigned n = 0; n < 8; ++n) {
        note(1, 53);
        flat(1, key);
        for (unsigned i = 0; i < 4; ++i) CHECK(raw(i) <= 32 && raw(4 + i) >= 95);
    }
    // The voice level is untouched (no padVolume).
    key[7] = 4 << 27;
    note(1, 53);
    CHECK(flat(1, key) == one);
    return 0;
}
'''

AMP_DRIVER = PREFIX + r'''
int main() {
    setup();
    opxy::i32 key[8];
    for (unsigned i = 0; i < 8; ++i) key[i] = marked_key[i];
    // The key's own values in its words' low halves: start, attack 0 (from full), hold
    // full, decay. Its model and controls read past them.
    const opxy::i32 amp[4] = {0, 0, 0x7fff0000, 0};
    for (unsigned i = 0; i < 4; ++i) key[1 + i] = opxy::platform::kit_amp_store(key[1 + i], amp[i]);
    note(1, 53);
    CHECK(flat(1, key) == one && model() == 5);
    for (unsigned i = 0; i < 8; ++i) CHECK(raw(i) == 64);
    for (unsigned b = 0; b < 100; ++b) CHECK(flat(1, key) == one);   // held to the end
    // The note-off: it fades at the decay's step, 1/32 a frame, and is freed when silent.
    sdk_drum_released = 1;
    opxy::i32 output[opxy::block_frames];
    block(1, key, output);
    CHECK(!sdk_drum_released);   // taken by this render alone
    // Each frame is the product times the level, so a full level is one LSB under.
    CHECK(near(output[0], one) && output[1] < output[0] && output[31] > 0 && output[33] == 0 && output[63] == 0);
    // Silent within the block, it is freed once the block is mixed.
    CHECK(!is_active(1));
    sdk_drum_released = 0;
    // An attack: from silence, rising 1/16 of full scale a frame.
    key[2] = opxy::platform::kit_amp_store(key[2], 0x40000000);
    note(1, 53);
    block(1, key, output);
    CHECK(output[0] == 0 && output[1] > 0 && output[15] < one - 1 && near(output[17], one) && near(output[63], one));
    CHECK(flat(1, key) == one);
    // Hold: the fade begins after hold x 2 s, here 1/1378 of full, one block.
    key[2] = opxy::platform::kit_amp_store(key[2], 0);
    key[3] = opxy::platform::kit_amp_store(key[3], 0x7fff0000 / 1378 + 0x10000);
    note(1, 53);
    CHECK(flat(1, key) == one);
    block(1, key, output);
    CHECK(near(output[0], one) && output[33] == 0);
    // A hold of 0 lets the attack finish before the fade begins.
    key[2] = opxy::platform::kit_amp_store(key[2], 0x40000000);
    key[3] = opxy::platform::kit_amp_store(key[3], 0);
    note(1, 53);
    block(1, key, output);
    CHECK(output[0] == 0 && near(output[17], one) && near(output[63], one));
    block(1, key, output);
    CHECK(near(output[0], one) && output[33] == 0 && !is_active(1));
    key[2] = opxy::platform::kit_amp_store(key[2], 0);
    // A key the kit has not marked plays the kit's defaults (this fixture's: the
    // template's, attack 8192: a rise from silence).
    opxy::i32 unmarked[8] = {0, 0, 0, 0, 0, 0, 0, 1 << 27};
    note(1, 53);
    block(1, unmarked, output);
    CHECK(output[0] == 0 && output[63] > 0);
    // chokeSameKey: a retrigger renders silence for the block the cut voice fades in,
    // which is one block (64 frames), then starts.
    key[3] = opxy::platform::kit_amp_store(key[3], 0x7fff0000);
    note(1, 53);
    CHECK(flat(1, key) == one);
    note(9, 53);   // another handle, the same pad: cuts voice 1
    block(9, key, output);
    for (unsigned i = 0; i < 64; ++i) CHECK(output[i] == 0);
    block(1, key, output);
    CHECK(output[0] > 0 && output[62] > 0 && output[63] == 0 && !is_active(1));
    CHECK(flat(9, key) == opxy::q31::multiply(10 << 16, 0x7fffffff));
    // A retrigger cut again while it waits never sounds.
    note(1, 53);                // waits out voice 9's fade
    note(17, 53);               // track 1 too: cuts voice 1 before its first render
    block(1, key, output);
    for (unsigned i = 0; i < 64; ++i) CHECK(output[i] == 0);
    CHECK(!is_active(1));
    // A note on a pad with nothing sounding starts at once.
    note(5, 60);
    CHECK(flat(5, key) == opxy::q31::multiply(6 << 16, 0x7fffffff));
    return 0;
}
'''

TRACK_DRIVER = PREFIX + r'''
// The track's words as stock's drum renderer passes them: the eight offsets, then the
// amp envelope (words 8..11: attack, decay, sustain, release) M2's synth page writes.
opxy::i32 words[58];
void track_block(unsigned id, const opxy::i32* region, opxy::i32* output) {
    reinterpret_cast<Render>(const_cast<void*>(table(id)[3]))(objects[id], output, region, words);
}
opxy::i32 track_flat(unsigned id, const opxy::i32* region) {
    opxy::i32 output[opxy::block_frames];
    track_block(id, region, output);
    for (auto sample : output) if (sample != output[0]) return -2;
    return output[0];
}
void adsr(opxy::i32 attack, opxy::i32 decay, opxy::i32 sustain, opxy::i32 release) {
    words[8] = attack; words[9] = decay; words[10] = sustain; words[11] = release;
}
int main() {
    setup();
    for (unsigned i = 0; i < 8; ++i) words[i] = 0x40000000;
    opxy::i32 output[opxy::block_frames];
    // The neutral setting a kit's presetDefaults.amp names for its init preset (attack 0,
    // decay 0, sustain full, release 0): every block exactly as without the envelope, and a
    // note-off lets the hit play out.
    adsr(0, 0, 0x7fff0000, 0);
    host_attack_steps[0] = 0;   // not read: attack 0 is full at once whatever the table holds
    note(1, 53);
    for (unsigned b = 0; b < 50; ++b) CHECK(track_flat(1, marked_key) == one);
    sdk_drum_released = 1;
    CHECK(track_flat(1, marked_key) == one);
    CHECK(!sdk_drum_released);   // taken by this render alone
    for (unsigned b = 0; b < 50; ++b) CHECK(track_flat(1, marked_key) == one);
    CHECK(is_active(1));
    // An attack (1/16 of full scale a frame) from silence: the first frame is one step up.
    adsr(1 << 24, 0, 0x7fff0000, 0);
    note(1, 53);
    track_block(1, marked_key, output);
    CHECK(output[0] > 0 && output[0] < one / 8 && output[1] > output[0] && output[14] < one && near(output[16], one));
    CHECK(near(output[63], one));
    // A decay to a half sustain: after the attack, each block closes most of the way.
    adsr(1 << 24, 1 << 24, 0x40000000, 0);
    note(1, 53);
    track_block(1, marked_key, output);
    track_block(1, marked_key, output);
    CHECK(output[0] < one && output[63] < output[0] && output[63] > one / 2);
    for (unsigned b = 0; b < 40; ++b) track_block(1, marked_key, output);
    CHECK(output[63] > one / 2 - one / 40 && output[63] < one / 2 + one / 40);
    // A note-off with a release: it falls from the sustain and, below 0x10624d, the note is
    // done, silent and freed.
    adsr(0, 0, 0x7fff0000, 0x7f000000);
    note(1, 53);
    CHECK(track_flat(1, marked_key) == one);
    sdk_drum_released = 1;
    track_block(1, marked_key, output);
    CHECK(!sdk_drum_released && output[0] < one && output[63] < output[0] && output[63] > 0);
    unsigned blocks = 0;
    while (is_active(1) && blocks < 100) { track_block(1, marked_key, output); ++blocks; }
    CHECK(!is_active(1) && blocks > 3 && blocks < 30);
    for (unsigned i = 0; i < 64; ++i) CHECK(output[i] == 0);
    // A note-off during the attack releases at once.
    adsr(1 << 24, 0, 0x7fff0000, 0x7f000000);
    note(1, 53);
    track_block(1, marked_key, output);
    const opxy::i32 peak = output[63];
    sdk_drum_released = 1;
    track_block(1, marked_key, output);
    CHECK(output[0] <= peak && output[63] < output[0]);
    // A note-off already set at the note's first render (a tap shorter than a block): the
    // first block's attack still plays, then the note releases from there.
    adsr(0, 0, 0x7fff0000, 0x7f000000);
    note(1, 53);
    sdk_drum_released = 1;
    track_block(1, marked_key, output);
    CHECK(!sdk_drum_released && output[0] > one / 2 && is_active(1));
    track_block(1, marked_key, output);
    CHECK(output[63] < output[0] && output[0] <= one);
    blocks = 0;
    while (is_active(1) && blocks < 100) { track_block(1, marked_key, output); ++blocks; }
    CHECK(!is_active(1) && blocks < 30);
    // Release 0 during a decay: the note-off does nothing, the note keeps decaying to the
    // sustain and holds there.
    adsr(0, 1 << 24, 0x40000000, 0);
    note(1, 53);
    track_block(1, marked_key, output);
    sdk_drum_released = 1;
    track_block(1, marked_key, output);
    CHECK(!sdk_drum_released);
    for (unsigned b = 0; b < 60; ++b) track_block(1, marked_key, output);
    CHECK(is_active(1) && output[63] > one / 2 - one / 40 && output[63] < one / 2 + one / 40);
    // On the device the voice's note-off request stays set (the hook copies it before every
    // render): at release 0 the note holds, and a release raised later releases it then.
    for (unsigned b = 0; b < 5; ++b) { sdk_drum_released = 1; track_block(1, marked_key, output); }
    CHECK(is_active(1) && output[63] > one / 2 - one / 40);
    adsr(0, 1 << 24, 0x40000000, 0x7f000000);
    blocks = 0;
    while (is_active(1) && blocks < 100) { sdk_drum_released = 1; track_block(1, marked_key, output); ++blocks; }
    CHECK(!is_active(1) && blocks < 30);
    // A release from the decay stage falls from where the decay was.
    adsr(0, 1 << 24, 0x40000000, 0x7f000000);
    note(1, 53);
    track_block(1, marked_key, output);
    const opxy::i32 decaying = output[63];
    sdk_drum_released = 1;
    track_block(1, marked_key, output);
    CHECK(output[0] <= decaying && output[63] < output[0]);
    // A decay up to a sustain above the level (an attack ending at full scale, sustain full):
    // the note holds full scale and is left to the adapter's own pass.
    adsr(1 << 24, 1 << 24, 0x7fff0000, 0);
    note(1, 53);
    for (unsigned b = 0; b < 4; ++b) track_block(1, marked_key, output);
    CHECK(track_flat(1, marked_key) == one);
    // Sustain 0 with release 0: the note decays to silence and is freed without a note-off.
    adsr(0, 1 << 24, 0, 0);
    note(1, 53);
    blocks = 0;
    while (is_active(1) && blocks < 200) { track_block(1, marked_key, output); ++blocks; }
    CHECK(!is_active(1) && blocks > 3 && blocks < 200);
    for (unsigned i = 0; i < 64; ++i) CHECK(output[i] == 0);
    // The sustain moved mid-note (M2 or a step lock): the level follows it up, then down.
    auto near_level = [&](opxy::i32 level) { return output[63] > level - one / 40 && output[63] < level + one / 40; };
    adsr(0, 1 << 24, 0x20000000, 0);
    note(1, 53);
    for (unsigned b = 0; b < 60; ++b) track_block(1, marked_key, output);
    CHECK(near_level(one / 4));
    adsr(0, 1 << 24, 0x60000000, 0);
    for (unsigned b = 0; b < 60; ++b) track_block(1, marked_key, output);
    CHECK(is_active(1) && near_level(one / 4 * 3));
    adsr(0, 1 << 24, 0x20000000, 0);
    for (unsigned b = 0; b < 60; ++b) track_block(1, marked_key, output);
    CHECK(is_active(1) && near_level(one / 4));
    // A release below 256 (top byte 0) is release 0: a note-off does nothing.
    adsr(0, 0, 0x7fff0000, 0x00ff0000);
    note(1, 53);
    sdk_drum_released = 1;
    for (unsigned b = 0; b < 40; ++b) CHECK(track_flat(1, marked_key) == one);
    CHECK(is_active(1));
    // The envelope is the track's: a key's own values (an ampEnvelope kit's low halves) do nothing.
    adsr(0, 0, 0x7fff0000, 0);
    opxy::i32 key[8];
    for (unsigned i = 0; i < 8; ++i) key[i] = marked_key[i];
    note(1, 53);
    CHECK(track_flat(1, key) == one && model() == 5);
    // Stock's table mapping, with tables whose entries differ (stock's decay table rises
    // from its fastest factor at entry 0): a release word's top byte counts down the table
    // (127 - top), so a larger release is a shorter one; decay 0 steps as decay 1 (the
    // table's second entry is the floor); the attack's top byte indexes the attack table.
    for (unsigned i = 0; i < 128; ++i) host_decay_steps[i] = 0x7c000000 + static_cast<opxy::i32>(i) * 0x80000;
    auto release_blocks = [&](opxy::i32 release) {
        adsr(0, 0, 0x7fff0000, release);
        note(1, 53);
        track_block(1, marked_key, output);
        sdk_drum_released = 1;
        unsigned n = 0;
        while (is_active(1) && n < 2000) { track_block(1, marked_key, output); ++n; }
        return n;
    };
    const unsigned fast = release_blocks(0x7f000000), middle = release_blocks(0x40000000), slow = release_blocks(0x01000000);
    CHECK(fast < middle && middle < slow && slow < 2000);
    auto decayed = [&](opxy::i32 decay) {
        adsr(0, decay, 0, 0);
        note(1, 53);
        for (unsigned b = 0; b < 3; ++b) track_block(1, marked_key, output);
        return output[63];
    };
    CHECK(decayed(0) == decayed(1 << 24) && decayed(1 << 24) < decayed(64 << 24));
    host_attack_steps[1] = 0x00400000; host_attack_steps[2] = 0x00800000;
    adsr(1 << 24, 0, 0x7fff0000, 0);
    note(1, 53);
    track_block(1, marked_key, output);
    const opxy::i32 slower = output[0];
    adsr(2 << 24, 0, 0x7fff0000, 0);
    note(1, 53);
    track_block(1, marked_key, output);
    CHECK(slower > 0 && output[0] > slower + slower / 2);
    return 0;
}
'''


def kit(**resources):
    definition = copy.deepcopy(fixture('probekit21').definition)
    definition['resources'].update(resources)
    return definition


def host_kit_header(test):
    """DrumKitVoice.hpp with stock's step tables read from the host driver's doubles
    (host_attack_steps, host_fade_steps, host_decay_steps)."""
    header = (PLATFORM / 'drum/DrumKitVoice.hpp').read_text(encoding='utf-8')
    for native, double in (('reinterpret_cast<const i32*>(kStockAttackSteps.pointer())', 'host_attack_steps'),
                           ('reinterpret_cast<const i32*>(kStockFadeSteps.pointer())', 'host_fade_steps'),
                           ('reinterpret_cast<const i32*>(kStockDecaySteps.pointer())', 'host_decay_steps')):
        test.assertEqual(header.count(native), 1)
        header = header.replace(native, double)
    marker = 'namespace opxy { namespace platform {\n// A note'
    test.assertEqual(header.count(marker), 1)
    return header.replace(marker, 'extern opxy::i32 host_attack_steps[128], host_fade_steps[64], host_decay_steps[128];\n'
                          + marker, 1)


# trackEnvelope's amplitude pass as SDK 1.44 shipped it (a 63-step loop for the block's last
# level, the stepper every block), kept here word for word as the reference the SDK's pass
# must match bit for bit: every sample, the answer and the note's whole state, every block.
# The SDK's pass is driven through shape(), with the note-off in sdk_drum_released as the
# hook leaves it. A negative sustain (which M2's page never writes) was undefined there (the
# stepper negated -2^31); the SDK takes it as 0, so the reference is given 0 for it.
TRACK_EQUIVALENCE_DRIVER = r'''
#include <opxy/audio.hpp>
#include <opxy/q31.hpp>
#include <cstdio>
#include <cstring>
#include "DrumKitVoice.hpp"
using namespace opxy;
using namespace opxy::platform;
typedef unsigned long long u64;
volatile unsigned char sdk_drum_released;
i32 host_attack_steps[128], host_fade_steps[64], host_decay_steps[128];

namespace reference {
const u8 kAdsrAttack = 1, kAdsrDecay = 2, kAdsrSustain = 3, kAdsrRelease = 4, kAdsrDone = 5;
i32 per_frame(i32 change) { return change < 0 ? -((-change) >> 6) : change >> 6; }
i32 per_block(i32 factor) {
    for (u32 i = 0; i < 6; ++i) factor = q31::multiply(factor, factor);
    return factor;
}
u32 top(i32 word) { return static_cast<u32>(word < 0 ? 0 : word) >> 24; }
i32 adsr(DrumAmp& e, const i32* words, bool released) {
    const i32 sustain = words[2];
    if (!e.started) {
        e.started = 1;
        e.level = 0;
        e.stage = kAdsrAttack;
        e.pending = 0;
    }
    if ((released || e.pending) && e.stage < kAdsrRelease && top(words[3])) {
        if (e.stage == kAdsrAttack && e.level == 0) e.pending = 1;
        else { e.stage = kAdsrRelease; e.pending = 0; }
    }
    if (e.stage == kAdsrAttack) {
        if (e.level < 0x7eb851ec) return top(words[0]) ? host_attack_steps[top(words[0])] : 0x7fffffff;
        e.stage = kAdsrDecay;
    }
    if (e.stage == kAdsrDecay) {
        const i32 off = q31::add(e.level, -sustain);
        if (off > 0x147ae14 || off < -0x147ae14) {
            const i32 floor = host_decay_steps[1], factor = host_decay_steps[top(words[1])];
            const i32 target = q31::add(sustain, q31::multiply(off, per_block(factor > floor ? factor : floor)));
            return per_frame(q31::add(target, -e.level));
        }
        e.stage = kAdsrSustain;
    }
    if (e.stage == kAdsrSustain) {
        if (sustain <= 0x10624d && e.level <= 0x10624d) e.stage = kAdsrDone;
        else return per_frame(q31::add(sustain, -e.level) >> 2);
    }
    if (e.stage == kAdsrRelease) {
        if (e.level > 0x10624d) {
            const i32 step = per_frame(q31::add(q31::multiply(e.level, per_block(host_decay_steps[127 - top(words[3])])), -e.level));
            return step < 0 ? step : -1;
        }
        e.stage = kAdsrDone;
    }
    e.level = 0;
    return 0;
}
bool adsr_shape(DrumAmp& e, i32* output, const i32* amplitude, const i32* words, bool released) {
    const i32 step = adsr(e, words, released);
    const i32 first = q31::add(e.level, step);
    i32 last = first;
    for (u32 i = 1; i < block_frames; ++i) last = q31::add(last, step);
    if (e.stage == kAdsrDone || (first >= 0x7fff0000 && last >= 0x7fff0000)) {
        e.level = e.stage == kAdsrDone ? 0 : last;
        if (e.stage != kAdsrDone) return false;
        for (u32 i = 0; i < block_frames; ++i) output[i] = 0;
        return true;
    }
    i32 level = e.level;
    for (u32 i = 0; i < block_frames; ++i) {
        level = q31::add(level, step);
        if (level < 0) level = 0;
        output[i] = q31::multiply(q31::multiply(output[i], amplitude[i]), level);
    }
    e.level = level;
    return true;
}
}

typedef DrumKitVoice<kKitTrack, false> Kit;
u64 seed = 0x9e3779b97f4a7c15ull;
u32 next() {   // splitmix64
    u64 z = (seed += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return static_cast<u32>((z ^ (z >> 31)) >> 32);
}
u32 below(u32 n) { return next() % n; }
// The words' extremes and edges: each stage's thresholds, the tables' ends, out of range.
const i32 kEdges[] = {static_cast<i32>(0x80000000u), -1, 0, 1, 0x00ffffff, 0x01000000, 0x01ffffff, 0x10624c, 0x10624d,
                      0x10624e, 0x147ae14, 0x40000000, 0x7e000000, 0x7eb851eb, 0x7eb851ec, 0x7f000000, 0x7ffeffff,
                      0x7fff0000, 0x7fff0001, 0x7fffff00, 0x7ffffffe, 0x7fffffff};
i32 word() {
    switch (below(4)) {
    case 0: return kEdges[below(sizeof kEdges / sizeof kEdges[0])];
    case 1: return static_cast<i32>(below(128) << 24 | below(1u << 24));   // any setting
    case 2: return static_cast<i32>(below(32768) << 16);                    // as M2's page writes them
    default: return static_cast<i32>(next());
    }
}
// Stock's tables are not on the host: plausible ones (attack steps any size, per-frame decay
// factors near 1), with their extremes, drawn afresh for each table set.
void tables() {
    for (u32 i = 0; i < 128; ++i) {
        const u32 shape = below(5);
        host_attack_steps[i] = shape == 0 ? 0x7fffffff : shape == 1 ? 1 + static_cast<i32>(below(1u << 16))
                                                       : static_cast<i32>(next() >> (1 + below(30))) | 1;
        host_decay_steps[i] = shape == 0 ? 0x7fffffff : shape == 1 ? static_cast<i32>(next() >> 1)
                                                      : 0x7fffffff - static_cast<i32>(next() >> (4 + below(27)));
    }
    for (u32 i = 0; i < 64; ++i) host_fade_steps[i] = static_cast<i32>(next() >> 1);
}

int failures = 0;
u64 blocks = 0, stage_blocks[6], kept = 0, shaped = 0, silenced = 0, attack_releases = 0, long_notes = 0,
    negative_sustains = 0;
bool same(const DrumAmp& a, const DrumAmp& b) {
    return a.level == b.level && a.blocks == b.blocks && a.hold == b.hold && a.rise == b.rise && a.fall == b.fall &&
           a.started == b.started && a.fading == b.fading && a.stage == b.stage && a.pending == b.pending;
}
// The SDK's pass as the adapter calls it: the note-off in the hook's flag, which shape()
// takes and clears.
bool sdk_pass(Kit::State& s, i32* output, const i32* amplitude, const i32* words, bool released) {
    sdk_drum_released = released;
    const bool shaped = Kit::shape(s, output, amplitude, nullptr, nullptr, words);
    if (sdk_drum_released) ++failures;
    return shaped;
}
// The reference's words: a negative sustain as 0, as the SDK takes it.
bool reference_pass(DrumAmp& e, i32* output, const i32* amplitude, const i32* words, bool released) {
    const i32 taken[4] = {words[0], words[1], words[2] < 0 ? 0 : words[2], words[3]};
    if (words[2] < 0) ++negative_sustains;
    return reference::adsr_shape(e, output, amplitude, taken, released);
}
// One note: `length` blocks from its start with the track's words `from` (random without),
// the words changing now and then (`turns` in 1000 blocks), a note-off now and then (`offs`
// in 1000), as the track and the pads would.
void note(u32 length, u32 turns, u32 offs, bool off_first, const i32* from = nullptr) {
    i32 words[4] = {word(), word(), word(), word()};
    if (from) std::memcpy(words, from, sizeof words);
    Kit::State s;
    std::memset(&s, 0, sizeof s);
    Kit::start(s, false);
    DrumAmp old = s.amp;
    i32 output[block_frames], amplitude[block_frames], expect[block_frames];
    for (u32 b = 0; b < length && failures < 20; ++b) {
        if (below(1000) < turns) words[below(4)] = word();
        const bool released = (b == 0 && off_first) || below(1000) < offs;
        if (released && (old.stage == 0 || old.stage == reference::kAdsrAttack)) ++attack_releases;
        for (u32 i = 0; i < block_frames; ++i) {
            output[i] = expect[i] = static_cast<i32>(next());
            amplitude[i] = below(4) ? static_cast<i32>(next() >> 1) : 0x7fffffff;
        }
        const bool want = reference_pass(old, expect, amplitude, words, released);
        const bool got = sdk_pass(s, output, amplitude, words, released);
        ++blocks;
        ++stage_blocks[old.stage < 6 ? old.stage : 0];
        if (!want) ++kept;
        else if (old.stage == reference::kAdsrDone) ++silenced;
        else ++shaped;
        if (want != got || !same(old, s.amp) || std::memcmp(expect, output, sizeof output)) {
            if (++failures <= 10)
                std::printf("block %u: words %08x %08x %08x %08x released %d: answer %d/%d level %08x/%08x stage %u/%u\n",
                            b, words[0], words[1], words[2], words[3], released, want, got, old.level, s.amp.level,
                            old.stage, s.amp.stage);
            return;
        }
        if (old.stage == reference::kAdsrDone && below(2)) return;   // freed, mostly
    }
}

// A note-off in the note's first block, its release then turned to the lowest setting: the
// release waits (pending) through the attack and decay into a held full sustain, and is taken
// once the release is turned up again, with no note-off in that block.
void pending_note() {
    i32 words[4] = {0, 0, 0x7fff0000, 0x40000000};
    Kit::State s;
    std::memset(&s, 0, sizeof s);
    Kit::start(s, false);
    DrumAmp old = s.amp;
    i32 output[block_frames], amplitude[block_frames], expect[block_frames];
    for (u32 b = 0; b < 400; ++b) {
        if (b == 1) words[3] = 0;
        if (b == 300) words[3] = 0x40000000;
        for (u32 i = 0; i < block_frames; ++i) {
            output[i] = expect[i] = static_cast<i32>(next());
            amplitude[i] = 0x7fffffff;
        }
        const bool want = reference_pass(old, expect, amplitude, words, b == 0);
        const bool got = sdk_pass(s, output, amplitude, words, b == 0);
        if (b == 299 && (old.stage != reference::kAdsrSustain || !old.pending || want)) failures += 100;
        if (want != got || !same(old, s.amp) || std::memcmp(expect, output, sizeof output)) {
            if (++failures <= 10) std::printf("pending note, block %u: answer %d/%d stage %u/%u\n", b, want, got,
                                              old.stage, s.amp.stage);
            return;
        }
    }
}

int main() {
    // The block's last level against 63 saturating steps, for every first at or above
    // 0x7fff0000 and steps across the whole range, the held edges +-0x10000 most of all.
    for (i32 first = 0x7fff0000;; ++first) {
        for (u32 k = 0; k < 48; ++k) {
            const i32 step = k < 16 ? static_cast<i32>(k) * 2 - 16 + (k & 1 ? 0x10000 : -0x10000)
                           : k < 20 ? (k & 1 ? 0x7fffffff - static_cast<i32>(k & 2) : static_cast<i32>(0x80000000u) + static_cast<i32>(k & 2))
                           : k < 34 ? static_cast<i32>(next() >> (1 + below(31))) * (k & 1 ? 1 : -1)
                           : static_cast<i32>(next());
            i32 loop = first;
            for (u32 i = 1; i < block_frames; ++i) loop = q31::add(loop, step);
            const i32 closed = Kit::block_last(first, step);
            if ((loop >= 0x7fff0000) != (closed >= 0x7fff0000) || (loop >= 0x7fff0000 && loop != closed)) {
                if (++failures <= 10) std::printf("block_last(%08x, %08x): %08x, 63 steps %08x\n", first, step, closed, loop);
            }
        }
        if (first == 0x7fffffff) break;
    }
    for (u32 set = 0; set < 20 && failures < 20; ++set) {
        tables();
        // The kit's defaults (attack 0, decay 0, sustain full, release 0) and a full sustain
        // with a release, held long, a note-off or not.
        const i32 defaults[4] = {0, 0, 0x7fff0000, 0}, full[4] = {0, 0, 0x7fffffff, 0x40000000};
        note(5000, 0, 1, false, defaults);
        note(5000, 0, 1, false, full);
        // A negative sustain from the start, at the words' extremes.
        const i32 negative[4] = {0x7fffffff, 0x7f000000, static_cast<i32>(0x80000000u), 0x7fffffff},
                  just_below[4] = {0, 0x01000000, -1, 0};
        note(2000, 0, 5, false, negative);
        note(2000, 0, 0, false, just_below);
        pending_note();
        for (u32 n = 0; n < 300 && failures < 20; ++n) {
            const u32 kind = below(10);
            if (kind == 0) { ++long_notes; note(10000 + below(10000), below(3), below(2), false); }
            else note(1 + below(600), kind < 4 ? 0 : below(60), kind < 6 ? below(30) : below(3), below(8) == 0);
        }
    }
    std::printf("blocks %llu: kept %llu, shaped %llu, silenced %llu; per stage %llu/%llu/%llu/%llu/%llu; note-offs in the "
                "attack %llu; long notes %llu; negative sustains %llu; failures %d\n",
                (unsigned long long)blocks, (unsigned long long)kept, (unsigned long long)shaped,
                (unsigned long long)silenced, (unsigned long long)stage_blocks[1], (unsigned long long)stage_blocks[2],
                (unsigned long long)stage_blocks[3], (unsigned long long)stage_blocks[4], (unsigned long long)stage_blocks[5],
                (unsigned long long)attack_releases, (unsigned long long)long_notes,
                (unsigned long long)negative_sustains, failures);
    // Every path met: the adapter's pass, the envelope's, silence, each stage, note-offs in the attack.
    if (!kept || !shaped || !silenced || !attack_releases || !long_notes || !negative_sustains) return 2;
    for (u32 i = 1; i < 6; ++i) if (!stage_blocks[i]) return 3;
    return failures ? 1 : 0;
}
'''


class Validation(unittest.TestCase):
    def test_each_control_is_0_or_1_and_not_with_pad_mix(self):
        for key in ('padVolume', 'padRandom', 'ampEnvelope', 'trackEnvelope'):
            for value in (0, 1):
                validate_definition(kit(**{key: value}), 'drum')
            for value in (2, -1, True):
                with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                    validate_definition(kit(**{key: value}), 'drum')
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, 'without padMix'):
                validate_definition(kit(padMix=1, **{key: 1}), 'drum')
            validate_definition(kit(padMix=1, **{key: 0}), 'drum')
        for kind in ('synth', 'sample', 'effect'):
            with self.subTest(kind=kind), self.assertRaises(ValueError):
                definition = copy.deepcopy(fixture({'synth': 'probesynth', 'sample': 'probesample',
                                                    'effect': 'probefx'}[kind]).definition)
                definition['resources']['padVolume'] = 1
                validate_definition(definition, kind)

    def test_amp_and_track_envelope_are_both_m2(self):
        validate_definition(kit(ampEnvelope=1, trackEnvelope=0), 'drum')
        validate_definition(kit(padVolume=1, padRandom=1, trackEnvelope=1), 'drum')
        with self.assertRaisesRegex(ValueError, 'both M2'):
            validate_definition(kit(ampEnvelope=1, trackEnvelope=1), 'drum')

    def test_the_controls_need_sdk_1_23_and_the_fixture_kit_declares_it(self):
        from tooling.machines import machine_at
        self.assertEqual(KIT_CONTROLS_SDK, (1, 23))
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory) / 'probekit23'
            shutil.copytree(FOLDER / 'probekit23', folder)
            self.assertEqual(kit_controls(machine_at(folder)), 7)
            record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
            for version, ok in (('1.22', False), ('1.21', False), ('1.23', True)):
                record['sdk'] = version
                (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
                with self.subTest(version=version):
                    if ok:
                        machine_at(folder)
                    else:
                        with self.assertRaisesRegex(ValueError, 'drum-kit controls'):
                            machine_at(folder)


    def test_track_envelope_needs_sdk_1_44(self):
        from tooling.machines import SDK_VERSION, machine_at
        self.assertEqual(TRACK_ENVELOPE_SDK, (1, 44))
        self.assertGreaterEqual(SDK_VERSION, TRACK_ENVELOPE_SDK)
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory) / 'probekit23'
            shutil.copytree(FOLDER / 'probekit23', folder)
            definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
            definition['resources'].pop('ampEnvelope', None)
            definition['resources']['trackEnvelope'] = 1
            (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
            record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
            # The kit names its init preset's release: without it the template's 32767 would cut every hit.
            record['sdk'] = '1.44'
            (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, r'presetDefaults\.amp\.release'):
                machine_at(folder)
            record['presetDefaults'] = {'amp': {'attack': 0, 'decay': 0, 'sustain': 32767, 'release': 0}}
            for version, ok in (('1.23', False), ('1.43', False), ('1.44', True)):
                record['sdk'] = version
                (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
                with self.subTest(version=version):
                    if ok:
                        self.assertEqual(kit_controls(machine_at(folder)) & 12, 8)
                    else:
                        with self.assertRaisesRegex(ValueError, 'track envelope'):
                            machine_at(folder)
            # A kit preset of its own at the template's release builds, with a warning.
            (folder / 'presets').mkdir()
            amp = lambda release: {'attack': 0, 'decay': 0, 'sustain': 32767, 'release': release}
            for name, release in (('cuts', 32767), ('rings', 0)):
                (folder / 'presets' / (name + '.json')).write_text(json.dumps(
                    {'version': 4, 'platform': 'OP-XY', 'type': 'probekit23', 'engine': {'params': [16384] * 8},
                     'envelope': {'amp': amp(release)}, 'regions': []}), encoding='utf-8')
            record['presets'] = 'presets'
            (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                self.assertEqual(sorted(machine_at(folder).presets), ['cuts', 'rings'])
            self.assertIn('preset(s) cuts keep amp release 32767', stderr.getvalue())
            self.assertNotIn('rings', stderr.getvalue())
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                loaded = machine_at(folder)
            self.assertEqual(stderr.getvalue(), '')   # once a process
            # The init preset carries the kit's presetDefaults.amp, release 0 included.
            from tooling.adapters import default_preset
            self.assertEqual(default_preset(loaded)['envelope']['amp'], record['presetDefaults']['amp'])
            # Declared as 0 it still needs 1.44, as the other 1.44 options.
            definition['resources']['trackEnvelope'] = 0
            (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
            record['sdk'] = '1.43'
            (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'track envelope'):
                machine_at(folder)
        # A kit without trackEnvelope keeps its presets at 32767 without a word.
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory) / 'probekit23'
            shutil.copytree(FOLDER / 'probekit23', folder)
            (folder / 'presets').mkdir()
            (folder / 'presets' / 'cuts.json').write_text(json.dumps(
                {'version': 4, 'platform': 'OP-XY', 'type': 'probekit23', 'engine': {'params': [16384] * 8},
                 'envelope': {'amp': amp(32767)}, 'regions': []}), encoding='utf-8')
            record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
            record['presets'] = 'presets'
            (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                self.assertEqual(sorted(machine_at(folder).presets), ['cuts'])
            self.assertEqual(stderr.getvalue(), '')


class Generation(unittest.TestCase):
    def machine(self, sdk=(1, 23), **resources):
        definition = kit(**resources)
        definition['id'] = 'probe'
        return SimpleNamespace(kind='drum', definition=definition, prefix='probe', native_name='probe', sdk=sdk,
                               preset_defaults={}, id='probe')

    def test_a_kit_without_them_generates_the_adapter_it_had(self):
        # Its constants are 0, so DrumKitVoice.hpp's DrumKitVoice<0, ...> does nothing
        # and DrumKitState<0> is empty; the release build's package check compares objects.
        with tempfile.TemporaryDirectory() as directory:
            text = generate_voice(directory, self.machine(sdk=(1, 21))).read_text(encoding='utf-8')
        self.assertIn('const opxy::u32 kKitControls = 0;', text)
        self.assertIn('struct Slot : opxy::platform::DrumKitState<kKitControls> {', text)
        source = (PLATFORM / 'drum/DrumKitVoice.hpp').read_text(encoding='utf-8')
        self.assertIn('template <> struct DrumKitState<0> {};', source)
        for bits, resources in ((1, dict(padVolume=1)), (2, dict(padRandom=1)), (4, dict(ampEnvelope=1)),
                                (7, dict(padVolume=1, padRandom=1, ampEnvelope=1)), (8, dict(trackEnvelope=1)),
                                (11, dict(padVolume=1, padRandom=1, trackEnvelope=1))):
            with self.subTest(resources=resources), tempfile.TemporaryDirectory() as directory:
                text = generate_voice(directory, self.machine(**resources)).read_text(encoding='utf-8')
                self.assertIn(f'const opxy::u32 kKitControls = {bits};', text)

    def test_the_amp_defaults_are_the_kits_init_preset(self):
        m = self.machine(ampEnvelope=1)
        self.assertEqual(kit_amp_defaults(m), [128 << 16, 8192 << 16, 32767 << 16, 32767 << 16])
        m.preset_defaults = {'amp': {'attack': 0, 'sustain': 1000}}
        self.assertEqual(kit_amp_defaults(m), [0, 8192 << 16, 1000 << 16, 32767 << 16])

    def test_the_kit_table_lists_only_kits_with_them(self):
        plain, volume, amp = self.machine(), self.machine(padVolume=1), self.machine(ampEnvelope=1, padRandom=1)
        volume.prefix, amp.prefix = 'vol', 'amp'
        with tempfile.TemporaryDirectory() as directory:
            text = Path(generate_drum_callbacks(directory, [plain])).read_text(encoding='utf-8')
            self.assertIn('opxy::u32 sdk_drum_kit_count = 0;', text)
            text = Path(generate_drum_callbacks(directory, [plain, volume, amp])).read_text(encoding='utf-8')
        self.assertIn('    {vol_engine_id, 1, nullptr},\n    {amp_engine_id, 6, amp_amp},\n', text)
        self.assertIn('opxy::u32 sdk_drum_kit_count = 2;', text)
        self.assertIn('static const opxy::i32 amp_amp[] = {0x800000, 0x20000000, 0x7fff0000, 0x7fff0000};', text)

    def test_a_kit_screen_reads_its_cells_and_selected_key_only_when_it_has_them(self):
        def screen(**kwargs):
            m = self.machine(**kwargs)
            m.definition['id'] = 'probekit'
            with tempfile.TemporaryDirectory() as directory:
                return generate_screen(directory, m).read_text(encoding='utf-8')
        old = screen(sdk=(1, 21))
        self.assertIn('static const bool kit_controls = false;', old)
        self.assertIn('static const bool selected_key = false;', old)
        new = screen(padRandom=1)
        self.assertIn('static const bool kit_controls = true;', new)
        self.assertIn('static const bool selected_key = true;', new)
        # ampEnvelope has no Shift cell.
        self.assertIn('static const bool kit_controls = false;', screen(ampEnvelope=1))


class Adapter(unittest.TestCase):
    def run_kit(self, driver, **resources):
        definition = copy.deepcopy(fixture('probesynth').definition)
        definition['id'] = 'probe'
        definition['resources'].update(voiceBytes=4, voiceAlignment=4, voiceCapacity=4, sharedBytes=0, modelCount=12,
                                       **resources)
        machine = SimpleNamespace(kind='drum', definition=definition, prefix='probe', native_name='probe',
                                  sdk=(1, 23), preset_defaults={})
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            source = generate_voice(folder, machine)
            generated = source.read_text(encoding='utf-8')
            generated = (generated.replace('reinterpret_cast<const opxy::u32*>(opxy::platform::kPitchIncrements.pointer())', 'fixture_pitch')
                         .replace('reinterpret_cast<const opxy::i32*>(kStockAmplitude.pointer())', 'fixture_amplitude')
                         .replace('kTransport ? opxy::platform::audio_transport() : opxy::Transport()',
                                  'kTransport ? fixture_transport() : opxy::Transport()'))
            for native, double in FILTER_STOCK.items():
                generated = generated.replace(native, double)
            source.write_text(generated, encoding='utf-8')
            # The stock step tables, as the driver's doubles: the copy beside voice.cpp wins.
            (folder / 'DrumKitVoice.hpp').write_text(host_kit_header(self), encoding='utf-8')
            driver += 'opxy::Transport fixture_transport() { return opxy::Transport(); }\n'
            for name, content in (('core.h', CORE), ('engine.cpp', ENGINE), ('test.cpp', driver)):
                (folder / name).write_text(content, encoding='utf-8')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                       *('-I' + str(path) for path in (ROOT / 'sdk/include', *platform_files.INCLUDES, folder)),
                       str(folder / 'test.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_pad_volume_plays_each_marked_keys_level_ramped(self):
        self.run_kit(VOLUME_DRIVER, padVolume=1)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_pad_random_moves_each_hits_controls_by_its_keys_random(self):
        self.run_kit(RANDOM_DRIVER, padRandom=1)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_amp_envelope_shapes_each_note_and_a_retrigger_waits_out_the_cut(self):
        self.run_kit(AMP_DRIVER, ampEnvelope=1, chokeSameKey=1)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_track_envelope_shapes_every_note_by_the_tracks_adsr_and_is_neutral_at_its_defaults(self):
        self.run_kit(TRACK_DRIVER, trackEnvelope=1)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_track_envelope_plays_the_same_beside_the_other_controls(self):
        # The driver's keys carry no random, so padRandom leaves every value the same;
        # chokeSameKey's cut never meets the envelope's own freeing; and with the marked key's
        # level at 0 dB (word 7, Q27) padVolume leaves every sample the same, a finished note
        # included (it returns before the volume pass).
        at_0_db = TRACK_DRIVER.replace('    setup();\n', '    setup();\n    marked_key[7] = 1 << 27;\n', 1)
        self.assertNotEqual(at_0_db, TRACK_DRIVER)
        self.run_kit(at_0_db, trackEnvelope=1, padVolume=1, padRandom=1, chokeSameKey=1)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_track_envelope_hook_answers_0_for_such_a_kit_and_stocks_answer_otherwise(self):
        # DrumTrackEnvelope.cpp with stock's drum predicate as a host double (drum engines 4 and 9).
        source = (PLATFORM / 'drum/DrumTrackEnvelope.cpp').read_text(encoding='utf-8')
        native = 'stock<opxy::u32(opxy::u32)>(OPXY_STOCK(8d5b79f0))'
        self.assertEqual(source.count(native), 1)
        driver = source.replace(native, 'host_drum_predicate').replace(
            '#include "Stock.hpp"\n', 'opxy::u32 host_drum_predicate(opxy::u32 engine) { return engine == 4 || engine == 9; }\n') + r'''
namespace {
const opxy::platform::DrumKit kits[] = {
    {reinterpret_cast<const char*>(9), opxy::platform::kKitTrack | opxy::platform::kKitVolume, nullptr},
    {reinterpret_cast<const char*>(12), opxy::platform::kKitAmp, nullptr},
};
}
const opxy::platform::DrumKit* sdk_drum_kit(opxy::u32 engine) {
    for (const auto& kit : kits) if (kit.engine() == engine) return &kit;
    return nullptr;
}
int main() {
    if (sdk_track_envelope_drum(9) != 0) return 1;    // a trackEnvelope kit: as a synth
    if (sdk_track_envelope_drum(12) != 0) return 2;   // an ampEnvelope kit: stock's answer (not a drum here)
    if (sdk_track_envelope_drum(4) != 1) return 3;    // a stock drum engine: stock's answer
    if (sdk_track_envelope_drum(5) != 0) return 4;    // a synth: stock's answer
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'test.cpp').write_text(driver, encoding='utf-8')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                       *('-I' + str(path) for path in (ROOT / 'sdk/include', *platform_files.INCLUDES)),
                       str(folder / 'test.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class TrackEnvelopeEquivalence(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_track_envelope_pass_matches_its_first_form_bit_for_bit(self):
        """trackEnvelope's pass through shape() (its block's last level in one step, a held full sustain skipped)
        against the pass SDK 1.44 shipped (TRACK_EQUIVALENCE_DRIVER), on the host: randomised
        notes through every stage, the words' extremes, note-offs in the attack, long notes."""
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'DrumKitVoice.hpp').write_text(host_kit_header(self), encoding='utf-8')
            (folder / 'test.cpp').write_text(TRACK_EQUIVALENCE_DRIVER, encoding='utf-8')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                       *('-I' + str(path) for path in (folder, ROOT / 'sdk/include', *platform_files.INCLUDES)),
                       str(folder / 'test.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=300, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


@unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
class DeviceCompile(unittest.TestCase):
    def test_a_track_envelope_kit_compiles_links_and_hooks_its_m2_page(self):
        """sdk.py compile of the fixture kit as a trackEnvelope kit (its adapter, the profiling benchmark's track
        words, DrumTrackEnvelope.cpp) with the device compiler: both page hooks call the unit's entry, and the
        same kit with ampEnvelope links neither."""
        home = blackfin_compiler().parents[1]
        with tempfile.TemporaryDirectory() as directory:
            reports = {}
            for name, track in (('track', True), ('amp', False)):
                folder = Path(directory) / name / 'probekit23'
                shutil.copytree(FOLDER / 'probekit23', folder)
                if track:
                    definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
                    definition['resources'].pop('ampEnvelope', None)
                    definition['resources']['trackEnvelope'] = 1
                    (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
                    record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
                    record.update(sdk='1.44', presetDefaults={'amp': {'attack': 0, 'decay': 0, 'sustain': 32767,
                                                                      'release': 0}})
                    (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
                out = Path(directory) / name / 'out'
                hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
                result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--toolchain', str(home / 'bin'),
                                         '--compiler', str(home), '--profiling', 'on', '--machine', str(folder),
                                         '--out', str(out)], cwd=ROOT, capture_output=True, text=True, timeout=600, **hidden)
                self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
                reports[name] = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            track, amp = reports['track'], reports['amp']
            self.assertIn('sdk/drum_track_envelope.o', track['objects'])
            self.assertIn('track_envelope', track['services'])
            hooks = sorted((p['address'], p['symbol']) for p in track['patches'] if p.get('service') == 'track_envelope')
            self.assertEqual(hooks, [('0x8c0b127c', 'sdk_track_envelope_drum'), ('0x8d529384', 'sdk_track_envelope_drum')])
            self.assertTrue(all(p['after'] != p['before'] for p in track['patches'] if p.get('service') == 'track_envelope'))
            self.assertIn('amp_envelope', track['services'])   # the note-off hook it shares
            self.assertNotIn('sdk/drum_track_envelope.o', amp['objects'])
            self.assertNotIn('track_envelope', amp['services'])

class Services(unittest.TestCase):
    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Private stock input not supplied')
    def test_the_track_envelope_sites_call_stocks_drum_predicate(self):
        from tooling.firmware import absolute_target, decode_branch
        from tooling.formats import ldr, mapped_offset, sha
        from tooling.pipeline import config
        profile = config()
        stock = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(stock), profile['stock_sha256'])
        image = ldr(stock)
        sites = {p['address']: p for p in profile['patches'] if p.get('symbol') == 'sdk_track_envelope_drum'}
        self.assertEqual(sorted(sites), ['0x8c0b127c', '0x8d529384'])
        for address, patch in sites.items():
            site, length = int(address, 16), patch['length']
            offset = mapped_offset(image, site, length)
            self.assertEqual(offset, int(patch['file_offset'], 16), address)
            self.assertEqual(stock[offset:offset + length].hex(), patch['before'], address)
        long, short = sites['0x8c0b127c'], sites['0x8d529384']
        self.assertEqual(absolute_target(bytes.fromhex(long['before'])), 0x8d5b79f0)
        self.assertEqual(decode_branch(0x8d529384, bytes.fromhex(short['before'])), (0x8d5b79f0, True))
    def test_a_build_links_and_hooks_them_only_with_a_kit_declaring_them(self):
        from tooling.firmware import active_services, patch_active
        from tooling.native import KIT_CONTROLS_CALLS, UNIT_SERVICES, service_fallbacks, service_users
        from tooling.pipeline import config
        profile = config()
        self.assertEqual(UNIT_SERVICES['drum_kit_controls'], 'kit_controls')
        self.assertEqual(UNIT_SERVICES['drum_amp_envelope'], 'amp_envelope')
        hooks = [p for p in profile['patches'] if p.get('symbol') == 'sdk_drum_envelope_setup']
        self.assertEqual(len(hooks), 1)
        self.assertEqual(hooks[0]['service'], 'amp_envelope')
        old, new = fixture('probekit21'), fixture('probekit23')
        self.assertEqual(active_services(profile, service_users([old])) & {'kit_controls', 'amp_envelope'}, set())
        self.assertEqual(active_services(profile, service_users([new])) & {'kit_controls', 'amp_envelope'},
                         {'kit_controls', 'amp_envelope'})
        self.assertFalse(patch_active(hooks[0], active_services(profile, service_users([old]))))
        # trackEnvelope: the note-off hook too, and M2's page choice with the envelope page's
        # tabs, both stock's drum test, only with such a kit.
        self.assertEqual(UNIT_SERVICES['drum_track_envelope'], 'track_envelope')
        pages = [p for p in profile['patches'] if p.get('symbol') == 'sdk_track_envelope_drum']
        self.assertEqual([(p['address'], p['length'], p['service'], p['call']) for p in pages],
                         [('0x8c0b127c', 8, 'track_envelope', True), ('0x8d529384', 4, 'track_envelope', True)])
        track = SimpleNamespace(**vars(new))
        track.definition = copy.deepcopy(new.definition)
        resources = track.definition['resources']
        resources.pop('ampEnvelope', None)
        resources.pop('chokeSameKey', None)
        resources['trackEnvelope'] = 1
        self.assertEqual(active_services(profile, service_users([track])) & {'kit_controls', 'amp_envelope', 'track_envelope'},
                         {'kit_controls', 'amp_envelope', 'track_envelope'})
        self.assertNotIn('track_envelope', active_services(profile, service_users([new])))
        self.assertEqual(service_fallbacks({'kit_controls'})['kit_controls'], dict.fromkeys(KIT_CONTROLS_CALLS, 'kit_absent'))
        # Every entry point the shared units call has its fallback.
        shared = ''.join((PLATFORM / platform_files.relative(name)).read_text(encoding='utf-8')
                         for name in ('DrumValues.hpp', 'DrumSynthesisStock.cpp', 'SampleCache.cpp'))
        header = (PLATFORM / 'drum/DrumKitControls.hpp').read_text(encoding='utf-8')
        called = {name for name in ('sdk_drum_kit_unpack', 'sdk_drum_kit_keeps', 'sdk_drum_kit_setup', 'sdk_drum_kit_edit',
                                    'sdk_drum_amp_tick', 'sdk_drum_kit_readout', 'sdk_drum_kit')
                  if name + '(' in shared or (name == 'sdk_drum_kit_keeps' and 'drum_kit_keep(' in shared)}
        self.assertEqual(called, set(KIT_CONTROLS_CALLS))
        for name in KIT_CONTROLS_CALLS:
            self.assertIn(f'__asm__("{name}")', header)

    def test_only_a_build_with_such_a_kit_compiles_the_shared_units_with_the_define(self):
        source = (ROOT / 'tooling/native/units.py').read_text(encoding='utf-8')
        source += (ROOT / 'tooling/native/compile.py').read_text(encoding='utf-8')
        self.assertIn("services = active_services(profile, service_users(machines))", source)
        self.assertIn("kit = 'kit_controls' in services or 'kit_controls' in site_features()", source)
        self.assertIn('defines = (KIT_CONTROLS_DEFINE,) if kit else ()', source)
        self.assertIn('paths = includes(m)', source)
        self.assertIn("source, obj, paths, own_unit_defines(m),", source)
        # A machine's own units never see it: they take their own machine's defines alone.
        from tooling import native
        from machine_fixtures import fixture
        for name in ('probesynth', 'probekit23', 'probekit25', 'probesample', 'probefx', 'probepads'):
            self.assertNotIn(native.KIT_CONTROLS_DEFINE, native.own_unit_defines(fixture(name)))
        for name in ('DrumValues.hpp', 'DrumSynthesisStock.cpp', 'SampleCache.cpp'):
            text = (PLATFORM / platform_files.relative(name)).read_text(encoding='utf-8')
            self.assertIn('#if OPXY_KIT_CONTROLS', text)


if __name__ == '__main__':
    unittest.main()
