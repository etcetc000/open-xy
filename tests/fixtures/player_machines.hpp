// The players a fixture's firmware holds, by machine ID and type, as PlayerMachines.cpp answers the
// project companion: PLAYERS="id:type,id:type..." in the environment; none without it (a build without
// players, whose sdk_player_machine is kit_absent). LOADER=1: a loader answers for the mods it lacks
// (loadable/LoadMissing.hpp), with 0x10020 for the first, 0x10021 for the next...; without it, kit_absent.
#pragma once
#include <cstdlib>
#include <cstring>
#include <opxy/types.hpp>

extern "C" const char* sdk_player_machine(opxy::u32* index, opxy::u32* type) __asm__("sdk_player_machine");
const char* sdk_player_machine(opxy::u32* index, opxy::u32* type) {
    static char ids[32][64];
    static opxy::u32 types[32];
    static int count = -1;
    if (count < 0) {
        count = 0;
        const char* at = std::getenv("PLAYERS");
        while (at && *at && count < 32) {
            const char* colon = std::strchr(at, ':');
            if (!colon || colon - at > 63) std::abort();
            std::memcpy(ids[count], at, static_cast<std::size_t>(colon - at));
            ids[count][colon - at] = 0;
            char* end = nullptr;
            types[count++] = static_cast<opxy::u32>(std::strtoul(colon + 1, &end, 10));
            at = *end == ',' ? end + 1 : end;
        }
    }
    if (*index >= static_cast<opxy::u32>(count)) return nullptr;
    *type = types[*index];
    return ids[(*index)++];
}

extern "C" opxy::u32 sdkLoaderNumber(opxy::u32 pool, const char* id) __asm__("sdk_loader_number");
opxy::u32 sdkLoaderNumber(opxy::u32 pool, const char* id) {
    static struct { opxy::u32 pool; char id[64]; } missing[32];
    static opxy::u32 count;
    if (!std::getenv("LOADER")) return 0;
    opxy::u32 k = 0;
    while (k < count && (missing[k].pool != pool || std::strcmp(missing[k].id, id))) ++k;
    if (k == 32 || std::strlen(id) > 63) std::abort();
    if (k == count) {
        ++count;
        missing[k].pool = pool;
        std::strcpy(missing[k].id, id);
    }
    return 0x10020 + k;
}
// What a number no companion lists means: engine 200 is oldsynth's in state.json.
extern "C" opxy::u32 sdkLoaderUnlisted(opxy::u32 pool, opxy::u32 number) __asm__("sdk_loader_unlisted");
opxy::u32 sdkLoaderUnlisted(opxy::u32 pool, opxy::u32 number) {
    return pool == 0 && number == 200 ? sdkLoaderNumber(pool, "oldsynth") : 0;
}
