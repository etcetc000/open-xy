// What a load makes of a project: the real units, and a stock reader that fills a project buffer of stock's
// layout with the patterns the command line gives, or fails.
// project_load <path> <deserialize result> [<track>:<number>,<number>...]...
// prints each given track's pattern numbers after the load, as signed integers.
// and on stderr what the numbers meant (sdk_companion_outcome) and whether something was left out.
// p<track>:<type>,<type>... gives the track's patterns' player types (pattern + 0x34), printed
// after the load as p<track>:...; s<track>:<pattern> selects the track's pattern in the current
// scene (scene 3). PLAYERS (player_machines.hpp) names this firmware's players.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "project_stock.hpp"
#ifdef OPXY_MULTI_LFO
#define OPXY_MULTI_LFO_ROOM
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
void opxy::platform::multi_lfo::readAudioFront(opxy::u32, Settings& out) { out = {}; }
// The copies' B3 transport: counted, not sent.
namespace { opxy::u32 lfo_messages; }
void opxy::platform::multi_lfo::send(opxy::u32, opxy::i32) { ++lfo_messages; }
// Stock's LFO storage: nothing shows another LFO here.
void opxy::platform::multi_lfo::readStock(opxy::u32, Settings&) { __builtin_trap(); }
void opxy::platform::multi_lfo::loadStock(opxy::u32, const Settings&) { __builtin_trap(); }
#endif

#include "player_machines.hpp"
#include "project_master.hpp"

using opxy::platform::Address;

namespace {
const opxy::u32 kProjectBytes = 0x54076c;
const opxy::u32 kTrack = 0x53f44, kPattern = 0x53f4;
unsigned char* project;
int tracks;
char** specs;
unsigned deserialize_result;

opxy::u32* field(unsigned track, unsigned pattern) {
    return reinterpret_cast<opxy::u32*>(project + 0xd7c + track * kTrack + pattern * kPattern + 0x18);
}
opxy::u32* count(unsigned track) { return reinterpret_cast<opxy::u32*>(project + 0xd7c + track * kTrack + 0x53f40); }
opxy::u32* player_type(unsigned track, unsigned pattern) {
    return reinterpret_cast<opxy::u32*>(project + 0xd7c + track * kTrack + pattern * kPattern + 0x34);
}
const unsigned kScene = 3;
opxy::u32 read_project(void*, std::FILE*) {
    project[6] = kScene;
    for (int i = 0; i < tracks; ++i) {
        char* spec = specs[i];
        if (*spec == 'p') {
            const unsigned track = static_cast<unsigned>(std::strtoul(spec + 1, &spec, 10));
            unsigned patterns = 0;
            while (*spec == ':' || *spec == ',') *player_type(track, patterns++) = static_cast<opxy::u32>(std::strtol(spec + 1, &spec, 10));
            if (*count(track) < patterns) *count(track) = patterns;
            continue;
        }
        if (*spec == 's') {
            const unsigned track = static_cast<unsigned>(std::strtoul(spec + 1, &spec, 10));
            project[0x98 + kScene * 33 + track] = static_cast<unsigned char>(std::strtoul(spec + 1, nullptr, 10));
            continue;
        }
        const unsigned track = static_cast<unsigned>(std::strtoul(spec, &spec, 10));
        unsigned patterns = 0;
        while (*spec == ':' || *spec == ',') *field(track, patterns++) = static_cast<opxy::u32>(std::strtol(spec + 1, &spec, 10));
        *count(track) = patterns;
    }
    return deserialize_result;
}
const char* number(unsigned n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
}

// This firmware: karplus renumbered, pingpong kept, fm2op where the saving firmware had
// timestretch, ringmod at an effect number equal to karplus's old engine number. A test
// may give another firmware's table instead (-DCOMPANION_ROWS=<rows.hpp>, the same rows).
static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {
#ifdef COMPANION_ROWS
#include COMPANION_ROWS
#else
    {"fm2op", number(35), number(60), false},
    {"karplus", number(41), number(90), false},
    {"macroosc", number(36), number(61), false},
    {"pingpong", number(40), number(21), true},
    {"ringmod", number(36), number(21), true},
    {"skipped", number(0), number(0), false},  // a kit machine left out of the selection
#endif
    {nullptr, nullptr, nullptr, false}
};
const opxy::platform::CompanionMachine* sdk_companion_machines = sdk_companion_machines_rows;

Address opxy::platform::host_stock_address(Address address) {
    if (const Address at = project_stock::at(address)) return at;
    std::abort();
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    project_stock::read = read_project;
    deserialize_result = static_cast<unsigned>(std::atoi(argv[2]));
    const bool master=argc>3 && (std::strcmp(argv[3],"master")==0 || std::strcmp(argv[3],"master-multi")==0 || std::strncmp(argv[3],"master-two",10)==0);
    if(master)opxy::platform::master_filter::test_enable(512);
    const bool multi=master && std::strcmp(argv[3],"master-multi")==0;
    if(multi)opxy::platform::master_filter::test_parameter_count=5;
    const bool two=master && std::strncmp(argv[3],"master-two",10)==0;
    if(two){opxy::platform::master_filter::test_second=true;
        opxy::platform::master_filter::test_reverse=std::strcmp(argv[3],"master-two-reverse")==0;}
    // lfo: print the LFOs the GUI tick takes from this load: the one shown, then
    // each slot's LFO and settings.
    const bool lfo = !master && argc > 3 && std::strcmp(argv[3], "lfo") == 0;
    tracks = argc - 3 - (master || lfo ? 1 : 0);
    specs = argv + 3 + (master || lfo ? 1 : 0);

    // Keep the simulated 32-bit project ID nonzero when a host allocation
    // lands exactly on a 4 GiB boundary; zero is the runtime's absent-project ID.
    auto* allocation = static_cast<unsigned char*>(std::calloc(kProjectBytes + 16, 1));
    if (!allocation) return 2;
    project = allocation + (static_cast<opxy::u32>(reinterpret_cast<Address>(allocation)) ? 0 : 16);
    if (sdkProjectLoad(project, argv[1]) != deserialize_result) return 1;
#ifdef OPXY_MULTI_LFO
    if (lfo) {
        namespace multi_lfo = opxy::platform::multi_lfo;
        // Copies a previous project held: the load replaces them.
        multi_lfo::Settings stale = {1, 0, {1, 1, 1, 1, 1, 1, 1, 1}};
        multi_lfo::testView.project = project;
        multi_lfo::set(0, 0, stale);
        multi_lfo::tick();
        for (opxy::u32 t = 0; t < multi_lfo::tracks; ++t) {
            if (multi_lfo::shown(t)) std::printf("show:%u,%u\n", t, multi_lfo::shown(t));
            for (opxy::u32 c = 0; c < multi_lfo::copies; ++c) {
                const multi_lfo::Settings& s = multi_lfo::get(t, c);
                if (!s.on && !s.type && !s.words[0]) continue;
                std::printf("lfo:%u,%u,%u,%u,%u", t, c, multi_lfo::holder(t, c), s.on, s.type);
                for (opxy::u32 i = 0; i < multi_lfo::words; ++i) std::printf(",%d", s.words[i]);
                std::printf("\n");
            }
        }
    }
#endif

    std::fprintf(stderr, "companion=%u%s\n", static_cast<unsigned>(sdk_companion_outcome),
                 opxy::platform::project_file::sections.leftOut ? " left-out" : "");
    for (int i = 0; i < tracks; ++i) {
        if (specs[i][0] == 's') continue;
        const bool players = specs[i][0] == 'p';
        const unsigned track = static_cast<unsigned>(std::strtoul(specs[i] + (players ? 1 : 0), nullptr, 10));
        std::printf(players ? "p%u:" : "%u:", track);
        for (unsigned k = 0; k < *count(track); ++k)
            std::printf(k ? ",%d" : "%d", static_cast<int>(players ? *player_type(track, k) : *field(track, k)));
        std::printf("\n");
    }
    if(master) {
        const auto id=static_cast<opxy::u32>(reinterpret_cast<Address>(project));
        if(multi || two) {
            const auto state=opxy::platform::master_filter::restore_state(id);
            std::printf("parameters:%u",state.type);
            for(unsigned i=0;i<5;++i)std::printf(",%d",state.values[i]);
            std::printf("\n");std::free(allocation);return 0;
        }
        const auto restored=opxy::platform::master_filter::restore_state(id);
        const auto packet=(restored.type<<30)|(static_cast<opxy::u32>(restored.values[0])>>21);
        const auto defaults=opxy::platform::master_filter::restore_state(id);
        const auto consumed=(defaults.type<<30)|(static_cast<opxy::u32>(defaults.values[0])>>21);
        std::printf("master:%u,%u\n",packet,consumed);
    }
    std::free(allocation);
    return 0;
}
