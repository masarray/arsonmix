# ArSonMix P2: isolated CEF stereo feasibility
This is a Windows-only, sandbox-required companion probe, not a mixer feature.
It builds against the pinned official SDK and plays a fixed offline WebAudio
fixture in a CEF Alloy browser. The receipt requires distinct 440 Hz left and
660 Hz right PCM at 48 kHz plus sandbox-bootstrap entry. The isolated probe uses
an autoplay override for the fixture only; production must not inherit it.
No external sites, system capture, driver setup, WebView2, mixer code or release
workflow is involved. A green hosted run is not clean-machine/manual acceptance:
still verify physical output is not duplicated, installed-Chrome independence
on a clean Windows VM, representative site/codecs and loss of a process during
live MAIN/MON audio before integrating Browser Source.

Official APIs: https://github.com/chromiumembedded/cef/blob/master/include/cef_audio_handler.h
and https://github.com/chromiumembedded/cef/blob/master/docs/sandbox_setup.md .

## P2b source-clock integration
BrowserPcmSource reuses AdaptiveClockBridge and ClockBridgeSizing. Actual CEF
48 kHz stereo now crosses an independent simulated 44.1 kHz render clock.
Receipt includes rendered L/R frequencies, frames, overflow and underflow.
Deterministic contract covers 44.1/48/96 kHz, source loss, immediate restart
and invalid format. Consumer-only discard retires stale-generation PCM;
initial capture packets can be lost while re-priming. Audible transition
quality and A/V sync need runtime evaluation. No physical endpoint or mixer
routing is involved. Product IPC, canonical Browser source identity (not
Music Player/SoundPad), MAIN/MON and browser failure isolation remain open.
Native workspace target: Figma V7 https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=403-9098
and #1049. One browser below full-width ribbon, splitter, pinned MAIN.
Keep untrusted browser content separate from the privileged mixer WebView.

### Optional Windows pause/resume audio diagnostic

From the built CEF runtime directory, run
`browser_workspace_smoke.exe ArSonBrowser.exe --resume-audio`.
The offline fixture plays two 1-second coded stereo bursts on separate user
inputs with more than two seconds of silence between them. The receipt
`browser-resume-pcm-receipt.json` reports signal samples through the canonical
mixer graph for cold start and after silence, allowing ±2% for chunk boundaries.
No public website is needed. This opt-in diagnostic is not a new release gate.
The diagnostic also polls WASAPI loopback on the current default multimedia
output, without rendering MAIN to that device. It reports 10 ms windows
matching the fixture tone at cold start and resume, plus a pre-play baseline
and the WASAPI HRESULT. PCM is not saved. Keep competing audio off during the
run and confirm the tested speaker is the default Windows multimedia endpoint.
Exit 20 means incomplete mixer PCM; 21 is an inconclusive endpoint check;
22 means direct fixture audio was detected. A zero count pertains only to the
monitored device. Verify other output configurations separately.

### Patched CEF qualification candidate (not a release runtime)

Apply `cef_prearm_audio_69a489b.patch` at the root of the CEF source tree
pinned to `69a489b1dd77e5af1f2523665120b4f882cd39d6` (Chromium
156.0.8078.129). Build the Windows SDK from that source, not the stock SDK,
then configure this standalone probe with that SDK and
`-DARMIX_CEF_PREARM_QUALIFICATION=ON`. Keep this runtime outside public packages.
Run the same `--resume-audio` diagnostic against stock and candidate runtimes.
The candidate must show complete mixer PCM and zero direct endpoint tone on
both starts, with a valid Windows endpoint measurement. Also confirm normal
navigation and playback, unchanged MAIN, and clean browser shutdown on Windows.

The candidate starts the existing CEF per-page loopback before loading content,
waits for its first PCM packet (it may be silence), and keeps that one capture
stream across pauses. If no capture arrives within eight seconds or it fails,
only the test browser closes. No synthetic keepalive sound, global mute or
new mixer route is used. Stock/package configurations are unchanged by default.


### Renderer-lifecycle failure regression (local fixture only)

Run `browser_workspace_smoke.exe ArSonBrowser.exe --renderer-hang` against the
exact stock CEF candidate. The fixture first transfers audio through the actual
canonical MIC+Browser graph, then stalls its isolated page's JS thread and
sends another input. Require the CEF renderer fault receipt while the broker
heartbeat has advanced, and clean Browser retirement with MIC PCM continuing.
This does not claim success for a network/media-decoder stall or for YouTube
streaming. The normal smoke's suspended broker thread tests a different fault.

For a reported multi-minute freeze, record app/runtime commit and CEF version,
visible/hidden state, whether UI interaction works and whether MIC/Browser PCM
continues. Exercise 30–60 minutes of local media (continuous PCM/video, pause,
seek, hide/show, track transitions) and authorized streaming, noting media
clock/buffering status, renderer/broker health, and PCM producer/consumer
progress separately. Use the Chromium Media pipeline's actual indicators:
https://github.com/chromium/chromium/blob/main/media/README.md and
https://raw.githubusercontent.com/chromiumembedded/cef/8078/include/cef_request_handler.h.
A silent or static page, pause, ended track, or temporary network buffering is
not itself a renderer failure. Never refresh on missing video paint alone
(OSR deliberately stops painting when hidden). If the media clock is stalled
with a responsive renderer, investigate demux/decoder/network and PCM clocks
before designing bounded media recovery. Preserve the user's page/playback
intent; do not add blanket timer/energy-saver disabling, periodic reloads, or
changes to the primary mixer/audio callback. Existing visible-session retry
budget remains the sole broker restart owner; hidden-session recovery needs
separate playback-intent evidence rather than guessing from silence.

The existing Copy Browser startup timing menu now retains the last fault's
reason, uptime, visibility and fault-time job-memory peak/budget and IPC
counters across an automatic visible-session restart. These are local-only
receipts, not proof of out-of-memory or a specific cause; no URL or credentials
are included and no memory-budget change is made.


### Preventive viewport and memory work (freeze audit follow-up)
CEF's [OnPaint contract](https://raw.githubusercontent.com/chromiumembedded/cef/8078/include/cef_render_handler.h)
provides the complete BGRA buffer and pixel damage. The existing broker copied
all pixels twice for every paint, even when only a small control changed. The
broker now carries one bounded damage rectangle across missed publications.
First paint, new document, resize and popup recomposition retain complete
pixels; the existing mailbox ABI and host reader are unchanged. Full-screen
video, where damage is full-frame, still uses the contiguous memcpy path.
No extra bitmap, timer or work on the mixer audio callback.

The Windows [job memory limit](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-jobobject_basic_limit_information)
rejects commit requests above the ceiling. The prior maximum was 3 GiB on
every machine. Keep the old baseline on low-memory/pressure systems and permit
up to 6 GiB only from physical and commit headroom, after reserve. The
[MEMORYSTATUSEX](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-sysinfoapi-memorystatusex)
read occurs once at launch. No memory is preallocated by this change and
sandbox/job isolation is unchanged. A larger ceiling does not prove a memory
limit caused the reported freeze. Fault-time peak/budget remains visible.

Run the exact CEF executable with `browser_workspace_smoke.exe ArSonBrowser.exe --soak-60`
for quick commissioning and `--soak` for 30 minutes. The synthetic offline
fixture starts an uninterrupted tone and animated small rectangle. Five-second
windows require healthy broker, actual advancing Browser PCM, real MAIN graph
with independent MIC, and advancing OSR serial while visible; the middle
interval hides the browser without stopping audio. Output is
`browser-viewport-soak-receipt.json`. This exercises presentation/PCM continuity,
not YouTube/CDN, media demux/codec or physical ASIO. Follow with authorized
real media qualification, including audio/video both stalled versus video-only,
pause/seek, playlist transition and background playback. Chromium's
[buffering-state model](https://chromium.googlesource.com/chromium/src/+/refs/heads/main/media/base/buffering_state.h)
distinguishes transient packet/decoded-frame starvation from an unresponsive
renderer. Never refresh an ordinary buffering or paused media element merely
because there are no paints or PCM packets; a decoder/network incident must
be diagnosed against the actual media state and PCM clock.

### Playback gap qualification
The synthetic soak additionally measures the longest observed no-progress intervals independently for actual broker PCM write sequence, ingress transferred frames, real Browser contribution in MAIN, and visible OSR frame serial. PCM limits are 1000 ms; visible frame limit is 1500 ms; hidden viewport presentation alone is exempt. An interval at or over the limit fails even if five-second aggregate throughput later catches up. `browser-viewport-gap-receipt.json` records per-stream maxima and limits on success or gap failure, including fault stage in the existing failure receipt. This is an engineering regression threshold for multi-second stalls, not sample-perfect audio, decoder/network playback or real-device latency certification. The pure C++ test includes a negative trace and hidden/visible rearm.
