# CRX3 updater qualification (development only)

This is an engineering qualification tool, not an installed BrowserRuntime update
service. It leaves the bundled, authenticated Brave Standard profile, current
browser/renderer code and PCM path untouched. It does **not** install components,
publish a public release, execute resources, automatically renew filters, or
replace an active engine.

## Trust and verification

* Use the independently reviewed Brave catalog revision
  `70528df4d81c381d5b8073eabe52f3a9ef64489c` and exact SHA-256
  `864219e416303d42f4573417bc7069b57adf4969a28f89c12e0d52af953120f0`.
  The seven Windows default list component IDs, full SHA-256 SPKI key pins,
  list-specific permission masks and first-party policy derive from those bytes.
  The resources component pin comes from Brave Core's official constants.
  New catalog membership, permissions or key rotation require a separate reviewed
  pin/compatibility update; unknown or mutated catalog data fails closed.
* Verify each full CRX3 package using the original developer key's full 256-bit
  SHA-256 pin, not just the 128-bit declared ID or a remote checksum. All supplied
  RSA-PKCS1-SHA256 / ECDSA-P256-SHA256 proofs must verify against the original
  signed-header bytes and exact archive bytes. The developer proof is required.
  Unknown proto fields, duplicate critical fields, malformed ZIPs, unknown paths,
  oversized documents, unsafe entries, and wrong manifest key/version are rejected.
  Only `manifest.json` and the named list/resource payload are consumed; there is
  no filesystem extraction, no executable launch and no script evaluation.
* The caller MUST supply independently trusted, complete per-component receipts
  for both the actual bundled snapshot and the last accepted snapshot, and their
  independently known SHA-256 pins. On first qualification the same actual
  bundled receipt may serve both roles. An older repository baseline is not a
  replacement for the actual installed floor. Never create a floor from a
  download response or trust a candidate receipt as an install receipt.
  Any rollback or same-version payload mutation rejects the whole candidate.
  A byte-identical same-version package is idempotent.
* All eight full signed packages must pass before producing a candidate. Limits
  bound CRX/header/manifest/list/resource sizes and aggregate packages/lists.
  The candidate preserves the exact signed CRX bytes, payload bytes, pinned
  catalog, profile, and provenance/hashes. It is published to a **new** path
  by fsync of the complete temporary archive followed by an exclusive hardlink
  on the same filesystem; failure to support that operation fails closed
  rather than replacing a known snapshot. There is no runtime active pointer
  or claim of power-loss recovery qualification.
* Optional explicit URL-plan acquisition accepts only reviewed HTTPS
  `crxdownload.brave.com/crx/blobs/` paths; no credentials, query, fragments,
  redirect, other hosts, proxy, cookies, compression or page/account data.
  Transfers have size/time budgets and require HTTP 200. Network metadata is
  not trusted for authenticity; CRX verification still runs on the exact bytes.
  A caller-supplied URL plan is **not** a periodic updater or an Omaha response.
  The component service may require product-specific authorization; do not
  impersonate Brave, bypass access restrictions or infer endpoint eligibility.

## Development check

Use a controlled engineering Python environment (3.10+, with the reviewed
`cryptography` dependency; local qualification used 50.0.0). This Python
package is **not** a BrowserRuntime, mixer or installer dependency. The ordinary
production build workflow is untouched. The existing Smart Release/Download Contracts (fast only)
CI lane runs these two suites in an isolated Python 3.12 environment
when their inputs or workflow change, with binary-only exact dependency pins
(`cryptography==50.0.0`, `cffi==2.1.1`, `pycparser==3.0`). The tests do not contact
component services or execute resources. For local qualification:

```sh
cd tools/browser-source-probe/ad_filter
python -m unittest -v test_verify_brave_crx3 test_stage_verified_crx_snapshot
```

The fixtures use newly generated real RSA/ECDSA test keys, test tampering and
wrong signatures, malformed/oversized packages, version replay/mutation,
catalog trust, exact proof/receipt retention, strict download-policy mocks and
exclusive-publication call order. They do not prove production Brave CRX package
interoperability, successful official network delivery, physical Windows
filesystem behavior, or native engine activation.

To produce a local candidate using exact reviewed inputs:

```sh
python stage_verified_crx_snapshot.py catalog.json bundled-receipt.json \
  "$BUNDLED_RECEIPT_SHA256" last-accepted-receipt.json \
  "$LAST_ACCEPTED_RECEIPT_SHA256" new-candidate.zip \
  --packages ./full-signed-crx-packages
```

The expected local filenames are `<component-id>.crx`. The two supplied
receipts must each contain `schema: 1` and a complete `components` map
of payload filename to version/SHA-256/byte count. For deliberate engineering
network qualification only, substitute `--explicit-url-plan reviewed-plan.json`
with a complete mapping from the eight pinned component IDs to explicit
official HTTPS CRX blob URLs. No automatic discovery is implemented.

For revalidation of an existing offline candidate, substitute `--candidate-cache ./previous-candidate.zip` with a **new** output archive path. The reader bounds central-directory count/size, archive and member sizes before decompression, checks exact pinned membership and re-verifies the original developer signatures against both independently trusted version floors. It recomputes the profile, copies of payloads and receipt from admitted signed bytes and rejects any altered unsigned mirror, including archives repacked with valid ZIP CRCs. Host code must still provide independently trusted installed floors; `SOURCE_RECEIPT.json` inside the candidate is not an installed receipt. This is the explicit future native cache-admission seam: the native worker must perform equivalent verification before compiling/publishing a cached candidate. The current Python tool never publishes an active pointer, executes a scriptlet, or changes the installed application.

## Native updater next

Before enabling in an installed browser, implement/update the authenticated
official acquisition and version floor as a native off-audio worker, verify the
exact package bytes and compile the full verified filter/resource candidate off
request/GUI/audio paths. Keep one coherent immutable snapshot of document,
default, additional and resource engines and generation/receipt. Atomically
publish only the verified complete engine to current readers after durable
commit, keep the last known good snapshot on any check/compile failure, and
reverify cached inputs on startup. A generation swap must not reload, seek,
stop, or change mixer/Browser PCM; verify site exceptions, document navigation
lifecycle, and fail-closed rejection in native tests. There is no periodic
scheduler, approved runtime downloader, crash-safe active cache/floor, or
atomic engine swap implemented by this qualification tool.

## Primary sources

- [Chromium CRX3 protocol](https://chromium.googlesource.com/chromium/src/+/HEAD/components/crx_file/crx3.proto)
  and [CRX3 verifier](https://chromium.googlesource.com/chromium/src/+/refs/heads/main/components/crx_file/crx_verifier.cc).
- [Brave exact reviewed list catalog](https://github.com/brave/adblock-resources/blob/70528df4d81c381d5b8073eabe52f3a9ef64489c/filter_lists/list_catalog.json).
- [Brave full resource/catalog public-key SHA-256 pins](https://github.com/brave/brave-core/blob/a112365133a389d3334ac7eeec1f5da9b9092240/components/brave_shields/core/common/brave_shield_constants.h).
- [Brave packager manifest format](https://github.com/brave/brave-core-crx-packager/blob/master/scripts/generateManifestForRustAdblock.js).
- [Brave component update service](https://github.com/brave/brave-browser/wiki/Component-Updater)
  and [official network allowlist](https://github.com/brave/brave-core/blob/master/browser/net/brave_network_audit_allowed_lists.h).
