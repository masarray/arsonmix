# Implementation strategy — native Enhancer / Sonic parity lock
2026-11-30 | Revision 2 | Authoritative execution order for PRD/ARD/TRD
Current status: NOT YET. Design and private source inventory only; no builds, renders, latency, CPU or listening tests executed.

| Milestone | Deliverable | Exit condition |
|---|---|---|
| R0 Reference lock | Exact private source manifest, effective recipe ledger, lawful reference build and pre-safety/creative PCM fixtures, baseline CPU | Source and approved binary provenance reconciled, all active stages mapped; repeatable renders captured. |
| R1 Exact creative port | Single native-ready core, minimal allowlisted exclusions, identical original control/profile mapping | Stage/PCM parity to pinned raw core, no limiter/denoise, zero added samples, exact documented differences vs full plugin. |
| R2 Sound acceptance | Matched/unmatched A/B with owner and corpus, optional isolated density-off experiment | Owner accepts baseline sound, no unexplained thinning, harshness, punch or stereo regression. Freeze gold. |
| R3 RT optimization | Profile measured hot spots, bounded parameter update and state, no callback alloc/lock; same recipe | Golden regression after every change; measured callback headroom on named hardware. No arbitrary performance target forcing sound degradation. |
| R4 Mixer product admission | Thin native adapter, existing WebView, preset/state integration, regression and physical FAT | Integrated functional tests, actual hardware and listening gates pass. |

## Implementation rules
1. Do not start a new enhancer from theory; direct port or mechanical extraction only. Use source/header/presets pinned together. Never derive from old docs alone.
2. Maintain an explicit stage inventory with source location, active runtime predicate, exact state dependencies, keep/remove decision, test case and difference. In private R0, freeze effective coefficients and scene/preset records; use source as single source of truth.
3. Compare exact core output first, VST after latency alignment only at non-limiting settings. The final limiter and denoise delay must not be recreated. Measure hot-input delta; user controls headroom.
4. Preserve internal density, serial EQ, generated Side and adaptive protections in baseline. Remove only independently prohibited stages. No arbitrary redesign of musical balance, preset mapping or macro curves.
5. No extra product features, new general DSP architecture or parallel realtime oracle. Use existing test fixtures and mixer contracts; no unrelated core refactor. Keep current reliability closing stream separate.
6. If benchmark fails, profile before changing math. If golden comparison fails, stop and identify first divergent stage; revert candidate optimization if necessary. Never lower parity bar to claim success. Improvements involving voicing require owner approval and before/after evidence.
7. Private source/recipe audit already held in sibling audit branch. Public PR contains strategy only. Record owner public redistribution authorization and license provenance before publishing any exact source/recipe. Do not silently assume bundle permission covers source.
8. Each milestone deliverable includes commit links, actual test results, remaining blockers. No merge, release or claim ALL FIXED without verified gates and owner approval.
