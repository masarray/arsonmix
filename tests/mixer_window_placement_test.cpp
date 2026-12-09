// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/ArSonWindowPlacement.h"
#include <cassert>
using namespace armix::windowchrome;
int main()
{
    const WindowBounds compact{-1500, 42, 584, 720};
    assert(parseWindowPlacement("v1 -1500 42 584 720") == compact);
    assert(fitWindowPlacement(compact, {-1920, 0, 1920, 1040}, false) == compact);
    // Disconnected monitor: preserve the compact shape but recenter on primary.
    assert((fitWindowPlacement(compact, {0, 0, 1920, 1040}, true) == WindowBounds{668,160,584,720}));
    // Smaller logical work area after a DPI change, including a nonzero work origin.
    assert((fitWindowPlacement({930, 710, 1440, 930}, {0,24,1280,740}, false) == WindowBounds{0,24,1280,740}));
    assert((fitWindowPlacement(compact, {0,40,500,600}, false) == WindowBounds{0,40,584,600}));
    assert((fitWindowPlacement(compact, {0,0,910,485}, false) == WindowBounds{0,0,compact.width,485}));
    for (auto bad : {"", "v2 0 0 584 650", "v1 0 0 0 0", "v1 0 0 100000 700",
                     "v1 2147483648 0 584 650", "v1 0 0 584 650 junk", "v1 0 0 584"})
        assert(!parseWindowPlacement(bad));
}
