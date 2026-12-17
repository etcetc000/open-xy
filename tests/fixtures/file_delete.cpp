// Host test of the card delete (sdk/platform/opxy-1.2.1/project/file_delete.hpp): stock's unlink is a host double that
// records the path and answers as told; the existence check beside it must never be reached.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "file_delete.hpp"

using opxy::platform::Address;

namespace {
const char* asked;
int calls;
int answer;
int unlink_double(const char* path) {
    asked = path;
    ++calls;
    return answer;
}
int exists_double(const char*) {
    std::fprintf(stderr, "the existence check was called\n");
    std::exit(1);
}
void require(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}
}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8c0bd666: return reinterpret_cast<Address>(&unlink_double);
    case 0x8c040c24: return reinterpret_cast<Address>(&exists_double);
    default:
        std::fprintf(stderr, "unexpected stock call %#lx\n", static_cast<unsigned long>(address));
        std::exit(1);
    }
}

int main() {
    answer = 0;
    require(opxy::platform::delete_file("/fat32/samples/a.wav"), "unlink 0: deleted");
    require(calls == 1 && std::strcmp(asked, "/fat32/samples/a.wav") == 0, "the path reaches unlink");
    answer = -1;
    require(!opxy::platform::delete_file("/fat32/samples/b.wav"), "unlink -1: not deleted");
    answer = 1;
    require(!opxy::platform::delete_file("/fat32/samples/c.wav"), "any other answer: not deleted");
    require(calls == 3, "one unlink per delete");
    std::puts("ok");
    return 0;
}
