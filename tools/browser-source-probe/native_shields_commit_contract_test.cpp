// SPDX-License-Identifier: AGPL-3.0-only
#include "native_shields_commit_contract.h"
using namespace armix::shields::qualification;
constexpr Stamp stamp(){Token t{};t[0]=7;Digest d{};d[0]=9;return {t,d,12,"https://fixture.test:444"};}
constexpr Plan plan(){return {schemaV1,stamp(),true,"default()","additional()"};}
constexpr Context context(){auto s=stamp();return {s,s.document,s.origin,true,true,false,true};}
constexpr bool once(){Slot x;return x.take(plan(),context())==Result::ready&&x.take(plan(),context())==Result::alreadyConsumed;}
static_assert(once());
static_assert(admit(plan(),context(),false)==Result::ready);
static_assert([]{auto c=context();c.mainWorld=false;return admit(plan(),c,false)==Result::wrongWorld;}());
static_assert([]{auto c=context();c.outermost=false;return admit(plan(),c,false)==Result::wrongWorld;}());
static_assert([]{auto c=context();c.opaque=true;return admit(plan(),c,false)==Result::wrongOrigin;}());
static_assert([]{auto c=context();c.liveOrigin="https://fixture.test";return admit(plan(),c,false)==Result::wrongOrigin;}());
static_assert([]{auto c=context();c.liveOrigin="http://fixture.test:444";return admit(plan(),c,false)==Result::wrongOrigin;}());
static_assert([]{auto c=context();c.liveDocument[0]=1;return admit(plan(),c,false)==Result::wrongDocument;}());
static_assert([]{auto c=context();c.commitStamp.document[0]=1;return admit(plan(),c,false)==Result::wrongDocument;}());
static_assert([]{auto c=context();c.commitStamp.policyEpoch++;return admit(plan(),c,false)==Result::stalePolicy;}());
static_assert([]{auto c=context();c.commitStamp.profile[0]=1;return admit(plan(),c,false)==Result::profileMismatch;}());
static_assert([]{auto p=plan();p.schema++;return admit(p,context(),false)==Result::invalidPlan;}());
static_assert([]{auto p=plan();p.defaultScript=std::string_view("x\0y",3);return admit(p,context(),false)==Result::invalidPlan;}());
static_assert([]{auto p=plan();p.enabled=false;Slot x;return x.take(p,context())==Result::disabled&&x.consumed;}());
static_assert([]{auto c=context();c.scriptsAllowed=false;return admit(plan(),c,false)==Result::disabled;}());
static_assert(!originShape("https://fixture.test/path"));
static_assert(!originShape("https://user@fixture.test"));
static_assert(!originShape("https://fixture.test?query"));
static_assert(!originShape("file:///fixture"));
static_assert(originShape("https://[::1]:444"));
static_assert([]{auto p=plan();p.stamp.policyEpoch=0;return admit(p,context(),false)==Result::stalePolicy;}());
static_assert([]{auto p=plan();p.stamp.profile={};return admit(p,context(),false)==Result::invalidPlan;}());
constexpr std::array<char,maxSourceBytes+1> oversized{};
static_assert([]{auto p=plan();p.defaultScript={oversized.data(),oversized.size()};return admit(p,context(),false)==Result::invalidPlan;}());
