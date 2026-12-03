#include <player_handoffs.hpp>
#include <cstdio>
#include <cstdlib>
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
using namespace opxy;
using namespace opxy::platform;

struct Endpoints {
    u32 epoch = 1, attacks = 0, releases = 0, velocity = 0;
    bool accept = true, sounding = false;
    u32 generation(u32 track) const { require(track == 7); return epoch; }
    bool attack(u32, u32 pitch, u32 vel) {
        require(pitch == 60);
        if (!accept) return false;
        ++attacks;
        velocity = vel;
        sounding = true;
        return true;
    }
    void release(u32, u32 pitch) {
        require(pitch == 60 && sounding);
        sounding = false;
        ++releases;
    }
};
int main() {
    PlayerHandoffs routing;
    Endpoints ports;
    for (u32 first = 0; first < 2; ++first) {
        auto a = routing.open(ports, 0, 7, 60, 110);
        auto b = routing.open(ports, 1, 7, 60, 42);
        require(a.serial && b.serial && ports.velocity == 110);
        routing.close(ports, 0, b); // Same slot and serial on different senders.
        routing.clear_sender(ports, first);
        require(ports.sounding);
        routing.close(ports, 1-first, first ? a : b);
        require(!ports.sounding);
    }
    auto old = routing.open(ports, 0, 7, 60, 1);
    ++ports.epoch;
    ports.sounding = false;  // stock has replaced the receiver in the same slot
    auto fresh = routing.open(ports, 1, 7, 60, 127);
    require(fresh.serial && ports.velocity == 127);
    routing.close(ports, 0, old);
    require(ports.sounding);
    routing.close(ports, 1, fresh);
    routing.close(ports, 1, fresh);
    require(!ports.sounding && ports.releases == 3);

    require(routing.local_on(ports, 7, 60, 65));
    auto joined = routing.open(ports, 0, 7, 60, 30);
    require(joined.serial && ports.velocity == 65);
    routing.close(ports, 0, joined);
    require(ports.sounding);
    routing.local_off(ports, 7, 60);
    require(!ports.sounding);
    joined = routing.open(ports, 0, 7, 60, 78);
    require(routing.local_on(ports, 7, 60, 92));
    routing.local_off(ports, 7, 60);
    require(ports.sounding);
    routing.close(ports, 0, joined);
    require(!ports.sounding);

    auto sustained = routing.open(ports, 0, 7, 60, 75);
    ports.accept = false;
    require(!routing.open(ports, 1, 7, 60, 92, HandoffAttack::retrigger).serial);
    require(ports.sounding && ports.velocity == 75);
    ports.accept = true;
    auto later = routing.open(ports, 1, 7, 60, 92, HandoffAttack::retrigger);
    require(later.serial && ports.velocity == 92);
    routing.close(ports, 0, sustained);
    require(ports.sounding);
    routing.close(ports, 1, later);
    require(!ports.sounding);

    ports.accept = false;
    require(!routing.open(ports, 0, 7, 60, 100).serial);
    ports.accept = true;
    ports.epoch = 0;
    require(!routing.open(ports, 0, 7, 60, 100).serial);
    ++ports.epoch;
    require(!routing.open(ports, 7, 7, 60, 100).serial);
    require(!routing.open(ports, 8, 7, 60, 100).serial);
    require(!routing.open(ports, 0, 8, 60, 100).serial);
    require(!routing.open(ports, 0, 7, 128, 100).serial);
    require(!routing.open(ports, 0, 7, 60, 0).serial);
    require(!routing.open(ports, 0, 7, 60, 128).serial);

    const u32 before = ports.attacks;
    for (u32 sender = 0; sender < 7; ++sender) {
        for (u32 i = 0; i < 32; ++i) require(routing.open(ports, sender, 7, 60, 96).serial);
        require(!routing.open(ports, sender, 7, 60, 96).serial);
    }
    require(ports.attacks == before + 1);
    for (u32 sender = 0; sender < 7; ++sender) {
        routing.clear_sender(ports, sender);
        require(ports.sounding == (sender < 6));
    }
    auto first = routing.open(ports, 3, 7, 60, 70);
    routing.close(ports, 3, first);
    auto second = routing.open(ports, 3, 7, 60, 90);
    require(first.slot == second.slot && first.serial != second.serial);
    routing.close(ports, 3, first);
    require(ports.sounding);
    routing.close(ports, 3, second);
    require(!ports.sounding);
}
