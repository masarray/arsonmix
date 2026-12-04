# SonKu metallic controls V2 — 2026-12-03

Scope: motion/direction and room keys only, plus the existing Small/Large header artwork now used by the native size controls (Windows runtime/DPI unqualified). Existing header close and power, knob, stage, DSP, geometry and command/ACK paths are unchanged.

Visual authority: owner-approved hardware contract, KeyControl V6.1 RESET and MIDI Manager material at canonical #1034. Reuse its graphite diagonal highlights and mechanical relief, add fine low-contrast horizontal grain. Gold status ink/dot preserves SonKu identity. Five distinct cached states: idle, hover, pressed, selected, disabled. A depressed mouse state never changes accepted toggle state.

The faceplate SVG and sonku_button_skin.svg contain identical geometry for the corresponding cells. The JUCE editor parses the atlas once at 3x then clips exact-size sprites; no SVG parsing, noise generation, or image allocations in button paint. Only affected controls repaint. This is a native pilot, not the accepted production editor. No global CSS or DSP changes.

Visual acceptance: compare actual native screenshot at 100/150/200% DPI, enabled/disabled/hover/press and DSP ACK state. No performance claim or release before exact Windows verification.
