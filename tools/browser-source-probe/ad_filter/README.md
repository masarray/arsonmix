# Browser ad filter

Open **Browser → … → Block ads**. Off by default until explicitly enabled;
your choice is retained when BrowserRuntime restarts. The menu is hidden with
an older runtime. The toggle does not reload, seek, or stop playback. A video
or ad already loaded is not rewound or skipped. Turn the filter off if a site
misbehaves.

This is not the full Brave Shields product. The CEF broker uses Brave's
adblock-rust with pinned EasyList network rules. Only positively matched
third-party HTTP(S) script and image GET requests are eligible; navigation,
downloads, frames, audio/video, fetch/XHR requests and styles are not cancelled.
Brave's separate resource and component updater is not bundled.

The shipped static YouTube compatibility script is limited to the top-level
www.youtube.com watch/playlist site (not embeds or TV). It removes known ad
descriptors only from recognized, playable player data, including JSON, text
and completed XHR responses from the exact player endpoints. It never changes
media URLs, manifests, playback authorization or transport. An unrecognized
or oversized response is passed through. In-stream ads can still appear.

Filter decisions are outside the mixer and never run in the audio callback.
Source fixtures exercise scope, opt-out and preservation of the content media
path. The Windows FIELD smoke checks real mixer PCM and acknowledges filter
toggles on a controlled page; that does not prove live YouTube ad coverage.
