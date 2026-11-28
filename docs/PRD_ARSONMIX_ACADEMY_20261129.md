# PRD — ArSonMix Academy / Knowledge Hub
Status: M1 + first successful mix implementation, 2026-11-29.

## Purpose and users
Turn discovery into first successful mix, then self-service learning. Primary audience: novice karaoke/streaming users without an audio background; secondary: musicians and experienced operators who need precise routing/reference. No sign-in, paywall or account. Keep approved product hero/download and mixer unchanged.

## Information architecture
Learn (tutorials and explanations), Guide (task/reference), Workflows (goal-based recipes), Effects (reuse existing eight canonical guides), Help (symptom-first). Landing navigation and README point to Learn. English is default; publish selected human-readable Indonesian beginner articles at /id/... with reciprocal language links. No empty or machine-generated placeholder routes. Search local content, retain browse paths without JS. First mix journey: download -> device -> one input -> MAIN -> output -> save; recovery links at each step.

## Acceptance criteria
- Real first-mix lesson, conceptual signal path, gain/fader, routing, effects, latency; device, channel, WIRE, send/bus, monitoring, plugin, player, session guides; karaoke/live vocals/OBS/guitar and symptom-oriented help.
- All published pages have unique title/description, canonical, HTML links, useful headings, related paths. Indonesian equivalents only where complete. Browse and search on mobile and desktop; keyboard accessible and no account.
- Do not promise dual ASIO, untested platform parity, browser PCM or future release features. Product-specific instruction baseline Windows alpha.33; older platform versions may differ. No fabricated videos, downloadable sessions or hardware evidence.
- Measure later via voluntary task completion/first mix, support question themes, search success and Search Console (no telemetry added now). Targets are goals, not measured results.
- Later: deeper interactive lessons, TikTok/podcast workflows after verified setups, more translations, real videos and version-verified sample sessions.

## Research and decisions
Diátaxis https://www.diataxis.fr/ separates learning, task, reference and explanation; Ableton https://learn.ableton.com/ and https://www.ableton.com/en/manual/first-steps/ use first steps and learning by doing; Elgato https://help.elgato.com/hc/en-us/articles/46941178829585-Wave-Link-3-0-Software-Initial-Setup and OBS https://obsproject.com/kb/quick-start-guide/ emphasize setup outcomes. Google https://developers.google.com/search/docs/crawling-indexing/links-crawlable and https://developers.google.com/search/docs/crawling-indexing/sitemaps/build-sitemap support HTML links and canonical sitemap. Pagefind https://pagefind.app/ is a candidate for scale, not a mandatory dependency. Use original text, existing verified screenshot assets and conceptual diagrams; do not copy third-party manuals.
