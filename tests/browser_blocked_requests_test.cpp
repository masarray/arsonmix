// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/browser/BrowserBlockedRequests.h"
#include <cassert>
#include <string>
using armix::browser::BrowserBlockedRequests;
int main(){
    BrowserBlockedRequests b;
    assert(!b.record("youtube.com.evil.test","https://x.test/a?token=private"));
    assert(!b.record("www.youtube.com","https://x.test/a#fragment"));
    assert(!b.record("www.youtube.com","https://user:pass@x.test/a"));
    assert(b.record("www.youtube.com","https://ads.test/a"));
    assert(b.record("example.test","https://ads.test/b"));
    assert(b.record("www.youtube.com","https://ads.test/c"));
    assert(b.record("www.youtube.com","https://ads.test/a"));
    auto s=b.snapshot("www.youtube.com");
    assert(s.total==3&&s.recent==2&&b.view(s.entries[0].url)=="https://ads.test/a");
    assert(b.snapshot("youtube.com").total==0&&b.snapshot("example.test").total==1);
    for(int i=0;i<30;++i)assert(b.record("www.youtube.com","https://ads.test/"+std::to_string(i)));
    s=b.snapshot("www.youtube.com");
    assert(s.total==33&&s.recent==8&&b.view(s.entries[0].url)=="https://ads.test/29");
    for(int i=0;i<20;++i)assert(b.record("site"+std::to_string(i)+".test","https://ads.test/a"));
    assert(b.snapshot("www.youtube.com").total==0&&b.snapshot("site19.test").total==1);
}
