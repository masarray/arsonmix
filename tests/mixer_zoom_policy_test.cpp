// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/MixerZoomPolicy.h"
using namespace armix::ui::mixer_zoom;

static_assert(command(0xbb,2)==Command::in && command(0xbb,6)==Command::in);
static_assert(command(0xbd,2)==Command::out && command(0x6d,2)==Command::out);
static_assert(command(0x6b,2)==Command::in && command(0x60,2)==Command::reset);
static_assert(command(0x30,2)==Command::reset && command(0x30,0)==Command::none);
static_assert(command(0xbb,3)==Command::none && command(0x6b,10)==Command::none);
static_assert(command(0xbd,6)==Command::none && command(0x41,2)==Command::none);
static_assert(next(100,Command::out)==90 && next(100,Command::in)==110);
static_assert(next(50,Command::out)==50 && next(200,Command::in)==200);
static_assert(next(50,Command::reset)==100 && next(200,Command::reset)==100);
static_assert(next(0,Command::out)==90);
int main() {
    return parse("90")!=90 || parse("125")!=125 || parse("99")!=100 || parse("400")!=100
        || parse("90x")!=100 || parse("")!=100 || parse("1800")!=100;
}
