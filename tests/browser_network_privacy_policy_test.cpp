// SPDX-License-Identifier: AGPL-3.0-only
#include "../tools/browser-source-probe/network_privacy_policy.h"
using armix::browser::privacy::blocks;
static_assert(blocks("https","pagead2.googlesyndication.com","","/pagead/js/adsbygoogle.js","publish.example"));
static_assert(blocks("https","securepubads.g.doubleclick.net","443","/gampad/ads","publish.example"));
static_assert(blocks("https","googleads.g.doubleclick.net","","/pagead/ads","publish.example"));
static_assert(!blocks("https","googleads.g.doubleclick.net.evil","","/pagead/ads","publish.example"));
static_assert(!blocks("https","googleads.g.doubleclick.net","444","/pagead/ads","publish.example"));
static_assert(!blocks("http","googleads.g.doubleclick.net","","/pagead/ads","publish.example"));
static_assert(!blocks("https","googleads.g.doubleclick.net","","/pagead/ads-preview","publish.example"));
static_assert(!blocks("https","securepubads.g.doubleclick.net","","/tag/js/gpt.js","publish.example"));
static_assert(!blocks("https","www.youtube.com","","/youtubei/v1/player","publish.example"));
static_assert(!blocks("https","rr1.googlevideo.com","","/videoplayback","publish.example"));
static_assert(!blocks("https","open.spotify.com","","/pagead/ads","publish.example"));
static_assert(!blocks("https","pagead2.googlesyndication.com","","/pagead/ads","other.googlesyndication.com"));
static_assert(!blocks("https","pagead2.googlesyndication.com","","/pagead/ads",""));
static_assert(!blocks("https","pagead2.googlesyndication.com","","/pagead/ads","localhost"));
#if defined(ARMIX_NETWORK_PRIVACY_ADAWAY)
static_assert(blocks("https","analytics.163.com","","/js","publisher.example"));
static_assert(!blocks("https","analytics.163.com","","/js","news.163.com"));
static_assert(!blocks("https","analytics.163.com.fake","","/js","publisher.example"));
static_assert(!blocks("https","ads.youtube.com","","/js","publisher.example"));
static_assert(!blocks("https","pixel.spotify.com","","/js","publisher.example"));
#endif
int main(){}
