# Per-site Shields master (CEF)

The global ad/trackers preference is inherited by default. Exact host overrides can be explicit ON or OFF; ON remains active when global default is OFF. The legacy bare-host OFF list is loaded if v2 is absent. New settings are saved atomically in the local v2 profile. Inherit removes the override. The separate global setting is never changed by a site choice.

An explicit user Refresh starts a new browser generation, required for document-start scriptlet policy. Until that refresh the panel shows pending; the actual runtime receipt is tied to the exact confirmed document URL and a request token. An old runtime has no per-site capability: its global setting remains available without pretending to support site policy. Restart can interrupt browser playback; the mixer audio engine remains independent.

The site master covers the implemented ads/trackers network, cosmetic and document-start protections. General site JavaScript, global cookies, and global phishing protection are independent existing settings. Fingerprinting is still unavailable; this is not complete Brave Chromium Shields parity, nor proof of YouTube video-ad removal.

Qualification: constexpr tri-state storage/migration policy, native panel interaction/raster, real CEF local fixture for inherited and explicit states, network blocking, rendered cosmetic pixels and mixer graph continuity.
