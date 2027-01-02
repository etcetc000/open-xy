// Exercise the real companion reader and writer across cold processes without a controller.
#define main companionFixtureMain
#include "project_companion.cpp"
#undef main
namespace opxy::detail {
unsigned requested;
void requestControllerWorkspace(u32 id, u32 gen)
{
    if (id != 27 || gen != 27) {
        std::abort();
    }
    ++requested;
}
void cancelControllerWorkspace()
{
    requested = 0;
}
} // namespace opxy::detail
namespace opxy::platform::performance {
unsigned primary, secondary;
void clearLive()
{
}
template <unsigned& Value> const Project& record()
{
    static constexpr Project methods{[](u8* bytes, u32 capacity, u32& used) {
                                         if (Value > 255 || !capacity) {
                                             return false;
                                         }
                                         used = Value ? 1 : 0;
                                         bytes[0] = u8(Value);
                                         return true;
                                     },
                                     [](const u8* bytes, u32 size) {
                                         Value = bytes && size == 1 ? bytes[0] : 0;
                                     }};
    return methods;
}
ProjectProvider projectRecord(u32 i, const char*& key)
{
    if (!i) {
        key = "performance.first";
        return record<primary>;
    }
    if (i == 1 && !std::getenv("ONE_OWNER")) {
        key = "performance.second";
        return record<secondary>;
    }
    return nullptr;
}
} // namespace opxy::platform::performance
int main(int argc, char** argv)
{
    namespace api = opxy::platform::performance;
    if (argc < 2) {
        return 2;
    }
    saving = argv[1];
    save_result = 1;
    if (argc == 3) {
        std::FILE* file = std::fopen(saving, "rb");
        if (!file) {
            return 3;
        }
        records::begin();
        std::fclose(file);
        // Parse and check the same binding as the load hook. The fixture has no stock pattern
        // memory.
        u32 bytes = 0, crc = 0, actual = 0, check = 0;
        bool applies = false;
        if (!companion_path(saving, companion)) {
            return 4;
        }
        File* input = file_open(companion, "rb");
        if (input) {
            const bool valid = read_document(input, bytes, crc, applies);
            file_close(input);
            records::accepted = valid && applies && measure(saving, read_chunk, actual, check) &&
                                actual == bytes && check == crc;
        }
        records::finish();
        std::printf("%u %u\n", api::primary, api::secondary);
        if (std::string(argv[2]) == "overwrite") {
            api::primary = 51;
            return !sdk_project_save(nullptr, saving);
        }
        return 0;
    }
    api::primary = argc > 3 ? 256 : 17;
    api::secondary = 29;
    return sdk_project_save(nullptr, saving) && opxy::detail::requested == 1 ? 0 : 5;
}
