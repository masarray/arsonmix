// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
namespace arsonmix::optic {
enum class Character : unsigned { natural, banana, chipmunk, duck, baby, helium, grandpa, commander, dark, giant, alien, demon, ghost, count };
enum class Effect : unsigned { clean, elastic, grit, ring, mechanical, radio, megaphone, underwater, glitch, whisper, count };
enum class Space : unsigned { dry, studio, room, cavern, station, count };
struct Voice { const char* name; float pitch, formant; };
inline constexpr std::array<Voice,13> characters{{
 {"Natural",0,0},{"Banana",6,.68f},{"Chipmunk",12,.90f},{"Funny Duck",4,.85f},
 {"Tiny Baby",9,.72f},{"Helium",7,.95f},{"Cartoon Grandpa",-4,-.35f},
 {"Deep Human",-3,-.30f},{"Dark Voice",-5,-.48f},{"Giant",-8,-.8f},
 {"Tiny Alien",7,.48f},{"Demon",-12,-.72f},{"Ghost",2,-.2f}
}};
// Normalized candidate values, not acoustic qualification claims.
// Character amount scales pitch and formant, effect and space are independent.
struct Settings {
 Character character=Character::natural; Effect effect=Effect::clean; Space space=Space::dry;
 float characterAmount=1, effectAmount=0, spaceAmount=0, mix=1, outputDb=0;
 bool characterOn=true,effectOn=true,spaceOn=true;
 // Explicit wet-only creative voicing; historical factory acoustic profile is neutral.
 float voicing=0.f;
};
inline bool valid(const Settings& s) noexcept {
 if(unsigned(s.character)>=unsigned(Character::count)||unsigned(s.effect)>=unsigned(Effect::count)||unsigned(s.space)>=unsigned(Space::count))return false;
 for(float v:{s.characterAmount,s.effectAmount,s.spaceAmount,s.mix,s.voicing})if(!std::isfinite(v)||v<0||v>1)return false;
 return std::isfinite(s.outputDb)&&s.outputDb>=-24&&s.outputDb<=6;
}
struct Preset {const char* id;const char* name;const char* category;Settings sound;};
inline constexpr std::array<Preset,18> presets{{
 {"banana-crew","Banana Crew","Cartoon",{Character::banana,Effect::elastic,Space::dry,1,.10f,0}},
 {"chipmunk","Chipmunk","Cartoon",{Character::chipmunk,Effect::clean,Space::dry,1,0,0}},
 {"funny-duck","Funny Duck","Cartoon",{Character::duck,Effect::megaphone,Space::dry,1,.25f,0}},
 {"tiny-baby","Tiny Baby","Cartoon",{Character::baby,Effect::elastic,Space::dry,1,.12f,0}},
 {"helium","Helium","Cartoon",{Character::helium,Effect::clean,Space::dry,1,0,0}},
 {"cartoon-grandpa","Cartoon Grandpa","Cartoon",{Character::grandpa,Effect::grit,Space::dry,1,.15f,0}},
 {"commander","The Commander","Human",{Character::commander,Effect::grit,Space::studio,1,.18f,.12f}},
 {"dark-helmet","Dark Helmet","Creature",{Character::dark,Effect::mechanical,Space::room,1,.35f,.18f}},
 {"giant-ogre","Giant Ogre","Creature",{Character::giant,Effect::grit,Space::cavern,1,.32f,.20f}},
 {"cyber-robot","Cyber Robot","Machine",{Character::natural,Effect::ring,Space::dry,0,.82f,0}},
 {"mecha-shift","Mecha Shift","Machine",{Character::dark,Effect::mechanical,Space::station,1,.76f,.18f}},
 {"tiny-alien","Tiny Alien","Creature",{Character::alien,Effect::elastic,Space::station,1,.48f,.14f}},
 {"demon","Demon","Creature",{Character::demon,Effect::grit,Space::cavern,1,.55f,.35f}},
 {"ghost","Ghost","Creature",{Character::ghost,Effect::whisper,Space::cavern,1,.42f,.52f}},
 {"underwater","Underwater","World",{Character::natural,Effect::underwater,Space::room,0,.9f,.25f}},
 {"vintage-radio","Vintage Radio","World",{Character::natural,Effect::radio,Space::dry,0,.95f,0}},
 {"megaphone","Megaphone","World",{Character::natural,Effect::megaphone,Space::dry,0,.9f,0}},
 {"broken-robot","Broken Robot","Machine",{Character::natural,Effect::glitch,Space::dry,0,.82f,0}}
}};
// Preview service: control-thread only; output/mix never randomized.
// Explicit begin/keep/discard, no hidden destructive changes.
class Surprise {
 Settings original_{}; bool active_=false; std::uint32_t seed_=0x91e10da5u; std::size_t last_=presets.size();
public:
 bool active()const noexcept{return active_;}
 bool begin(const Settings& s)noexcept{if(active_||!valid(s))return false;original_=s;active_=true;last_=presets.size();return true;}
 bool next(Settings& out,bool lockCharacter=false,bool lockEffect=false,bool lockSpace=false)noexcept{
  if(!active_||!valid(out))return false;
  seed_^=seed_<<13;seed_^=seed_>>17;seed_^=seed_<<5;
  auto index=std::size_t(seed_%presets.size());if(index==last_)index=(index+1)%presets.size();last_=index;
  auto v=presets[index].sound;
  if(lockCharacter){v.character=original_.character;v.characterAmount=original_.characterAmount;v.characterOn=original_.characterOn;}
  if(lockEffect){v.effect=original_.effect;v.effectAmount=original_.effectAmount;v.effectOn=original_.effectOn;}
  if(lockSpace){v.space=original_.space;v.spaceAmount=original_.spaceAmount;v.spaceOn=original_.spaceOn;}
  v.mix=original_.mix;v.outputDb=original_.outputDb;out=v;return true;
 }
 bool keep()noexcept{if(!active_)return false;active_=false;return true;}
 bool discard(Settings& out)noexcept{if(!active_)return false;out=original_;active_=false;return true;}
};
} // namespace arsonmix::optic
