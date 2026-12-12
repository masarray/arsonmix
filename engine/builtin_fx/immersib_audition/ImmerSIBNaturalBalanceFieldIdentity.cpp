// SPDX-License-Identifier: AGPL-3.0-only
#if !defined(ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD) || !ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD
#error A non-FIELD executable must never contain the ImmerSIB audition identity
#endif

// /INCLUDE retains this even with dead-stripping/LTO. No runtime invocation,
// processor API or state-schema change. Packaging verifies the cache and PE.
extern "C" {
extern const char armix_immersib_natural_balance_field_identity[] =
    "ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD_AUDITION_V2";
}
