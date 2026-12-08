# Global Integrated FIELD — 2026-12-09

## Immutable runtime baseline

- Main: `2e8293debb83f65be13d29b2766e2a95933c61c2`, tree `28557e4a85586e56c36df964638a72b46329051a`.
- Runtime authority: one approved WebView /preview/ mixer, JUCE native audio graph and admitted built-in FX. No alternate SVG mixer or Browser runtime added.
- This receipt is documentation only. Candidate commit includes exactly the integrated runtime above; do not reset or cherry-pick superseded work.

## Reconciled admission

| Scope | Integrated PRs |
|---|---|
| Full internal FX inventory and smart VB-CABLE installer policy | #1148 #1151 |
| Dynamic EQ V4.6 and Windows macro compatibility | #1142 #1152 |
| Voice Changer V2.5; Multiband M3; RappSon package attestation | #1144 #1126 #1103 |
| Vocal Throw native Afterglow / HIT / offline reopen | #1147 #1153 #1157 |
| SoundPad LED peak decay | #1154 |
| FORGE native artwork, audition, serial rig and integrated admission | #1155 #1159 #1160 #1164 #1165 |
| Live IN/OUT/EXT/MON/WIRE, offline FX and internal source routing | #1156 #1158 #1161 #1163 #1167 |
| Audio I/O isolation, MAIN restore, one-shot help, callback liveness, endpoint intent | #1168 #1170 #1171 #1172 #1173 #1174 |

All listed integrations were merged to main. #1162 is superseded by #1164. The measured legacy footswitch anchor from stale #1118 already exists in main GuitarRigEditor.h; do not replay the old editor. Native SVG #1049 and Browser #1166/#1169 are separate draft product work with uncompleted integrated admission. Stale #1150/#1081 and independent research or tooling PRs are not wholesale merged. No accepted FX DSP reopened.

## Evidence and one requested lane

- Prior integrated FIELD #1172: [Windows success](https://github.com/masarray/arsonmix/actions/runs/48162837165). The current runtime differs in the ten source/test files of #1173/#1174; previous binary cannot represent current source.
- #1174 exact-head required gate passed; native PCM continuity regression at 44.1, 48 and 96 kHz passed. Merged tree matches the tested PR tree. [Native](https://github.com/masarray/arsonmix/actions/runs/48169195045), [UI](https://github.com/masarray/arsonmix/actions/runs/48169194990). Main [fast native](https://github.com/masarray/arsonmix/actions/runs/48178121464) passed; [post-merge Chromium](https://github.com/masarray/arsonmix/actions/runs/48178121604) was pending at intake.
- Owner explicitly requested a single integrated portable, so use only existing owner-comment FIELD dispatcher on the exact open candidate PR. Its reviewed workflow builds Release x64 ARMixConsole with BUILD_TESTING=OFF, validates the approved GUI, stages permitted factory bundles, independently verifies actual executable/ZIP and exact source provenance. No FAT, public release, duplicate native or installer run.
- Actual artifact and runtime verification pending until workflow completes. Physical test: existing saved session, MAIN recovery after Apply, ASIO/WASAPI callback liveness/recovery, live IN/OUT/EXT/MON/WIRE and FX operations, unaffected PCM, no repeated dialog, FX inventory/editor smoke. No physical PASS claimed.
- Installer VB-CABLE policy is integrated source only in a portable; it is not a new installer build. Public RC/release remain independent.
