/// @file
/// @brief A slot from its file to a running machine: loaded, registered, shown in the tables,
/// activated and stopped.
#pragma once

#include "../runtime/Barrier.hpp"
#include "LoadBytes.hpp"
#include "LoadCrash.hpp"
#include "LoadFile.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadOnChip.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"

namespace {
/// The audio processor's start: tidy the folders, read the plan and register every slot.
void loadAll()
{
    logRoom();
    startLog();
    makeFolder(kLogs);
    tidy(kFolder, false);
    tidy(kModules, true);
    crashRegister();
    if (readContract()) {
        for (u32 k = 0; k < slot_count; ++k) {
            registerSlot(k);
        }
        emit(put(0, "heap prepared=", heapUsed()));
    }
    prepared_at = sdk_voice_ticks();
    opxy::platform::barrier();
    prepared = true;
}

/// Whether a pattern of an instrument track or the CV track names the engine (abi: projects).
/// @param project The project's data.
/// @param engine The engine number.
/// @return Whether one does.
bool uses(const unsigned char* project, u32 engine)
{
    for (u32 track = 0; track < 12; ++track) {
        if (track >= 8 && track != 11) {
            continue;
        }
        const unsigned char* base = project + 0xd7c + static_cast<Address>(track * 0x53f44);
        u32 patterns = *reinterpret_cast<const u32*>(base + 0x53f40);
        if (patterns > 16) {
            patterns = 16;
        }
        for (u32 k = 0; k < patterns; ++k) {
            if (*reinterpret_cast<const u32*>(base + static_cast<Address>(k * 0x53f4) + 0x18) ==
                engine) {
                return true;
            }
        }
    }
    return false;
}
} // namespace
