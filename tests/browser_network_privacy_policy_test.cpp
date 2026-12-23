// SPDX-License-Identifier: AGPL-3.0-only
#include "../tools/browser-source-probe/network_privacy_policy.h"
using armix::browser::privacy::blocks;
static_assert(blocks("https","pagead2.googlesyndication.com","","/pagead/js/adsbygoogle.js"));
static_assert(blocks("https","securepubads.g.doubleclick.net","443","/gampad/ads"));
static_assert(blocks("https","googleads.g.doubleclick.net","","/pagead/ads"));
static_assert(!blocks("https","googleads.g.doubleclick.net.evil","","/pagead/ads"));
static_assert(!blocks("https","googleads.g.doubleclick.net","444","/pagead/ads"));
static_assert(!blocks("http","googleads.g.doubleclick.net","","/pagead/ads"));
static_assert(!blocks("https","googleads.g.doubleclick.net","","/pagead/ads-preview"));
static_assert(!blocks("https","securepubads.g.doubleclick.net","","/tag/js/gpt.js"));
static_assert(!blocks("https","www.youtube.com","","/youtubei/v1/player"));
static_assert(!blocks("https","rr1.googlevideo.com","","/videoplayback"));
static_assert(!blocks("https","open.spotify.com","","/pagead/ads"));
int main(){}
