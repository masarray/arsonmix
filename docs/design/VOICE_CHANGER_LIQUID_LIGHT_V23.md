# Voice Changer V2.3 Liquid Light

Owner correction #1122: thicker, satisfying luminous central lines, no WebView in the FX.
Figma source: https://www.figma.com/design/qL58SRI8xLHzdL5TS42giJ?node-id=53-993.
The exported wave SVG (490x108, node 53:1132) alongside this note is reference art, not drawn at runtime. Existing V2.2 faceplate assets are unchanged.
Native JUCE generates five live paths from measured 20 ms input/output features; gradient stops and central stroke weights follow Figma. Layered gradient strokes approximate optical blur, without browser, shader, or per-frame offscreen blur. Adaptive 60 Hz moving / 30 Hz idle visible timer, bounded repaint area; performance requires Windows measurement. Silence releases naturally; bypass/hidden clears the visual state. Existing DSP/parameters and latency are unchanged. No raw PCM history.
Figma timeline is illustrative; runtime never loops it. Targeted tests cover equal RMS/distinct temporal shape, stereo energy, finite input, epoch isolation, silence, motion, phase-wrap continuity, measured C++ allocation counter, retained graph PCM and real native LCD pixel change. Windows portable and physical listening remain separate admission.
