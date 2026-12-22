# Browser ad filter

Open **Browser → … → Block ads**. On by default; a saved Off or On choice
is retained when BrowserRuntime restarts. The menu is hidden with
an older runtime. A full checkmark requires both the network filter and the
YouTube page-script registration receipt; network-only mode is labeled separately. The toggle does not reload, seek, or stop playback. A video
or ad already loaded is not rewound or skipped. Turn the filter off if a site
misbehaves.

The shield button in the native Browser header opens a panel with the observed
host, filter state, and the network cancellations reported by BrowserRuntime.
The toggle is global; it is not a site exception. When the current YouTube page
and runtime advertise support, **Periksa halaman** requests a bounded,
on-demand report: script not verified, script ran, or ad descriptors were
filtered. This is page-side diagnostic evidence, not a count of blocked video
ads or proof that a site will not show a warning. No offsite telemetry is sent.
Cookie, fingerprinting, and full Brave filter-list settings are not supplied
by this panel.

The Browser status bar distinguishes requested/active filter state from actual
network cancellations. The count is cumulative for the current runtime session,
and advances only when a matched request is cancelled. It does not measure
YouTube in-player ads or prove script execution. An older broker shows filter
state without a cancellation count.

This is not the full Brave Shields product. The new FIELD companion builds
Brave's locked adblock-rust with the official Standard profile from an
authenticated isolated Brave client. Its two classified engines and cosmetic data
are compiled at build time, with exact input bytes and receipt in
AD-FILTER-SOURCES.zip; a missing or failed Standard engine is never reported as
active via an EasyList fallback. Older released companions keep pinned EasyList.

The Standard adapter cancels matching HTTP(S) script/image GET requests and
third-party stylesheet, font, XHR/fetch and ping GET requests only. Legacy
EasyList scope is unchanged. Navigation, downloads, subframe navigation,
audio/video and non-GET requests are not cancelled. Reviewed official no-op script/CSS and tiny image replacements are served locally at the same URL. Generic class/ID cosmetic queries come from the actual engine with document-specific exceptions, and a bounded reversible literal procedural subset is supported. An explicitly typed navigation can remove marketing parameters only when the additional engine actually authorizes the exact reduction. Media, authentication and unknown signed parameters are not rewritten. Brave's live updater, general scriptlets and native privacy/farbling protections are not bundled. No live YouTube
in-player parity is established; public distribution requires source/license
and release custody review.

The shipped static YouTube compatibility script is limited to the top-level
www.youtube.com watch/playlist site (not embeds or TV). It removes known ad
descriptors only from recognized, playable player data, including JSON, text
and completed XHR responses from the exact player endpoints, including the
watch prefetch envelope returned by YouTube's link resolution endpoint. It never changes
media URLs, manifests, playback authorization or transport. If script registration
finishes after the initial watch object exists, it can clean an existing plain
player-data property without invoking a getter or redefining that property.
This does not alter an ad already admitted to active playback. An unrecognized
or oversized response is passed through. In-stream ads can still appear.

Filter decisions are outside the mixer and never run in the audio callback.
Source fixtures exercise scope, opt-out and preservation of the content media
path. The Windows FIELD smoke checks real mixer PCM and acknowledges filter
toggles on a controlled page; that does not prove live YouTube ad coverage.

