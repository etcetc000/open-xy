// Dev mod: the device side of opxy-dev (README.md). It answers the computer's requests over USB MIDI.
#include <opxy/extension.hpp>
#include "pattern.hpp"
#include "remote.hpp"
#include "screen.hpp"
#include "state.hpp"

namespace opxy { namespace extensions { namespace opxy_dev {
namespace {
template <class Function> Function* function(u32 address) {
    return reinterpret_cast<Function*>(static_cast<__UINTPTR_TYPE__>(address));
}
template <class T> T* data(u32 address) { return reinterpret_cast<T*>(static_cast<__UINTPTR_TYPE__>(address)); }
const u8* at(u32 address) { return data<const u8>(address); }

// Stock's own test (8d57efb8): the type of the track's player object (0x84efc768 + 4 * track) when stock has
// built it, else the type the project stores (8d586298). Unlike stock's, it builds no player.
u32 player_type(u32 track) {
    const u32 player = data<const volatile u32>(0x84efc768)[track];
    if (!player) return function<u32(u32)>(0x8d586298)(track);
    return function<u32(u32)>(load(at(load(at(player)) + 8)))(player);
}

// The project screen's name: 8d4e19d8 builds a string the caller frees with stock's delete (8d4d2910).
u32 project_name(char* out, u32 most) {
    StockString name;
    function<void(StockString*)>(0x8d4e19d8)(&name);
    const char* text = characters(name);
    u32 n = 0;
    for (; n < most && n < name.length && text[n]; ++n) out[n] = text[n];
    if (name.capacity >= 16) function<void(u32)>(0x8d4d2910)(load(reinterpret_cast<const u8*>(name.text)));
    return n;
}
}

// Constant addresses only: the stock loader runs no static constructors.
Stock stock = {
    reinterpret_cast<volatile u8* const*>(0x840706cc),
    reinterpret_cast<const volatile u8*>(0x840a0534),
    reinterpret_cast<const volatile u32*>(0x8400b9d0),
    reinterpret_cast<const volatile u32*>(0x080238bc),
    reinterpret_cast<const volatile u32*>(0x0801eae4),
    reinterpret_cast<const volatile u8*>(0x0803be9c),
    reinterpret_cast<const volatile u16*>(0x08037bb6),
    reinterpret_cast<const u8* (*)(u32)>(0x8d587708),
    reinterpret_cast<u32 (*)(u32)>(0x8d50534e),
    reinterpret_cast<const char* (*)(u32)>(0x8d505334),
    reinterpret_cast<u32 (*)(u32)>(0x8d5052fc),
    reinterpret_cast<const char* (*)(u32)>(0x8d5052ac),
    player_type,
    reinterpret_cast<const char* (*)(u32)>(0x8d5bddd8),
    project_name,
    reinterpret_cast<const u8*>(0x0801f0ec),
    at,
    reinterpret_cast<void (*)(u32)>(0x8d4df5f4),
    reinterpret_cast<const volatile u32*>(0x840a0524),
    reinterpret_cast<void (*)(u32, u32)>(0x8d585c34),
};

Transport transport;

namespace {
u8 answer[host_reply_bytes];

void context(const Context& now) {
    transport.seen = true;
    transport.playing = now.playing;
    transport.pattern = now.recording.pattern;
}

void host_message(const HostMessage& message, const HostServices& services) {
    u32 bytes = 0;
    if (message.type == screen_type) bytes = screen_answer(services.screen(), message.payload, message.bytes, answer);
    else if (message.type == remote_type) bytes = remote_answer(message.payload, message.bytes, answer);
    else if (message.type == state_type) bytes = state_answer(message.payload, message.bytes, answer);
    else if (message.type == pattern_type) bytes = pattern_answer(message.payload, message.bytes, answer);
    if (bytes) services.reply(message.type, answer, bytes);
}
}
extern constexpr Hooks hooks = Hooks().with_context(context).with_host_message(host_message);
}}}
