# Window parity before native cutover
Brightness isn't a global post-processing step. Use the published WebView desktop neutral chassis `#303336` and the original grain tile, then render contact relief locally. Leave the recessed FX rack and fader pockets dark. Use the same frame, logical DPI, titlebar scope, content state, and open/closed tabs when capturing comparisons. A Windows startup screenshot or an isolated JUCE test passing does not qualify the other windows.

| Runtime surface | Figma source | What to compare | Known gap |
|---|---|---|---|
| Mixer | 37:3831 | 1920×1032 and narrow; exact chrome, strip materials, rack, device states | Verify updated chassis raster and Windows capture |
| Player | 94:4938 | 410×804 master, not documentation thumbnail 94:5031; compact monitor variant, idle/loading/playing | Old native 480×640 utility layout is not the Figma Player |
| Plugin Manager | 72:4526 | Actual manager with catalog, scanning and actions | Modeless manager now owns catalogue actions; inspect matching Windows peers and real scanner results |
| WIRE Matrix | 72:4587 | Window frame, row and column headers, selected/available crosspoints, empty vs routed | Existing native tabs and placement differ |
| Audio I/O | 72:4739 | Match the same verified/pending/error state and controls; include active device setup | This node depicts a state study, not the full device-setup configuration |
| SoundPad dock and detach | 80:4753 | 2×5 pads, pages, shared strip, detached peer placement | Do not compare the per-pad setup utility to the dock design |
| FX editor host | 91:4947 | Shared title/close, bounds, keyboard return; preserve original plugin view | Each real editor and native/VST3 state requires its own Windows capture |

Capture both sides for each matching state, compare side by side, and check bounds plus hit targets at native resolution. Store only user-authorized design references, never customer hardware or session screenshots in the repository. Windows artifacts from this draft are not public release candidates. Do not send a portable as the parity build until the whole matching window set is checked.

In a matching desktop-width screenshot, sampled route-plate metal measured RGB 51/54/57 in WebView versus 41/43/47 in the older JUCE capture; WIRE was 46/49/52 versus 40/43/46. The FX well was already close (17/20/22 versus 17/19/21). The correction therefore uses one continuous chassis in both Figma and JUCE and preserves the darker FX well. This is not a claim of final pixel equality.


## No stock JUCE surfaces in mixer workflows

JUCE remains the native host and accessibility/keyboard implementation; all app-owned visible states must use the Figma/SVG visual language. A themed ribbon with a stock second-level menu or dialog is not parity. Verify the actual overlay in its open state, including hover/focus, selection, disabled state, nesting, Escape, and restoring focus. Closing a menu must not dispatch an audio command. Keep engine readback and current session routing authoritative.

| Surface | Design / implementation boundary |
|---|---|
| Context menus, cascading choices, IN/OUT/EXT, File/Tools, Player/SoundPad/MIDI and named presets | Shared vector menu skin from mixer Figma 118:1261 and 125:1269. The renderer must not fall back to a global default LookAndFeel. |
| Plugin Manager | Figma 72:4526; 125:1269 adds both opened filter states. Native modeless manager uses the existing catalogue and scan, import, folder and favorite commands. Match results in Windows and reconcile WebView-only Recent/Hidden view preferences before cutover. |
| File/folder pickers, confirmation and error dialogs, built-in FX chrome, utility rows | Inventory and migrate every entrypoint; not covered by the popup menu skin. Do not modify third-party plugin content or pretend OS permission UI is owned by the mixer. |
