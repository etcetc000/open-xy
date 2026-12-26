#include <opxy/extension/Confirm.hpp>
using opxy::extensions::Confirm;
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)

int main() {
    Confirm confirm;
    CHECK(!confirm.press(6, 100));               // a first press: withhold
    CHECK(confirm.waiting(6) && !confirm.waiting(9));
    CHECK(confirm.press(6, 1900100));            // the same key within 2 s: through
    CHECK(!confirm.waiting(6));
    CHECK(!confirm.press(6, 2000000));           // let through resets: the next asks again
    CHECK(!confirm.press(6, 4000001));           // past the window: a first press again
    CHECK(confirm.press(6, 6000001));            // exactly the window: still in time
    CHECK(!confirm.press(6, 7000000));
    CHECK(!confirm.press(9, 7100000));           // another key replaces the waiting one
    CHECK(!confirm.press(6, 7200000));
    CHECK(confirm.press(6, 7300000));
    CHECK(!confirm.press(52, 8000000));
    confirm.cancel();                            // e.g. Record let go
    CHECK(!confirm.waiting(52) && !confirm.press(52, 8100000));
    Confirm quick(500000);                       // a window of its own
    CHECK(!quick.press(6, 0) && !quick.press(6, 600000) && quick.press(6, 1000000));
    static Confirm global;                       // constant-initialised: no constructor runs on the device
    CHECK(!global.press(6, 1) && global.press(6, 2));
    return 0;
}
