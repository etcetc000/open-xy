// Sequencer-side ownership for cross-track player notes. A long-lived instance
// belongs to the routing service, outside the per-player objects rebuilt by stock.
// The endpoint supplies its current receiver generation (0 means unavailable),
// takes an attack, and handles the last release. Calls are serialized and endpoint
// callbacks must not re-enter this service. Scheduling belongs to the caller.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform {
struct PlayerHandoff {
    u32 serial;
    u8 source, slot;
};

enum class HandoffAttack { join, retrigger };

class PlayerHandoffs {
    static constexpr unsigned tracks = 8, slots = 32;
    struct Gate {
        u32 serial;
        u8 target, pitch;
        bool active;
    };
    Gate gates[tracks][slots] = {};
    // Up to seven other tracks may each hold 32 gates on one destination pitch.
    u8 holds[tracks][128] = {};
    u32 epochs[tracks] = {};
    u32 local_keys[tracks][4] = {};

    bool local_held(u32 track, u32 pitch) const {
        return (local_keys[track][pitch / 32] & (1u << (pitch % 32))) != 0;
    }

    void forget_receiver(u32 target, u32 epoch) {
        for (auto& sender : gates)
            for (auto& gate : sender)
                if (gate.active && gate.target == target) gate.active = false;
        for (auto& count : holds[target]) count = 0;
        for (auto& bits : local_keys[target]) bits = 0;
        epochs[target] = epoch;
    }
    template<class Endpoints> bool receiver_present(Endpoints& ports, u32 target) {
        const u32 epoch = ports.generation(target);
        if (epoch != epochs[target]) forget_receiver(target, epoch);
        return epoch != 0;
    }
public:
    // The adapter routes direct keyboard/sequencer input through these two
    // methods as well. A physical retrigger still reaches the local player.
    template<class Endpoints> bool local_on(Endpoints& ports, u32 track, u32 pitch, u32 velocity) {
        if (track >= tracks || pitch > 127 || !velocity || velocity > 127 ||
            !receiver_present(ports, track) || !ports.attack(track, pitch, velocity)) return false;
        local_keys[track][pitch / 32] |= 1u << (pitch % 32);
        return true;
    }

    template<class Endpoints> void local_off(Endpoints& ports, u32 track, u32 pitch) {
        if (track >= tracks || pitch > 127 || !receiver_present(ports, track) ||
            !local_held(track, pitch)) return;
        local_keys[track][pitch / 32] &= ~(1u << (pitch % 32));
        if (!holds[track][pitch]) ports.release(track, pitch);
    }

    // The returned token belongs to source. Zero serial means declined. A
    // repeated pitch normally joins the existing gate. For a later attack the
    // caller may request a retrigger. A declined attack must preserve any
    // sounding note; the service only adds ownership after acceptance.
    template<class Endpoints> PlayerHandoff open(Endpoints& ports, u32 source, u32 target,
                                                  u32 pitch, u32 velocity,
                                                  HandoffAttack mode = HandoffAttack::join) {
        if (source >= tracks || target >= tracks || target == source ||
            pitch > 127 || !velocity || velocity > 127) return {};
        if (!receiver_present(ports, target)) return {};
        for (u8 slot = 0; slot < slots; ++slot) {
            Gate& gate = gates[source][slot];
            // Retire an exhausted serial so that an ancient release cannot alias.
            if (gate.active || gate.serial == 0xffffffffu) continue;
            u8& count = holds[target][pitch];
            if (((!count && !local_held(target, pitch)) || mode == HandoffAttack::retrigger) &&
                !ports.attack(target, pitch, velocity)) return {};
            gate.target = static_cast<u8>(target);
            gate.pitch = static_cast<u8>(pitch);
            gate.active = true;
            ++count;
            return {++gate.serial, static_cast<u8>(source), slot};
        }
        return {};
    }

    template<class Endpoints> void close(Endpoints& ports, u32 source, PlayerHandoff token) {
        if (source >= tracks || token.source != source || !token.serial || token.slot >= slots) return;
        Gate& gate = gates[source][token.slot];
        if (!gate.active || gate.serial != token.serial) return;
        const u32 target = gate.target;
        const u32 epoch = ports.generation(target);
        if (epoch != epochs[target]) {
            forget_receiver(target, epoch);
            return;
        }
        gate.active = false;
        if (--holds[target][gate.pitch] == 0 && !local_held(target, gate.pitch))
            ports.release(target, gate.pitch);
    }

    // Before removing a sender, surrender only its outgoing gates. The owner
    // of a rebuilt receiver must publish a fresh generation before reuse.
    template<class Endpoints> void clear_sender(Endpoints& ports, u32 source) {
        if (source >= tracks) return;
        for (u8 i = 0; i < slots; ++i)
            if (gates[source][i].active) close(ports, source, {gates[source][i].serial, static_cast<u8>(source), i});
    }
    // On the sequencer, discard every incoming gate to a retired receiver
    // before relinquishing any sender. Rebuilding several slots together must
    // never deliver an old release to a replacement. Stock silences the retired
    // receivers themselves. A forced reset may retain the same generation.
    template<class Endpoints> void retire(Endpoints& ports, u32 changed) {
        for (u32 track=0; track<tracks; ++track)
            if (changed & (1u<<track)) forget_receiver(track, ports.generation(track));
        for (u32 track=0; track<tracks; ++track)
            if (changed & (1u<<track)) clear_sender(ports, track);
    }

};
}}
