# ArSon Browser V8 — reversible docking and native window contract

Owner request 2026-12-08. Supersedes V7 left-only placement, not the approved mixer chassis, routing or P2 audio scope.

## Figma implementation references
- [Dock left (default)](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=403-9098)
- [Dock right](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=418-9998)
- [Floating window](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=419-10217)
- [Window interaction states](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=419-10328)
- [Engineering handoff](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=409-10140)

## Interaction contract
| Intent | UI behavior |
|---|---|
| Ribbon Browser | Lazy first open, dock left; subsequent clicks hide/restore last presentation. Hide does not stop playback. |
| Dock L / Dock R | Move the same browser viewport below the fixed ribbon. Keep browser width ratio, current URL, playback, input routing and mixer channel order. MAIN stays at the right edge of its own bank. |
| Float / Dock back | Same session, full-width mixer restored, independent owned modeless peer. Dock back uses the last dock side. Explicit left/right overrides it. |
| Splitter | 8 logical px; horizontal resize cursor and restrained cyan grip highlight. Pointer capture with initial grab offset; apply latest desired bounds at display cadence. Esc or lost capture restores original ratio; release commits. Double-click resets. |
| Drag to dock | Titlebar drag uses existing native window move behavior. Preview eligible left/right target; release commits, Esc cancels. No live browser reparenting for preview. |
| Floating resize | Native edge/corner hit-test, minimum content dimensions; no fake DOM window. Preserve reachable caption, per-monitor DPI and work-area bounds. |
| Minimize / maximize / restore | Actual OS window commands, double-click free titlebar to maximize/restore. Preserve normal rectangle. Do not affect ASIO. |
| Close | Hide browser view; retain session and playing audio. Explicit playback stop is a separate operator intent. Application shutdown releases runtime. |
| Keyboard | Tab navigation, Enter/Space activate, Esc cancels transient interaction, Ctrl+L focuses address, Alt+Left/Right navigates when browser focused. Accessible names and focus glow; no global keyboard interception. |
| Persistence | Side, browser fraction, normal floating bounds, presentation preference saved off the hot resize path. Validate restored geometry against surviving displays. Browser initially lazy, not automatic playback. |

## Model and integration seams
`src/browser/BrowserWorkspaceLayout.h` is a pure message-thread geometry model. All coordinates are local to the content area, never the ribbon. At 1920 logical px the default is 1196 browser + 8 divider + 716 mixer. Both dock sides use the same stored browser fraction. Desktop mixer lower bound 544; compact fallback 288; browser lower bound 480. Below 776 logical px, present an owned floating window and retain requested dock preference rather than compressing controls out of reach. These bounds are initial design values, subject to actual DPI and physical UI acceptance.

The existing NativeMixerPilotWindow host must own the fixed ribbon and layout coordinator; reuse its responsive mixer geometry. Do not clone mixer controls, browser sessions or routing state. Prefer existing NativeOwnedFloatingWindow and platform ownership utilities where applicable. Actual native peer/CEF hosting choice needs Windows proof of focus, reparenting or alternative viewport hosting, compositor clipping and uninterrupted playback. Use one CEF runtime, one browser session, one capture source. Docking cannot be an audio-graph transaction.

Use cached optical surfaces and icons; invalidation is limited to changed regions, no synchronous IPC, disk writes or expensive SVG rasterization on every mouse move. Preserve actual approved Figma states, existing caption components and mixer material. Avoid fake animated website bitmaps. On a failed transition keep last usable presentation and source running.

## Evidence and remaining gates
P2b exact 92e60445 isolated Windows PASS (run 48064357773): 2/2 contracts, 44.1 kHz rendered 442/661 Hz, 0 overflow/underflow on fixture. Not a physical mixer or IPC proof.

Layout model standalone contract: g++ C++20 -Wall -Wextra -Werror -O2, tested both dock sides across 776–3840 px, five divider positions per width (30,650 cases), exact Figma default, focus widths, hide/float/dock back, narrow fallback and invalid persisted ratio. Actual native view, window commands, animations, browser session continuity, disk persistence, dual monitors/DPI, canonical routing and Windows FIELD remain unimplemented/unqualified. No multitab, transpose or new DSP.

## Cross-process PCM transport candidate
The Windows-only BrowserPcmMailbox uses a fresh session-local GUID mapping, bounded 32x480 stereo packets, Interlocked publication, stream generation and drop counters. Parent owns mapping; CEF broker opens it before capture. The isolated Windows receiver launches the actual sandbox bootstrap and reads PCM in a separate process, verifies stereo and exit silence. No physical output or mixer graph is driven. Transport uses the default Windows object ACL and a random per-launch name; production process lifetime, peer authentication policy, command channel, device reconfiguration and viewport integration remain open. Native mixer ownership is unchanged. This is a candidate until the new Windows receipt passes.

## Canonical engine source candidate
BrowserEngineIngress attaches to a mapping and actual broker process handle on CONTROL, pumps through the existing ASRC on a capture worker, and supplies one immutable PCM block per primary callback in LiveAudioEngine. Stable virtual source ID 3 is exposed as BROWSER at the host dispatch/readback boundary; it is neither a device ordinal nor Music Player or SoundPad. Source loss leaves the existing graph rendering. The existing continuity proof is now consulted for internal source edits instead of blanket rejection; complex moves may still require the existing late transition. Cross-process fixture now renders through DynamicPreparedMixerBlock with an independent microphone and asserts microphone-only MAIN after broker exit. Native host launch/viewport, picker and offline readback binding, MON/hardware acceptance, packaging and full-app Windows compile still require verification. Do not describe the fixture as a portable product.

## Owner visual correction — 9 Dec 2026
Owner confirmed actual YouTube and Browser channel audio in FIELD (48 kHz/128 ASIO screenshot); missing runtime was an incomplete local copy. Keep lazy default YouTube, one 32 px toolbar, no plus/star or second shortcut row. Bookmarks stay in the overflow menu. Reuse the approved shared mixer grain/chassis for dock and float; neutral address well. Bottom 24 px footer: compact minus, actual CEF percentage (click resets to 100%), plus, scoped Ctrl+/−/0. CEF zoom commands/readback remain on UI/IPC; never touch PCM or ASIO. Figma updated in place: 403:9171, 418:10067, 419:10217. Owner physical fault containment remains pending. Do not claim full visual parity from Figma alone; inspect actual native FIELD.

## Browser Crystal Glass — 9 Dec 2026
Owner reference: round transparent optical keys with bright rim, soft contact shadow and white rounded icons. Figma components 447:10324, applied to 33 controls across left/right/float; shared source material untouched. Native BrowserChromeLook: compact circular faces for seven Lucide SVG roles (original 0.468.0 paths and ISC notice), capsule text faces for dock/float/reset. Neutral idle, hover, pressed and disabled; selected uses warm internal illumination, keyboard focus uses a bright neutral optical surface and dark ink (warm-silver when also selected). No extra blue bars or focus rings. Figma removed obsolete dock locator layers and updated the five interaction specimens; focus examples 450:10465, 450:10473, 450:10479. Native Button focus modality is separate from selection; base event handling preserved. Preserve 32px header, 24px footer, all click/keyboard/CEF zoom readback bindings and PCM isolation. Native SVGs parsed once on message thread; no per-paint parse or blur. Windows runtime visual acceptance remains required; design raster reviewed.

## Shared launcher and accessible toolbar — 9 Dec 2026
Owner requires Browser ribbon launcher identical to SoundPad. Both use the shared momentary command face and equal desktop/compact geometry (71/67px after native chrome reconciliation), with no Browser-specific selected decoration; actual Browser open state is checked in the global ArSonMix tools menu. The existing SoundPad menu item is preserved, and Browser menu ID 13 dispatches the existing ribbon callback (no extra session). Superseded 44/36px toolbar: owner now requests exactly ribbon-height keys. Shared ribbon 28px control height is the source of truth; toolbar 36px, all navigation/dock keys and address field 28px, smaller 18.67px Lucide viewport, 11px command label; footer unchanged. Width <620 moves Dock L/R/Float into existing Browser overflow; callbacks and canonical layout model unchanged. Figma five launcher references, three toolbar frames, global menu 457:10706, narrow toolbar 457:10727; source regression covers 480–3840px. Browser caption in Figma uses metric-compatible Arimo because Arial unavailable. Native target 7732168 folded WIRE, fader geometry, phase and typography incorporated.

Native chrome e3b973c0 reconciled including M/ST artwork, identity footer and 1Hz telemetry; Browser launcher is preserved beside the revised SoundPad (71px desktop, 67px compact). Figma existing toolbar masters and all four specimens resized in place, no new assets or material reskin. Exact FIELD adds a fast layout compile and logical 100/125/150/175/200% device-pixel rounding checks; actual Windows monitor transitions and physical ASIO are separate acceptance evidence.
