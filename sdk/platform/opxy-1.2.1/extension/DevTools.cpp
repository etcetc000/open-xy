/// @file

// The dev_tools capability (docs/dev-tools.md): a program on the computer reads the screen and the
// OS's state, presses keys and selects patterns over USB MIDI. The MIDI command handler's update
// (8d5774b8) takes each te-serial frame off its queue and passes every type it does not switch on
// itself to the common dispatcher (8d5aeb58). The hook replaces that call: the four types below,
// which stock has no handler for, are answered here, and every other frame goes to stock as before
// (docs/abi-1.2.1.md, "Developer tools"). It runs in the GUI main loop, just before the controller
// update.
#include "../runtime/Stock.hpp"

extern "C" {
/// @brief Answer a developer request and pass any other frame to stock's dispatcher.
/// @param handler Stock's MIDI command handler.
/// @param frame Received frame: route, number, type, payload length, payload.
void hookDevToolsMessage(opxy::u32 handler,
                         const unsigned char* frame) __asm__("sdk_dev_tools_message");
}

namespace opxy {
namespace platform {
namespace devtools {
namespace {
/// Request types. Each answer has its request's type.
enum class Request : u8 {
    Screen = 0xd0,  ///< See screenAnswer.
    Remote = 0xd1,  ///< See remoteAnswer.
    State = 0xd2,   ///< See stateAnswer.
    Pattern = 0xd3, ///< See patternAnswer.
};

/// (handler, frame): the common dispatcher.
OPXY_STOCK_AT(kDispatch, 8d5aeb58);
/// Offset of the handler's link, as stock's own replies pass it.
const u32 kLink = 4;
/// Most payload bytes in an answer: the OS's MIDI output drops a longer frame.
const u32 kAnswerBytes = 248;

/// One frame as the link sends it.
struct Frame {
    u8 route;                 ///< 0: the link fills in its reply route.
    u8 number;                ///< The link counts it.
    u8 type;                  ///< The request's type.
    u8 bytes;                 ///< Payload length.
    u8 payload[kAnswerBytes]; ///< The answer.
};
/// The answer being built and sent.
Frame out;

/// @brief Store a little-endian number.
/// @param to First byte, of any alignment.
/// @param value Number to store.
/// @param bytes Its length, 1 to 4.
void put(u8* to, u32 value, u32 bytes)
{
    for (u32 i = 0; i < bytes; ++i) {
        to[i] = static_cast<u8>(value >> (8 * i));
    }
}

/// @brief Store a length and that many characters.
/// @param to Destination for 1 + most bytes.
/// @param text Characters up to a zero, or null for none.
/// @param most Most characters stored.
/// @return Bytes written.
u32 putText(u8* to, const char* text, u32 most)
{
    u32 length = 0;
    while (text && length < most && text[length]) {
        to[1 + length] = static_cast<u8>(text[length]);
        ++length;
    }
    to[0] = static_cast<u8>(length);
    return 1 + length;
}

// Stock's display task (8c0b5888) draws each frame into the buffer it names at kDrawing,
// alternating between the two at kBuffer, presents it, then clears kPending. A vsync callback
// (8c0b5994) sets kPending and wakes it.
/// The buffer drawn last or being drawn.
const u32 kDrawing = 0x08035d44;
/// Address of the first frame buffer.
OPXY_STOCK_AT(kBuffer, 84017a60);
/// Address of the second frame buffer.
OPXY_STOCK_AT(kOtherBuffer, 84017a64);
/// Byte: a frame is waiting or being drawn.
OPXY_STOCK_AT(kPending, 8400e6f1);
/// Columns of a frame, stored right to left.
const u32 kWidth = 480;
/// Visible pixels of a column, from its start.
const u32 kHeight = 222;
/// Stored pixels of a column.
const u32 kStride = 256;
/// Bytes of a screen answer before its pixels.
const u32 kScreenHeader = 8;
/// Pixels that fit in one answer.
const u32 kMostPixels = (kAnswerBytes - kScreenHeader) / 2;

/// @brief The frame finished last. While one is pending, kDrawing may already name the buffer being
///     drawn, so the other one is finished.
/// @return Its first stored pixel.
const u16* finishedFrame()
{
    const u32 drawing = word(kDrawing);
    if (!byte(kPending)) {
        return at<const u16>(drawing);
    }
    const u32 first = word(kBuffer);
    return at<const u16>(drawing == first ? word(kOtherBuffer) : first);
}

/// @brief Read the visible screen in parts: [first pixel: u32] is answered with [first: u32][width:
/// u16]
///     [height: u16] and the RGB565 pixels from there, row by row from the top left.
/// @param request Request payload.
/// @param bytes Its length.
/// @param to Answer payload, kAnswerBytes long.
/// @return The answer's length, 0 for a malformed request.
u32 screenAnswer(const u8* request, u32 bytes, u8* to)
{
    if (bytes != 4) {
        return 0;
    }
    const u32 first =
        request[0] | request[1] << 8 | request[2] << 16 | static_cast<u32>(request[3]) << 24;
    const u32 total = kWidth * kHeight;
    const u32 left = first < total ? total - first : 0;
    const u32 count = left < kMostPixels ? left : kMostPixels;
    put(to, first, 4);
    put(to + 4, kWidth, 2);
    put(to + 6, kHeight, 2);
    const u16* pixels = finishedFrame();
    for (u32 i = 0; i < count; ++i) {
        const u32 column = (first + i) % kWidth;
        const u32 row = (first + i) / kWidth;
        const u32 offset = kScreenHeader + 2 * i;
        put(to + offset, pixels[(kWidth - 1 - column) * kStride + row], 2);
    }
    return kScreenHeader + 2 * count;
}

// The MIDI router: 8 port records from +4, each in use when its first word is not 0, with the
// port's id at +4 and its flags at +0x2c.
/// Address of the router.
OPXY_STOCK_AT(kMidiRouter, 840706cc);
/// Port records of the router.
const u32 kPorts = 8;
/// Offset of the first record.
const u32 kFirstPort = 4;
/// Length of a record.
const u32 kPortBytes = 0x6c;
/// Offset of a record's flags.
const u32 kPortFlags = 0x2c;
/// The computer's USB MIDI port (8d4d0cbc). USB host devices are 0xa5b00000, Bluetooth 0xb1ennnnn.
const u32 kUsbPort = 0xa5bd0000;
/// Flag: the port's MIDI goes to the UI as keys and knobs (8d58ec48), not to the tracks. Stock's
/// own SysEx 0x70 switches it (8d576f26) when /yaffs2/op1.dev was there at start-up.
const u32 kRemote = 1u << 3;

/// @brief Switch stock's MIDI remote mode on the computer's port: [0 or 1] is answered with [ports
///     switched].
/// @param request Request payload.
/// @param bytes Its length.
/// @param to Answer payload.
/// @return The answer's length, 0 for a malformed request.
u32 remoteAnswer(const u8* request, u32 bytes, u8* to)
{
    if (bytes != 1 || request[0] > 1) {
        return 0;
    }
    const u32 router = word(kMidiRouter);
    const u32 ports = router ? kPorts : 0;
    u32 switched = 0;
    for (u32 i = 0; i < ports; ++i) {
        const u32 port = router + kFirstPort + i * kPortBytes;
        if (!word(port) || word(port + 4) != kUsbPort) {
            continue;
        }
        const u32 flags = word(port + kPortFlags);
        *at<volatile u32>(port + kPortFlags) = request[0] ? flags | kRemote : flags & ~kRemote;
        ++switched;
    }
    to[0] = static_cast<u8>(switched);
    return 1;
}

/// Tracks, the auxiliary ones and the two sends included.
const u32 kAllTracks = 16;
/// The first send, FX I, whose object holds an effect in place of an engine.
const u32 kFirstSend = 14;
/// Address of the project in use, or 0.
OPXY_STOCK_AT(kProject, 840a0524);
/// Word: the open page of the instrument screen, M1 to M4 as 0 to 3.
const u32 kInstrumentPage = 0x080238bc;
/// Word: the open page of the auxiliary screen, likewise.
const u32 kAuxPage = 0x0801eae4;
/// Half-word: voices playing in bits 0 to 4, the voice limit in bits 5 to 9 (8d4db2e0).
const u32 kVoices = 0x08037bb6;
/// Offset of a track object's engine or effect.
const u32 kTrackEngine = 0x18;
/// Offset of a track object's eight page control words.
const u32 kTrackValues = 0x3864;
/// Control words of a track.
const u32 kValues = 8;
/// Words: each track's player object, or 0 while stock has built none.
OPXY_STOCK_AT(kPlayers, 84efc768);
/// Most characters of a name in an answer.
const u32 kMostName = 15;
/// Most characters of the project's name in an answer.
const u32 kMostProject = 63;

/// Stock's string.
struct StockString {
    u32 allocator; ///< Not read here.
    /// The characters while capacity is below 16, otherwise their address in the first word.
    union {
        char text[16]; ///< Characters stored inline.
        u32 address;   ///< Where longer text is.
    };
    u32 length;   ///< Characters.
    u32 capacity; ///< Characters it can hold.

    /// @brief Whether the characters are in a block of their own.
    /// @return True from a capacity of 16.
    bool allocated() const
    {
        return capacity >= 16;
    }
    /// @brief The characters, length of them.
    /// @return Address of the first one.
    const char* characters() const
    {
        return allocated() ? at<const char>(address) : text;
    }
};
static_assert(sizeof(StockString) == 28, "stock's string");

/// @brief The type of a track's player, as stock's own test (8d57efb8) finds it, except that this
/// never
///     builds the player: the live object's, else the type the project stores.
/// @param track Track, 0 to 15.
/// @return Player type.
u32 playerType(u32 track)
{
    const u32 offset = 4 * track;
    const u32 player = word(kPlayers + offset);
    if (!player) {
        return stock<u32(u32)>(OPXY_STOCK(8d586298))(track);
    }
    const u32 type = word(word(player) + 8);
    return stock<u32(u32)>(type)(player);
}

/// @brief Store the name the project screen shows, its length first.
/// @param to Destination for 1 + kMostProject bytes.
/// @return Bytes written.
u32 putProjectName(u8* to)
{
    StockString name = {};
    stock<void(StockString*)>(OPXY_STOCK(8d4e19d8))(&name);
    const u32 written =
        putText(to, name.characters(), name.length < kMostProject ? name.length : kMostProject);
    if (name.allocated()) {
        stock<void(u32)>(OPXY_STOCK(8d4d2910))(name.address);
    }
    return written;
}

/// @brief State part 0: [selected track][screen][instrument page][auxiliary page][Shift
/// held][voices
///     playing][voice limit][project name][1 stopped or 2 playing][pattern: u32]. The pattern is an
///     opaque token of the selected instrument track's pattern, 0 on another track.
/// @param to Destination.
/// @return Bytes written.
u32 summary(u8* to)
{
    const u32 track = byte(kSelectedTrack);
    const u32 voices = *at<const volatile u16>(kVoices);
    to[0] = static_cast<u8>(track);
    to[1] = static_cast<u8>(word(kScreen));
    to[2] = static_cast<u8>(word(kInstrumentPage));
    to[3] = static_cast<u8>(word(kAuxPage));
    to[4] = shift_held() ? 1 : 0;
    to[5] = voices & 0x1f;
    to[6] = voices >> 5 & 0x1f;
    u32 n = 7 + putProjectName(to + 7);
    to[n++] = byte(kPlaying) || byte(kPlaying + 1) ? 2 : 1;
    const bool instrument = track < kTracks && word(kProject);
    put(to + n, instrument ? stock<u32(u32)>(OPXY_STOCK(8d586014))(track) : 0, 4);
    return n + 4;
}

/// @brief A machine's number as the state has it.
/// @param number Its engine, effect or player number.
/// @return It, or 255 for a loaded mod's, which is another one at each start.
u8 numberByte(u32 number)
{
    return static_cast<u8>(number < 255 ? number : 255);
}

/// @brief State part 1: [0 engine or 1 effect][its number][its name][player type][its name][eight
///     control words, u32 each].
/// @param track Track, 0 to 15.
/// @param to Destination.
/// @return Bytes written.
u32 trackState(u32 track, u8* to)
{
    const u32 object = stock<u32(u32)>(OPXY_STOCK(8d587708))(track);
    const u32 id = word(object + kTrackEngine);
    const char* name = nullptr;
    if (track >= kFirstSend) {
        to[0] = 1;
        if (stock<u32(u32)>(OPXY_STOCK(8d5052fc))(id)) {
            name = stock<const char*(u32)>(OPXY_STOCK(8d5052ac))(id);
        }
    } else {
        to[0] = 0;
        if (stock<u32(u32)>(OPXY_STOCK(8d50534e))(id)) {
            name = stock<const char*(u32)>(OPXY_STOCK(8d505334))(id);
        }
    }
    to[1] = numberByte(id);
    u32 n = 2 + putText(to + 2, name, kMostName);
    const u32 type = playerType(track);
    to[n++] = numberByte(type);
    n += putText(to + n, stock<const char*(u32)>(OPXY_STOCK(8d5bddd8))(type), kMostName);
    for (u32 i = 0; i < kValues; ++i, n += 4) {
        put(to + n, word(object + kTrackValues + 4 * i), 4);
    }
    return n;
}

// The list stock's browser shows. Its object (set up by 8c0a0b90) names a catalog, whose rows are a
// vector (begin +4, end +8), and holds the list's scroller, which counts in steps.
/// kScreen while the browser is open.
const u32 kListScreen = 9;
/// The browser object.
const u32 kBrowser = 0x0801f0ec;
/// Word: its catalog, or 0 before stock sets one.
const u32 kBrowserCatalog = kBrowser + 0x10;
/// Word: the scroller's step.
const u32 kBrowserStep = kBrowser + 0xa4;
/// Word: the scroller's position.
const u32 kBrowserPosition = kBrowser + 0xa8;
/// Length of a row, which starts with its name, a StockString.
const u32 kRowBytes = 72;

/// @brief State part 2: [rows: u16][highlighted row: u16][first: u16] and the names from row
/// `first` that
///     fit. No rows when no list is open.
/// @param first First row wanted.
/// @param to Destination.
/// @param room Its length.
/// @return Bytes written.
u32 listState(u32 first, u8* to, u32 room)
{
    u32 rows = 0;
    u32 count = 0;
    u32 highlighted = 0;
    const u32 catalog = word(kScreen) == kListScreen ? word(kBrowserCatalog) : 0;
    if (catalog) {
        rows = word(catalog + 4);
        const u32 end = word(catalog + 8);
        count = rows && end > rows ? (end - rows) / kRowBytes : 0;
        const i32 step = static_cast<i32>(word(kBrowserStep));
        const i32 position = static_cast<i32>(word(kBrowserPosition));
        highlighted = step > 0 && position >= 0 ? static_cast<u32>(position / step) : 0;
    }
    put(to, count, 2);
    put(to + 2, highlighted < count ? highlighted : 0, 2);
    put(to + 4, first, 2);
    u32 n = 6;
    for (u32 i = first; i < count; ++i) {
        const StockString& name = *at<const StockString>(rows + i * kRowBytes);
        const u32 length = name.length < kMostName ? name.length : kMostName;
        if (n + 1 + length > room) {
            break;
        }
        n += putText(to + n, name.characters(), length);
    }
    return n;
}

/// @brief Read the OS's state in parts: [0, 0] the summary, [1, track] a track, [2, first row: u16]
/// the
///     open list. [3, track] is answered with [1] and has stock send the track's patch as JSON in
///     SysEx 0x72, as its own SysEx 0x71 does. Every answer starts with the request's first two
///     bytes.
/// @param request Request payload.
/// @param bytes Its length.
/// @param to Answer payload, kAnswerBytes long.
/// @return The answer's length, 0 for a malformed request.
u32 stateAnswer(const u8* request, u32 bytes, u8* to)
{
    if (bytes < 2) {
        return 0;
    }
    const u32 part = request[0];
    const u32 track = request[1];
    to[0] = request[0];
    to[1] = request[1];
    if (part == 2 && bytes == 3) {
        return 2 + listState(request[1] | request[2] << 8, to + 2, kAnswerBytes - 2);
    }
    if (bytes != 2) {
        return 0;
    }
    if (part == 0) {
        return 2 + summary(to + 2);
    }
    if (part == 1 && track < kAllTracks) {
        return 2 + trackState(track, to + 2);
    }
    if (part == 3 && track < kAllTracks) {
        stock<void(u32)>(OPXY_STOCK(8d4df5f4))(track);
        to[2] = 1;
        return 3;
    }
    return 0;
}

// The project: track t's block starts at +0xd7c + t * 0x53f44 and holds its pattern count at
// +0x53f40. The current scene is the byte at +6, and its record of 33 bytes at +0x98 + scene * 33
// starts with each track's selected pattern.
/// Offset of the current scene's number.
const u32 kScene = 6;
/// Offset of the scene records.
const u32 kScenes = 0x98;
/// Length of a scene record.
const u32 kSceneBytes = 33;
/// Offset of the first track's block.
const u32 kTrackBlocks = 0xd7c;
/// Length of a track's block.
const u32 kTrackBlockBytes = 0x53f44;
/// Offset of the pattern count in a track's block.
const u32 kPatternCount = 0x53f40;
/// Pattern number in a request that only reads.
const u32 kReadOnly = 0xff;

/// @brief Select a track's pattern in the current scene as stock does when it adds one (8d587d58),
/// or only
///     read it: [track][pattern, or kReadOnly] is answered with [track][1 when selected][the
///     selected pattern][the track's pattern count]. A count of 0 means that no project is open.
/// @param request Request payload.
/// @param bytes Its length.
/// @param to Answer payload.
/// @return The answer's length, 0 for a malformed request.
u32 patternAnswer(const u8* request, u32 bytes, u8* to)
{
    if (bytes != 2 || request[0] >= kAllTracks) {
        return 0;
    }
    const u32 track = request[0];
    const u32 wanted = request[1];
    const u32 project = word(kProject);
    to[0] = request[0];
    to[1] = to[2] = to[3] = 0;
    if (project) {
        const u32 count = word(project + kTrackBlocks + track * kTrackBlockBytes + kPatternCount);
        if (wanted != kReadOnly && wanted < count) {
            stock<void(u32, u32)>(OPXY_STOCK(8d585c34))(track, wanted);
            to[1] = 1;
        }
        const u32 scene = project + kScenes + byte(project + kScene) * kSceneBytes;
        to[2] = static_cast<u8>(byte(scene + track));
        to[3] = static_cast<u8>(count);
    }
    return 4;
}

/// @brief Answer one request.
/// @param frame Received frame.
/// @param to Answer payload, kAnswerBytes long.
/// @param handled Cleared when the type is none of ours.
/// @return The answer's length, 0 for a malformed request.
u32 answer(const unsigned char* frame, u8* to, bool& handled)
{
    const u8* request = frame + 4;
    const u32 bytes = frame[3];
    switch (static_cast<Request>(frame[2])) {
        case Request::Screen:
            return screenAnswer(request, bytes, to);
        case Request::Remote:
            return remoteAnswer(request, bytes, to);
        case Request::State:
            return stateAnswer(request, bytes, to);
        case Request::Pattern:
            return patternAnswer(request, bytes, to);
    }
    handled = false;
    return 0;
}
} // namespace
} // namespace devtools
} // namespace platform
} // namespace opxy

using namespace opxy;
using namespace opxy::platform;
using namespace opxy::platform::devtools;

void hookDevToolsMessage(u32 handler, const unsigned char* frame)
{
    bool handled = true;
    const u32 length = answer(frame, out.payload, handled);
    if (!handled) {
        stock<void(u32, const unsigned char*)>(kDispatch)(handler, frame);
        return;
    }
    if (!length) {
        return; // Malformed: the computer gets no answer.
    }
    out.route = 0;
    out.number = 0;
    out.type = frame[2];
    out.bytes = static_cast<u8>(length);
    // 0x11a00cbc(link, frame), in L1: numbers and routes a frame and sends it on the link.
    stock_whole<void(u32, Frame*), 0x11a00cbcu>()(handler + kLink, &out);
}
