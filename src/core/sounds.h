/// @file core/sounds.h
/// @brief The catalogue of the synthesized sounds: a stable id, a name and a kind for each.
///
/// Ambience can silence every sound on its own (Ambience::setSoundOn), which is what sound-design
/// tooling needs. The ids are also meant to name the stems of a later external renderer (see
/// docs/ai/external-renderer-prep.md).

#pragma once
#include <cstdint>
#include <string_view>

#include "core/ambience_kind.h"

namespace dio {

/// One synthesized sound. A bed is a sound too. The order is that of kSoundInfos.
enum class SoundId : uint8_t {
  ForestWind, ForestRain, ForestStrike, ForestStrikeRumble, ForestFarThunder, ForestCrickets, ForestFlood,
  AquariumGlints, AquariumBubbles, AquariumNibble, AquariumWhale, AquariumKrakenGrowl,
  AquariumKrakenGulp, AquariumSubHiss, AquariumSubRotor, AquariumSubMachinery,
  DesertWind, DesertSand, DesertCrickets, DesertTornado, DesertWormGrowl, DesertWormBellow, DesertWormChew,
  DesertHelicopter, DesertShot,
  MoonDrone, MoonImpactThud, MoonImpactRumble, MoonImpactDebris, MoonAlien, MoonBigMeteor,
  MountainsWind, MountainsIce, MountainsStream, MountainsWhistle, MountainsEagle, MountainsWoodpecker,
  MountainsAvalancheRumble, MountainsAvalancheCrack, MountainsSqueal, MountainsYetiSteps, MountainsYetiRoar,
  CityTraffic, CityCar, CityHorn, CitySiren, CityWail, CityTrain, CityTrainHorn, CityTrainBrakes, CityTrainAir,
  CityPlane, CityFire, CityMonsterSteps, CityMonsterRoar, CityScreech, CityFlames,
  FireplaceRoar, FireplaceHiss, FireplaceCrackle, FireplacePop, FireplaceThump, FireplaceSplinter, FireplaceLand,
  FireplaceWater, FireplaceSteam, FireplaceBlow,
  Count  ///< the number of sounds, not a sound
};
/// Number of sounds.
inline constexpr int kSoundCount = static_cast<int>(SoundId::Count);

/// How a sound is made, which decides what a renderer outside the synth could do with it.
enum class SoundKind : uint8_t {
  Bed,      ///< noise or tone per speaker, from everywhere
  Object,   ///< a mono voice that is then placed
  Diffuse,  ///< noise per speaker, weighted towards a place
  Mixed     ///< an object part and a diffuse part
};

/// What is known about one sound.
struct SoundInfo {
  SoundId id;               ///< the sound
  std::string_view name;    ///< "scene.sound", unique
  AmbientKind scene;        ///< the scene it belongs to
  SoundKind kind;           ///< how it is made
  std::string_view what;    ///< a short description
};

/// Every sound, indexed by SoundId.
inline constexpr SoundInfo kSoundInfos[] = {
#define DIO_SOUND(id, name, scene, kind, what) {SoundId::id, name, AmbientKind::scene, SoundKind::kind, what}
    DIO_SOUND(ForestWind, "forest.wind", Forest, Bed, "wind in the trees"),
    DIO_SOUND(ForestRain, "forest.rain", Forest, Bed, "rain"),
    DIO_SOUND(ForestStrike, "forest.strike", Forest, Mixed, "lightning: ramp, roar and a long decay"),
    DIO_SOUND(ForestStrikeRumble, "forest.strike-rumble", Forest, Bed, "rumble after a strike"),
    DIO_SOUND(ForestFarThunder, "forest.far-thunder", Forest, Diffuse, "distant claps and the approaching rumble"),
    DIO_SOUND(ForestCrickets, "forest.crickets", Forest, Object, "three crickets (night)"),
    DIO_SOUND(ForestFlood, "forest.flood", Forest, Diffuse, "rushing water"),
    DIO_SOUND(AquariumGlints, "aquarium.glints", Aquarium, Bed, "tiny bubbles per speaker"),
    DIO_SOUND(AquariumBubbles, "aquarium.bubbles", Aquarium, Object, "rising bubbles"),
    DIO_SOUND(AquariumNibble, "aquarium.nibble", Aquarium, Object, "fish eating"),
    DIO_SOUND(AquariumWhale, "aquarium.whale", Aquarium, Object, "whale song"),
    DIO_SOUND(AquariumKrakenGrowl, "aquarium.kraken-growl", Aquarium, Object, "growl of the kraken"),
    DIO_SOUND(AquariumKrakenGulp, "aquarium.kraken-gulp", Aquarium, Object, "the kraken gulping: a click and glugs"),
    DIO_SOUND(AquariumSubHiss, "aquarium.sub-hiss", Aquarium, Diffuse, "leaking gas, low and muffled"),
    DIO_SOUND(AquariumSubRotor, "aquarium.sub-rotor", Aquarium, Diffuse, "propeller thrum under water"),
    DIO_SOUND(AquariumSubMachinery, "aquarium.sub-machinery", Aquarium, Object, "sonar ping, hull creak, valve clank and pump"),
    DIO_SOUND(DesertWind, "desert.wind", Desert, Bed, "dry wind"),
    DIO_SOUND(DesertSand, "desert.sand", Desert, Bed, "hiss of blown sand"),
    DIO_SOUND(DesertCrickets, "desert.crickets", Desert, Object, "two crickets (night)"),
    DIO_SOUND(DesertTornado, "desert.tornado", Desert, Diffuse, "roar of a tornado"),
    DIO_SOUND(DesertWormGrowl, "desert.worm-growl", Desert, Diffuse, "growl in the ground"),
    DIO_SOUND(DesertWormBellow, "desert.worm-bellow", Desert, Object, "bellow of the sandworm"),
    DIO_SOUND(DesertWormChew, "desert.worm-chew", Desert, Mixed, "chewing"),
    DIO_SOUND(DesertHelicopter, "desert.helicopter", Desert, Mixed, "rotor chop and whine"),
    DIO_SOUND(DesertShot, "desert.shot", Desert, Object, "rifle shot"),
    DIO_SOUND(MoonDrone, "moon.drone", Moon, Bed, "ground drone"),
    DIO_SOUND(MoonImpactThud, "moon.impact-thud", Moon, Object, "meteorite thud"),
    DIO_SOUND(MoonImpactRumble, "moon.impact-rumble", Moon, Bed, "rumble of the strike"),
    DIO_SOUND(MoonImpactDebris, "moon.impact-debris", Moon, Object, "pattering debris"),
    DIO_SOUND(MoonAlien, "moon.alien", Moon, Object, "warble of the alien"),
    DIO_SOUND(MoonBigMeteor, "moon.big-meteor", Moon, Diffuse, "falling meteor"),
    DIO_SOUND(MountainsWind, "mountains.wind", Mountains, Bed, "alpine wind"),
    DIO_SOUND(MountainsIce, "mountains.ice", Mountains, Bed, "ice crystals (snowstorm)"),
    DIO_SOUND(MountainsStream, "mountains.stream", Mountains, Bed, "stream"),
    DIO_SOUND(MountainsWhistle, "mountains.whistle", Mountains, Object, "icy whistle (snowstorm)"),
    DIO_SOUND(MountainsEagle, "mountains.eagle", Mountains, Object, "eagle cry (day)"),
    DIO_SOUND(MountainsWoodpecker, "mountains.woodpecker", Mountains, Object, "woodpecker drumming (day)"),
    DIO_SOUND(MountainsAvalancheRumble, "mountains.avalanche-rumble", Mountains, Diffuse, "avalanche rumble and roar"),
    DIO_SOUND(MountainsAvalancheCrack, "mountains.avalanche-crack", Mountains, Object, "cracking rock and thumps"),
    DIO_SOUND(MountainsSqueal, "mountains.squeal", Mountains, Object, "buried animal"),
    DIO_SOUND(MountainsYetiSteps, "mountains.yeti-steps", Mountains, Mixed, "stamping of the yeti"),
    DIO_SOUND(MountainsYetiRoar, "mountains.yeti-roar", Mountains, Object, "roar of the yeti"),
    DIO_SOUND(CityTraffic, "city.traffic", City, Bed, "traffic rumble and tyre hiss"),
    DIO_SOUND(CityCar, "city.car", City, Object, "passing car"),
    DIO_SOUND(CityHorn, "city.horn", City, Object, "car horn"),
    DIO_SOUND(CitySiren, "city.siren", City, Object, "ambulance"),
    DIO_SOUND(CityWail, "city.wail", City, Object, "fire engine"),
    DIO_SOUND(CityTrain, "city.train", City, Mixed, "train rumble and wheel knocks"),
    DIO_SOUND(CityTrainHorn, "city.train-horn", City, Object, "train horn"),
    DIO_SOUND(CityTrainBrakes, "city.train-brakes", City, Object, "brake squeal"),
    DIO_SOUND(CityTrainAir, "city.train-air", City, Diffuse, "air hiss of the train"),
    DIO_SOUND(CityPlane, "city.plane", City, Diffuse, "distant jet"),
    DIO_SOUND(CityFire, "city.fire", City, Mixed, "burning building"),
    DIO_SOUND(CityMonsterSteps, "city.monster-steps", City, Mixed, "stamping of the monster"),
    DIO_SOUND(CityMonsterRoar, "city.monster-roar", City, Object, "low roar of the monster"),
    DIO_SOUND(CityScreech, "city.screech", City, Object, "screech of the winged monster"),
    DIO_SOUND(CityFlames, "city.flames", City, Diffuse, "streams of fire"),
    DIO_SOUND(FireplaceRoar, "fireplace.roar", Fireplace, Bed, "low roar of the flames (by day) and breath of the embers"),
    DIO_SOUND(FireplaceHiss, "fireplace.hiss", Fireplace, Diffuse, "hiss of the flames (by day)"),
    DIO_SOUND(FireplaceCrackle, "fireplace.crackle", Fireplace, Object, "crackling wood and ticking embers"),
    DIO_SOUND(FireplacePop, "fireplace.pop", Fireplace, Object, "a twig breaking in the fire as it throws sparks"),
    DIO_SOUND(FireplaceThump, "fireplace.thump", Fireplace, Object, "a log settling: a deep thump"),
    DIO_SOUND(FireplaceSplinter, "fireplace.splinter", Fireplace, Object, "a log breaking: a few snaps and a shower of ticks"),
    DIO_SOUND(FireplaceLand, "fireplace.land", Fireplace, Object, "the broken half landing: a thump and the rattle of the logs"),
    DIO_SOUND(FireplaceWater, "fireplace.water", Fireplace, Diffuse, "the splash of water"),
    DIO_SOUND(FireplaceSteam, "fireplace.steam", Fireplace, Diffuse, "steam and the sizzle of the soaked wood"),
    DIO_SOUND(FireplaceBlow, "fireplace.blow", Fireplace, Diffuse, "air blown into the embers"),
#undef DIO_SOUND
};
static_assert(sizeof(kSoundInfos) / sizeof(kSoundInfos[0]) == kSoundCount, "one entry per SoundId");

/// What is known about a sound.
inline const SoundInfo& soundInfo(SoundId id) { return kSoundInfos[static_cast<int>(id)]; }

/// The sound of that name, or null.
inline const SoundInfo* findSound(std::string_view name) {
  for (const SoundInfo& s : kSoundInfos)
    if (s.name == name) return &s;
  return nullptr;
}

}  // namespace dio
