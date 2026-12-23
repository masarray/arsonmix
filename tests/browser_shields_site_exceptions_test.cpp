// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/browser/BrowserShieldsSiteExceptions.h"

using armix::browser::ShieldsSiteExceptions;
constexpr auto exceptions=ShieldsSiteExceptions::parse(
    "# compatibility exception\r\n\twww.example.com  \r\n"
    "MiXeD.test.\nwww.example.com\n\nwww.youtube.com\n");
static_assert(!exceptions.empty());
static_assert(exceptions.contains("www.example.com"));
static_assert(exceptions.contains("WWW.EXAMPLE.COM."));
static_assert(!exceptions.contains("example.com"));
static_assert(!exceptions.contains("other.www.example.com"));
static_assert(!exceptions.contains("www.example.com.external"));
static_assert(!exceptions.contains("www.example.com.."));
static_assert(!exceptions.contains("https://www.example.com"));
static_assert(!exceptions.contains("www.example.com:443"));
static_assert(exceptions.contains("mixed.test"));
static_assert(exceptions.contains("www.youtube.com"));
static_assert(!exceptions.contains("m.youtube.com"));
static_assert(ShieldsSiteExceptions::parse("").empty());
static_assert(ShieldsSiteExceptions::parse("# just a comment\r\n  ").empty());
static_assert(ShieldsSiteExceptions::parse("example.com\n*.youtube.com").empty());
static_assert(ShieldsSiteExceptions::parse("https://example.com").empty());
static_assert(ShieldsSiteExceptions::parse("example.com/path").empty());
static_assert(ShieldsSiteExceptions::parse("user@example.com").empty());
static_assert(ShieldsSiteExceptions::parse("example.com:443").empty());
static_assert(ShieldsSiteExceptions::parse("invalid..test").empty());
static_assert(ShieldsSiteExceptions::parse("invalid.test..").empty());
static_assert(ShieldsSiteExceptions::parse("-invalid.test").empty());
static_assert(ShieldsSiteExceptions::parse("invalid-.test").empty());
static_assert(ShieldsSiteExceptions::parse("invalid.test-").empty());
static_assert(ShieldsSiteExceptions::parse(
    "123456789012345678901234567890123456789012345678901234567890123.test").contains(
    "123456789012345678901234567890123456789012345678901234567890123.test"));
static_assert(ShieldsSiteExceptions::parse(
    "1234567890123456789012345678901234567890123456789012345678901234"
    "5678901234567890123456789012345678901234567890123456789012345678.test").empty());
static_assert(!ShieldsSiteExceptions::parse("a.test\nb.test\nc.test\nd.test\ne.test\nf.test\ng.test\nh.test\n"
    "i.test\nj.test\nk.test\nl.test\nm.test\nn.test\no.test\np.test").empty());
static_assert(ShieldsSiteExceptions::parse("a.test\nb.test\nc.test\nd.test\ne.test\nf.test\ng.test\nh.test\n"
    "i.test\nj.test\nk.test\nl.test\nm.test\nn.test\no.test\np.test\nq.test").empty());
constexpr bool rejectsOversizedFile(){
    std::array<char,ShieldsSiteExceptions::maxText+1> text{};
    text.fill('#');
    return ShieldsSiteExceptions::parse({text.data(),text.size()}).empty();
}
static_assert(rejectsOversizedFile());

constexpr bool editorRoundTrip() {
    using R = ShieldsSiteExceptions::EditResult;
    auto policy = exceptions;
    if (policy.setExcluded("WWW.EXAMPLE.COM.", false) != R::changed ||
        policy.contains("www.example.com") || !policy.contains("mixed.test")) return false;
    if (policy.setExcluded("www.example.com.external", true) != R::changed ||
        policy.setExcluded("WWW.EXAMPLE.COM.EXTERNAL", true) != R::unchanged ||
        policy.setExcluded("www.example.com:443", true) != R::invalidHost) return false;
    if (ShieldsSiteExceptions::parseChecked("valid.test\n*.invalid.test", policy) ||
        !policy.contains("www.example.com.external")) return false;
    const auto serialized = policy.serialize();
    if (serialized.view() != "mixed.test\nwww.youtube.com\nwww.example.com.external\n") return false;
    ShieldsSiteExceptions restored;
    return ShieldsSiteExceptions::parseChecked(serialized.view(), restored) &&
           restored.contains("www.youtube.com") && !restored.contains("www.example.com") &&
           ShieldsSiteExceptions::parseChecked("", restored) && restored.empty();
}
static_assert(editorRoundTrip());
constexpr bool editorAtCapacity() {
    using R = ShieldsSiteExceptions::EditResult;
    auto full = ShieldsSiteExceptions::parse("a.test\nb.test\nc.test\nd.test\ne.test\nf.test\ng.test\nh.test\n"
        "i.test\nj.test\nk.test\nl.test\nm.test\nn.test\no.test\np.test");
    return full.setExcluded("q.test", true) == R::full && !full.contains("q.test") &&
           full.setExcluded("a.test", false) == R::changed &&
           full.setExcluded("q.test", true) == R::changed && full.contains("q.test");
}
static_assert(editorAtCapacity());

constexpr bool triStatePolicy(){
    using P=ShieldsSiteExceptions;using O=P::Override;
    auto p=P::parse("+www.youtube.com\nexample.test\n");
    if(!p.enabled("www.youtube.com",false)||!p.enabled("www.youtube.com",true)||
       p.enabled("example.test",true)||p.enabled("m.youtube.com",false)||
       !p.enabled("m.youtube.com",true)||!p.anyEnabled(false))return false;
    if(p.setOverride("www.youtube.com",O::inherit)!=P::EditResult::changed||
       p.anyEnabled(false)||!p.enabled("www.youtube.com",true))return false;
    if(p.setOverride("example.test",O::on)!=P::EditResult::changed||
       !p.enabled("example.test",false))return false;
    const auto serialized=p.serialize();
    if(serialized.view()!="+example.test\n")return false;
    P q;
    return P::parseChecked(serialized.view(),q)&&q.enabled("example.test",false)&&
           !P::parseChecked("example.test\n+EXAMPLE.TEST\n",q)&&q.enabled("example.test",false);
}
static_assert(triStatePolicy());

int main(int argc,char** argv) {
    if(argc<2)return 1;
    // Runtime parse of process input, not just constexpr evaluations.
    const auto parsed=ShieldsSiteExceptions::parse(argv[1]);
    return parsed.contains("www.youtube.com")&&parsed.contains("EXAMPLE.test.")&&
           !parsed.contains("abc.example.test")&&!parsed.contains("other.test")?0:2;
}
