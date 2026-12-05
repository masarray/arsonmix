// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Target-wide C++ forced include for the private Windows FIELD candidate.
// Do not include from product code: that could split inline definitions.
// Visual Studio shares forced-include options across C and C++ sources.
// JUCE C sources must see no C++ headers or FIELD token substitutions.
#if defined(__cplusplus)
#if !defined(ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD) || !ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD || \
    !defined(ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH) || !ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH
#error ImmerSIB Natural Balance can only replace the approved EQ at the FIELD compiler seam
#endif
#if defined(FixedPaMusicalEq)
#error The private FIELD EQ alias must not already be active
#endif

#include "../sonku/SonKuFixedPaMusicalEq.h"
#include "ImmerSIBNaturalBalance.h"
#include <type_traits>

namespace armix::sonku { class SonKuSpatialCore; }
namespace armix::sonku::p102::field_detail {
template<class T,class=void> struct AlreadyDefined : std::false_type {};
template<class T> struct AlreadyDefined<T,std::void_t<decltype(sizeof(T))>> : std::true_type{};
static_assert(!AlreadyDefined<armix::sonku::SonKuSpatialCore>::value,
              "Include FIELD probe BEFORE the spatial core, in every app translation unit");
}

// The approved class remains defined and independently testable. Only the
// product-local EQ member in the spatial engine sees this temporary alias.
// Instantiate the exact pinned implementation; never patch the source tree.
#define FixedPaMusicalEq ImmerSIBNaturalBalance
#include "../sonku/SonKuSpatialCore.h"
#undef FixedPaMusicalEq
#endif // defined(__cplusplus)
