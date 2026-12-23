# ArSonMix Community (Discourse Free)

**Status**: owner-created Discourse Free forum https://arsonmix.discourse.group
is configured with four real public categories and welcome topic. Website
integration awaits release-first reconciliation and publication. Topic-list
iframe remains OFF until both public origins and Free-plan support are verified.
The initial community setup is independent of the current mixer/installer release.

## Activate after the forum exists

1. Owner signs up for the free Discourse plan at https://www.discourse.org/free.
   Use the name **Komunitas ArSonMix / ArSonMix Community**, an available
   Discourse-managed HTTPS `.discourse.group` address, and the approved
   ArSonMix icon. Keep the site publicly readable; posting requires a member
   account. Do not enable anonymous editing or request users' passwords.
2. Create four top-level public categories with the readable Indonesian
   labels below. IDs and slugs must come from actual created categories,
   not guesses.

   | Category key | Label | Color |
   |---|---|---|
   | help | Tanya dan minta bantuan | cyan |
   | presets | Berbagi preset | mint |
   | tutorials | Belajar bareng | blue |
   | feedback | Saran dan laporan bug | amber |

   Native forum home: latest topics, category navigation, clear new-topic
   CTA. Set dark graphite + cyan/mint, use default legible Discourse controls,
   avoid heavy theme add-ons and animated effects. Keep moderation enabled.
   Welcome: “Selamat datang! Tanya soal mixer, berbagi preset, atau bantu
   teman. Baru belajar juga boleh. Kalau ada kendala, tulis apa yang terjadi
   dan perangkat yang kamu pakai.” Remind members that public posts must
   not contain passwords, personal details, or ArSonLink remote-help codes.
   Do not describe ArSonLink as released until the actual product is live.
3. Verify by anonymous browsing that the created forum, each category,
   /latest, /search and /new-topic paths work. Sign-in for posting and direct
   forum navigation stay owned by Discourse. Record the exact verified
   HTTPS origin, each category's slug + numeric ID, and the public welcome topic
   slug + numeric ID in
   `content/community.json`. Keep `topicsEmbed: false` initially.
4. Optional native topic-list integration: in Discourse Admin > Embedding
   enable the topic-list feature and allow each actually published landing
   host (the GitHub Pages host and the Cloudflare mirror host, if both are
   enabled). Do not enable allow-all origins. Verify the real
   `/embed/topics?per_page=6&template=basic` response loads in an actual browser
   on each origin and that the six real discussion links navigate correctly
   with user activation. Only then set `topicsEmbed: true`. If the free
   tier does not expose embedding, leave it false; the community still
   works via native forum links and its four real categories. No paid
   upgrade is required for that fallback.

The community page uses a separate static HTML-first bilingual route,
brand assets, shared site CSS, no custom backend, no external JS, no API
key, no auto-loading external frame on the landing page, and exact-origin
CSP for the optional lazy embedded topic list. Site navigation still works
if the forum or iframe is unavailable; the direct forum link remains visible.
The forum itself owns login, cookies, permissions, posting and moderation.
No fictitious users, topics, download counts, or release claims.

## Verify after activation

- `python tests/test_public_community.py`; build with the existing Pages
  assembler and run the scoped website checks. Check both EN/ID routes on
  GitHub project path and Cloudflare mirror, reciprocal canonical/hreflang,
  mobile and desktop widths, navigation, no overflow, no horizontal scroll.
- Independently verify actual public pages, actual anonymous forum read access
  and a real signed-in post using an authorized account; no automated
  posting without explicit owner authority.
- If an embed fails: disable only `topicsEmbed` (direct community links remain).
  To withdraw community links entirely, set `origin: null`, `categories: {}`,
  `topicsEmbed: false`, `welcomeTopic: null`. Build omits both community routes and the landing nav
  link. No changes to mixer or release binaries.

Verified public feed route (current browser session): https://arsonmix.discourse.group/latest.rss.
The feed returned valid RSS 2.0 and the localized pinned welcome topic; anonymous
access should be checked independently before unattended monitoring.

References: [Discourse topic-list embedding](https://meta.discourse.org/t/embed-a-list-of-discourse-topics-onto-an-external-site/293709);
[Discourse official EmbedController](https://github.com/discourse/discourse/blob/main/app/controllers/embed_controller.rb);
[Discourse API documentation](https://docs.discourse.org/).
