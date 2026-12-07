# Vocal Throw v1 — photographic WebView faceplate

Scope: existing phrase-capture effect `armix.builtin.vocal-throw.v1` only. Vocal Delay V2 and Vocal Delay Return are separate products and are unchanged. The v1 identity, state schema, presets, MIDI/session references, audio implementation, and native request/response contract do not change. A legacy name is only a preview fallback when no catalog identity is present. The public Windows release is not republished by this change.

[Figma · legacy WebView master, active and accepted bypass](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=293-9002) · [ArSon Bender hardware reference](https://www.figma.com/design/6QaLgLmQtMwZcwmbKP4G3L?node-id=86-636).

## Performance controls

| Area | Real legacy behavior |
| --- | --- |
| THROW + MAN / AUTO / HYBRID | Deliberate cue, phrase-end detection, or both; a manual trigger waits for the existing native acknowledgement, not for a painted animation. |
| CAPTURE / END / GATE | Captured vocal length, silence duration for phrase-end detection, and vocal activity threshold. GATE selects vocal activity; it does not gate the dry channel. |
| REPEATS / DECAY / MIX / DUCK | Cap the tail, shape how quickly repeats fade, set wet contribution, and tuck the echo behind the singer. |
| RHYTHM / TAP / MUSIC | Quarter, eighth, dotted eighth, or half note; manual editable BPM or verified backing-track tempo via the existing source selector. |
| BYPASSED | Passive veil only on accepted slot/rack/global bypass; header remains visible. An unavailable or pending insert is not presented as bypassed. |

The primary interaction is targeted word/phrase echo ([iZotope](https://izotope.com/community/blog/text-based-vocal-effects)), not a conventional continuously fed delay. [ValhallaDelay](https://valhalladsp.com/2019/11/26/valhalladelay-update-three-new-modes-and-ducking/) provides a helpful ducking reference. [EchoBoy](https://www.soundtoys.com/wp-content/uploads/EchoBoy-Manual.pdf) and [FabFilter Timeless](https://www.fabfilter.com/help/timeless/using/filters) illustrate wet/feedback tone shaping. The highest-value optional extension is wet-only Low Cut / High Cut, followed by a separate stereo width audition. Neither is exposed as a non-functional control or silently imported from V2. Test with sung consonants, breaths, changing room noise and music leakage before changing the phrase detector.

## Artwork and packaging

Six original PNG pieces: cast chassis, rotating brushed cap, stationary encoder seat, glazed throw switch, smoked LCD, and inset glass key. They are cropped from custom raster sheets and shared across control instances; the budget is 400,000 encoded bytes combined. Labels, values, indication arc, keyboard focus, trigger, dropdowns and shared close stay live; the CSS additions do not add a timer, redraw loop, or any callback work. The former owner-supplied purple artwork remains unmodified in the source tree.

## Compact operating surface

[Compact Figma](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=302-9002).
Vocal Throw opens at 604 × 282 logical pixels on desktop (ArSon Bender FLUX compact is 901 × 416). Below 480 px the live deck reflows; below 356 px the preset tray wraps under the caption. THROW, MIX, trigger mode, BPM and TAP never move or disappear when toggling Details. Details swaps the lower rhythm/music tray for the six existing encoders; the window does not grow and the toggle sends no DSP command. The floating host measures the same edge-to-edge 604 × 282 root; the inline mixer no longer forces the obsolete 778 px desktop skin. Small-window fallback is contained and keyboard accessible. No new raster assets, polling loops, or DSP changes.

## Machined optical controls

The compact master reuses the same 604 × 282 chassis. The raised encoder is no longer a flat circular face: a photographic scalloped alloy cap and knurled skirt rotate over a separate stationary recessed seat. The directional contact shadow belongs to the seat, not the value transform. THROW uses the photographic optical dome and cast bezel; tempo uses a deeper recessed glass insert. The released controls, press behavior, parameter readback and window dimensions are unchanged. The assembled renderer verifies non-rotating, pointer-passive seats. At the same scale, compact and Details share the same layout bounds.
