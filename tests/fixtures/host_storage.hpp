// The card's own folder for host tests: a path under /fat32/ is in `fat32` beside the first project a fixture
// opens, or in host_storage::root when the fixture sets it. Of the calls that change the card, counted from 1, one can
// fail (host_storage::fail_at), lose half of its data and say that all is well (host_storage::lose_at), or be where the power goes (host_storage::cut_at: the run ends with exit code 9, a write
// half done, a rename before or, with host_storage::halfway, in its middle: the file it replaces is gone, or, when
// there is none, what it renames has both names. A rename that fails also loses the file it replaces then).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define ftruncate _chsize
#define strcasecmp _stricmp
#else
#include <strings.h>
#include <unistd.h>
#endif
namespace host_storage {
inline std::string root;
inline int left_open;  // files
inline int calls, fail_at, lose_at;
inline bool full;  // from the failure on, nothing can be written
inline int cut_at;
inline bool halfway;
inline std::FILE* written_file;  // the last opened to write
inline bool cuts() { return calls + 1 == cut_at; }
[[noreturn]] inline void power_off() { std::_Exit(9); }
inline bool fails() {
    if (cuts()) power_off();
    ++calls;
    return calls == fail_at || (full && fail_at && calls > fail_at);
}
inline int make(const std::string& path) {
#ifdef _WIN32
    return _mkdir(path.c_str());
#else
    return ::mkdir(path.c_str(), 0777);
#endif
}
inline std::string real(const char* path) {
    if (std::strncmp(path, "/fat32/", 7)) {
        if (root.empty()) {
            const std::string text = path;
            const auto slash = text.find_last_of("/\\");
            root = slash == std::string::npos ? "." : text.substr(0, slash);
        }
        return path;
    }
    if (root.empty()) return "";
    return root + path;
}
inline void* open(const char* path, const char* mode) {
    if (mode[0] != 'r' && fails()) return nullptr;
    std::FILE* const file = std::fopen(real(path).c_str(), mode);
    if (file) ++left_open;
    if (file && mode[0] != 'r') written_file = file;
    return file;
}
inline std::int32_t size(const char* path) {
    struct stat found;
    return ::stat(real(path).c_str(), &found) ? -1 : static_cast<std::int32_t>(found.st_size);
}
inline std::uint32_t exists(const char* path) { return size(path) >= 0; }
inline std::uint32_t read(void* data, std::uint32_t bytes, std::uint32_t count, void* stream) {
    auto* const file = static_cast<std::FILE*>(stream);
    return static_cast<std::uint32_t>(std::fread(data, bytes, count, file));
}
// The device's seek doesn't refuse a place before the start, but nothing can be read there.
inline int seek(void* stream, std::int32_t offset, std::uint32_t from) {
    return std::fseek(static_cast<std::FILE*>(stream), offset, static_cast<int>(from)) ? -1 : 0;
}
// Closing a written file stores what was still held back, which is what it can lose.
inline int close(void* stream) {
    auto* const file = static_cast<std::FILE*>(stream);
    --left_open;
    const bool written = file == written_file;
    const bool failed = written && fails();
    if (written) written_file = nullptr;
    if (written && calls == lose_at) {
        std::fflush(file);
        const long end = std::ftell(file);
        if (end > 0 && ::ftruncate(fileno(file), end - end / 4 - 1)) std::abort();
    }
    return std::fclose(file) || failed ? -1 : 0;
}
inline std::uint32_t write(const void* data, std::uint32_t size, std::uint32_t count, void* file) {
    if (cuts()) {
        std::fwrite(data, 1, size * count / 2, static_cast<std::FILE*>(file));
        std::fflush(static_cast<std::FILE*>(file));
    }
    if (fails()) return static_cast<std::uint32_t>(std::fwrite(data, 1, size * count / 2, static_cast<std::FILE*>(file))) / size;
    if (calls == lose_at) return std::fwrite(data, 1, size * count / 2, static_cast<std::FILE*>(file)), count;
    return static_cast<std::uint32_t>(std::fwrite(data, size, count, static_cast<std::FILE*>(file)));
}
inline int make_folder(const char* path, unsigned) {
    if (fails()) return -1;
    if (!root.empty()) make(root + "/fat32");
    return make(real(path));
}
// Two names of the same data, as a rename that was cut off leaves them: deleting one frees the data of both.
inline int remove(const std::string& path) {
    std::error_code none;
    if (std::filesystem::hard_link_count(path, none) > 1 && !none) std::filesystem::resize_file(path, 0, none);
    return std::remove(path.c_str());
}
// Stock's rename replaces the target.
inline int rename(const char* from, const char* to) {
    const bool cut = halfway && cuts();
    if ((cut || (halfway && calls + 1 == fail_at)) && remove(real(to)) && cut)
        std::filesystem::copy(real(from), real(to), std::filesystem::copy_options::recursive | std::filesystem::copy_options::create_hard_links);
    if (fails()) return -1;
    if (exists(from) && exists(to) && strcasecmp(from, to)) remove(real(to));
#ifdef _WIN32
    if (FILE* there = std::fopen(real(from).c_str(), "rb")) { std::fclose(there); std::remove(real(to).c_str()); }
#endif
    return std::rename(real(from).c_str(), real(to).c_str());
}
inline int unlink(const char* path) { return fails() ? -1 : remove(real(path)); }
// The double at a stock address, or 0 for another's.
inline std::uintptr_t at(std::uintptr_t address) {
    switch (address) {
    case 0x8c0bd5bc: return reinterpret_cast<std::uintptr_t>(&make_folder);
    case 0x8fed0908: return reinterpret_cast<std::uintptr_t>(&rename);
    case 0x8c0409d4: return reinterpret_cast<std::uintptr_t>(&size);
    case 0x8c040c24: return reinterpret_cast<std::uintptr_t>(&exists);
    case 0x8c0bd666: return reinterpret_cast<std::uintptr_t>(&unlink);
    }
    return 0;
}
}
