# ArSonMix Community (Discourse Free)

**Live forum:** https://arsonmix.discourse.group. Four public categories and
the pinned welcome topic are verified. Public website community routes use
the exact same forum at both GitHub Pages and Cloudflare.

| Category | Public path |
|---|---|
| Tanya & Bantuan | /c/tanya-bantuan/4 |
| Berbagi Preset | /c/berbagi-preset/5 |
| Belajar Bareng | /c/belajar-bareng/6 |
| Saran & Laporan Bug | /c/saran-laporan-bug/7 |

Pinned public welcome: /t/selamat-datang-di-arsonmix/5. The actual forum
owns identity, native social sign-in, posting and moderation; the website
never collects passwords or account tokens.

**Public feedback:** Tanya/Bantuan opens the category 4 composer. Category 7
uses a native Discourse form (not a copied question list): required `jenis`
and `cerita` plus optional `versi`, `perangkat`, and `bukti`.
The home, help and academy CTAs preselect the correct form option:
- [Laporkan masalah](https://arsonmix.discourse.group/new-topic?category_id=7&jenis=Laporan%20masalah)
- [Usulkan fitur](https://arsonmix.discourse.group/new-topic?category_id=7&jenis=Usulan%20fitur)

Only the user's response, report type and provided metadata/attachments are
rendered into the post; field instructions are not part of its text. Both
prefills were verified in the actual signed-in composer without publishing a
test topic. The [generic composer](https://arsonmix.discourse.group/new-topic?category_id=7)
and category link remain usable fallbacks. The default forum navigation
shows the four public categories.
No custom sign-in form or GitHub account is needed for public support.
Developer contribution/source and private security-reporting channels remain
unchanged. Do not post passwords, private logs or remote-support codes.

## Real topic listing, not invented content

- A bounded anonymous request to /latest.json supplies only public topic
  IDs from categories 4–7 plus the verified welcome ID 5. Category-about
  boilerplate, duplicate/invalid IDs, unrelated categories, raw HTML and
  profile data are excluded. Title and date are escaped plain text.
- The native SSR rows appear in home and community routes, both locales.
  The timestamp is honest snapshot provenance, not a fake live counter.
  Production site builds opt into a bounded 4-second refresh; ordinary
  builds and CI are deterministic. A network/parse failure retains the
  committed verified welcome snapshot, never blocks release downloads.
  A successfully empty list is authoritative (show empty state + forum link).
- Topic links open existing threads, never automatically create discussions.
  A real topic composer requires explicit user click; posting requires
  normal forum sign-in. RSS discovery links /latest.rss for public monitoring.

## Official live topic list

Discourse Free Admin > Embedding has **topic list enabled** and exactly
the two authorized production paths:
- masarray.github.io: `^/arsonmix/(?:id/)?(?:community/)?$`
- arsonmix.pages.dev: `^/(?:id/)?(?:community/)?$`

Allow-any-origin and full-app embeds remain OFF. Anonymous actual endpoint
`/embed/topics?per_page=6&template=basic&topic_ids=5` returned the real welcome
with both production Referers and exact frame-ancestors, no category-about
boilerplate. The site includes only explicitly admitted existing public
topic IDs (at most 6) and exposes a user-opened live list. Until that click,
no iframe or foreign script is loaded. A small self-hosted script admits
only the exact HTTPS paths above and known language query, constructs a
sandboxed iframe with user-activation navigation, and uses an HTTPS-only
referrer path necessary to match the host allowlist. No third-party JS in
the parent page, no auth key, no site/iframe auto topic creation. Preview
origins and unknown queries fall back to native rows/direct forum link.
If the embed is unavailable, the native list and direct latest-topic link
remain usable. Disable `topicsEmbed` alone to withdraw this enhancement.
The iframe's filtered list is live for the admitted IDs; newly posted IDs
appear immediately in the direct forum and on the landing page after its
next successful topic refresh. No per-post GitHub changes are required.

## Verification / rollback

Run `python tests/test_community_topics.py` and
`python tests/test_public_community.py`, then the established Pages
distribution/landing Chromium gate. Inspect home/community EN/ID, actual
production links, normal mobile/desktop widths, actual iframe on both
allowed origins after click. Preserve current verified release metadata and
all release/download gates.

To withdraw the whole community, set `origin: null`, `categories: {}`,
`welcomeTopic: null`, `topicsEmbed: false`; the build omits community
routes, links, SSR data, and script; never serve stale files. No mixer or
binary changes.

References: [Discourse prefilled composer](https://meta.discourse.org/t/creating-a-link-to-start-a-new-topic-with-pre-filled-information/28074);
[official topic-list embedding](https://meta.discourse.org/t/embed-a-list-of-discourse-topics-onto-an-external-site/293709);
[EmbedController](https://github.com/discourse/discourse/blob/main/app/controllers/embed_controller.rb);
[API documentation](https://docs.discourse.org/).
