# M2 canonical host pilot (not a release or cutover)
742390be: 4/4 workflows and 5/5 CTest PASS, artifact 15662117878. Local raster review found reversed meter labels, corrected by 3516891. 3516891: 4/4 workflows and 6/6 CTest PASS (run 47001897016, artifact 15669812613). Actual JUCE bank rendered with a synthetic 3-channel canonical-shaped fixture, not live EngineCore PCM. Original artwork staging 7 PNGs + 2 SVGs PASS. Full raster differs from approved GUI.
This change links shared native artwork and mixer bank into actual ConsoleWindow behind explicit development opt-in (environment ARMIX_NATIVE_MIXER_PILOT=1 after approved GUI handshake; build option ARMIX_NATIVE_MIXER_PILOT). The existing 12 Hz canonical snapshot is reused; native requests call handleApprovedNativeControl and consume actual ACK, then later producer readback. No second session/DSP/driver or default cutover. The approved WebView stays available for safety controls and unmigrated workflows. No actual Windows build or physical acceptance yet.
Added native WIRE hit selection and explicit SOF; exact ChannelId appearance readback and clipping; diagnostic 11-strip raster/latency/RSS test, not measured product performance. Terminal-only gesture dispatch is intentional for pilot; continuous live coalescing, MAIN and PFL control, route/FX edit, logical offline, WIRE connect/remove and real impact/retract triggering, full GUI parity, and Windows FIELD are open. No claim ALL DONE.
Canonical #1034 advanced to c7f41ee4; SonKu overlaps Main.cpp/CMake. No branch merge/rebase, protected target change or release without approval. Existing owner Windows dispatcher requires main-target PR; #1049 remains stacked. Local environment cannot resolve GitHub and has no JUCE SDK or Windows toolchain; connector source and scoped CI provide verification only.

## Section rail and integration checkpoint

Canonical base reconciled at `b7bbf2076c65638ebdcedb304e6f3dc7fdbe9eca`. The only textual conflict was the pilot include region in Main.cpp. Keep the mixer pilot include and carry the canonical SonKu WebView compositor selection with it. The independent native SonKu branch is not an integration input.

The I/O, processing and WIRE rail cells are JUCE buttons. They share the bank's fold state with the toolbar and use the same animated row geometry as the strips and MAIN. The processing cell only folds the active FX Rack or Gain mode. Pilot preferences restore from the existing application settings directory. Hardware keys use an inset warm focus indicator and preserve accepted-state artwork.

| Workflow | Native status |
| --- | --- |
| Channel identity, appearance, banking | Projected from canonical state. Full navigation, scroll and DPI qualification pending. |
| Fader, Mute, Solo | Owner exercised these in the previous Windows pilot. Requalification is required for this head. |
| MAIN, MONITOR/PFL, PAN, gain, metering | Canonical paths wired, with hardware/readback validation still due. |
| I/O | Source labels and scoped primary OUT/None. Native IN, EXT, device pickers and matrix remain open. |
| FX Rack | Names/slot counts read back. Editing, presets, bypass, and plugin window lifecycle remain open in the native bank. |
| WIRE and SOF | Scoped native menus/drag, connection mutations and accepted projection. Live device qualification remains open. |
| Layout | Pointer/Return regression, repeated toggles and strip alignment covered in the bank probe. Compact scrolling, DPI and Windows focus still require qualification. |
| Sessions, workspaces, offline/live, MIDI/hotkeys | Existing host/WebView workflows cover these. Native workflow parity remains open. |
| Safety and device lifecycles | Existing approved console owns START/STOP/PANIC, setup and recovery. Native cutover remains gated. |

Simulated probe screenshots do not replace Windows runtime screenshots. For the field replay, extract the exact-SHA pilot freshly, verify the published executable hash, leave physical output disarmed and start the executable with `ARMIX_NATIVE_MIXER_PILOT=1`. Compare I/O, FX/Gain and WIRE folded/expanded pairs at equal channel state and DPI. Verify Tab/Shift+Tab, Return/Space, mouse click, repeated fold reversal, banking, resize and preference restore. Then qualify audio continuity and product process-tree CPU/memory in matched Windows native/WebView workloads before cutover.

## Native FX rack interaction candidate
Native installed insert name click requests the canonical routed editor lease; right-click exposes Open editor, Move up/down, and Remove FX for admitted channels. Remove/reorder use the public ChannelId dispatcher, exact instance ID and full expected rack identity order, with no optimistic mutation. Editor receipts are independent of the scalar gate. Candidate tests cover stale instances, exact order, negative admission and workspace fencing. Add/catalog, cross-channel move, MAIN structural editing, native-only built-in editor coverage and keyboard navigation of slot rows remain open. Actual Windows runtime and exact-head CI are required before claiming this milestone qualified.

## FX rack functional candidate follow-up
The prior exact-head isolated native run 47042236777 compiled but failed the combined rack move identity assertion (6/7 CTest); ten other workflows passed. This candidate uses explicit typed move destination/slot and captured instance identity, with separate diagnostics per assertion. It adds canonical catalog selection (built-ins and scanned VST3), same- and cross-rack moves, MAIN structural admission and new-instance/catalog readback. Source and destination order must both settle. FX structural pending is separated from the scalar queue; device/graph authority may still reject a conflicting edit. No new scanner or catalog polling. Native catalog currently uses submenus; search/favorites/import/scan and preset workflows remain in the approved console. Native slot keyboard and actual runtime editor coverage, Windows FIELD and physical parity remain open. Candidate must pass exact-head CI before claiming qualified.
