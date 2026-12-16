# Browser ad filter (private FIELD)
Open **Browser → … → Block ads**. Off by default in every new runtime
session. Enabling or disabling does not reload the page or control playback.
The menu is hidden with an older or non-FIELD runtime. If a page misbehaves,
turn the filter off; choose Reload only if the page needs it.

This integration uses Brave's open-source adblock-rust engine, not the full
Brave Shields product. Only positively matched third-party HTTP(S) script and
image GET requests are eligible. Document navigations, downloads, frames,
audio/video, fetch/XHR and styles are excluded. No JavaScript or CSS injection.
First-party/in-stream ads may still play.

The exact EasyList revision and Cargo dependency versions are pinned. Build
time compiles the network rules. An opt-in starts one background deserialization
per BrowserRuntime process; unavailable or unready filters pass traffic.
Decisions run in the broker's CEF network callback; the mixer, PCM transport,
audio callback and negotiated buffer do not take part. The Windows FIELD
smoke must observe real mixer PCM after opt-in and acknowledge opt-out before
staging the companion. Website-specific playback still needs a field test.
