# Native MON: audit of ordinary mixer edits

MON is a copy sink; MAIN's verified physical clock and the accepted ChannelId
graph still own rendering. A sink being armed is not a general edit lock.
A transaction should keep the old graph audible through preparation, prefer
an in-place swap when continuity can be proven, and otherwise transition only
at publication and resume the exact authorized destination. A rejected edit
retains the old mix. An operator STOP still wins over delayed recovery.

| Operator path | Audit result |
| --- | --- |
| New Empty / Default | Two missing admissions: armed standalone MON previously rejected live New; Default was offline-only. PR #1329 adds a same-device live transaction. A shared EXT/DLMS or custom programme cannot silently become a MAIN copy. |
| INPUT/source assignment, logical I/O, WIRE, bus create/delete | Native commands already use the shared continuity gateway. It tried to preserve MON but rejected every non-ASIO source, even a verified, already-open WASAPI primary. This change admits the exact WASAPI mode, epoch and stable endpoint and reuses the existing publication/rearm path. |
| Mixer Open / Save | Native verified ChannelId archives and Open use the dedicated live path. Unverified paths must not masquerade as live saves. |
| Modern FX rack and Track Package | Use the native channel-local transaction and live snapshots when the processor supports them. Unsupported processor state capture and legacy preset/Show operations still have explicit restrictions; do not invent a snapshot or clear these with a global flag. |
| MAIN tone / physical loopback | Retain isolation; a diagnostic should not send test PCM to a live stream. |
| Actual endpoint/clock loss, custom programme deleted, shared output changes | Hold existing authorization and resolve exact identities. Do not guess a new physical device/channel and call it resumed. |

ASIO restart/rebind remains its own verified path. The same-epoch WASAPI
admission is not a new hotplug authorization, DS compatibility claim, or a
guarantee of seamless transitions on hardware. Microsoft documents that two
devices may share a display name but have distinct
[endpoint IDs](https://learn.microsoft.com/en-us/windows/win32/coreaudio/endpoint-id-strings).

Physical check: add or remove a bus and repatch an input with MAIN backed by
shared WASAPI and a separate MON device, then repeat with ASIO MAIN. Verify
that MON either stays audible or resumes itself after the accepted graph
transition; explicit Stop must remain stopped. Then exercise New Empty /
Default with Maono and a standalone MAIN-copy MON independently.
