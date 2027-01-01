/// @file core/audition.cpp
/// @brief What each sound needs to be heard on its own.

#include "core/audition.h"

#include <algorithm>

namespace dio {

namespace {
/// The conditions a sound needs and how long it is played by default.
struct Needs {
  bool night = false, day = false;    ///< heard only at night, only by day
  bool storm = false, calm = false;   ///< heard only in rain or a storm, only without
  double seconds = 10;                ///< long enough for a one-off to die away
};

/// The needs of a sound.
Needs needsOf(SoundId id) {
  Needs n;
  switch (id) {
    case SoundId::ForestCrickets:
    case SoundId::DesertCrickets: n.night = true; break;
    case SoundId::ForestRain:
    case SoundId::DesertSand:
    case SoundId::MountainsIce:
    case SoundId::MountainsWhistle: n.storm = true; break;
    case SoundId::MountainsEagle: n.day = n.calm = true; n.seconds = 3; break;
    case SoundId::MountainsWoodpecker: n.day = n.calm = true; n.seconds = 2; break;
    case SoundId::AquariumNibble:
    case SoundId::AquariumKrakenGulp:
    case SoundId::DesertShot:
    case SoundId::MountainsSqueal:
    case SoundId::MoonAlien:
    case SoundId::CityHorn:
    case SoundId::FireplacePop: n.seconds = 2; break;
    case SoundId::FireplaceSplinter:
    case SoundId::FireplaceLand:
    case SoundId::FireplaceThump: n.seconds = 3; break;
    case SoundId::DesertWormChew:
    case SoundId::CityTrainHorn: n.seconds = 3; break;
    case SoundId::CityCar:
    case SoundId::MountainsYetiRoar:
    case SoundId::CityMonsterRoar:
    case SoundId::CityScreech: n.seconds = 5; break;
    case SoundId::DesertWormBellow: n.seconds = 5; break;
    case SoundId::AquariumBubbles: n.seconds = 6; break;
    case SoundId::AquariumWhale: n.seconds = 7; break;
    case SoundId::AquariumKrakenGrowl: n.seconds = 4; break;
    case SoundId::AquariumSubMachinery: n.seconds = 8; break;
    default: break;
  }
  return n;
}

/// Sets what drives a sound: levels in `p`, counters in `p` and the places of one-offs in `events`.
/// Sounds that are always on or run on the synth's own timers need nothing here.
void drive(SoundId id, const AuditionRequest& r, AmbientParams& p, std::vector<SoundEvent>& events) {
  const float level = r.level;
  auto once = [&](unsigned& counter) { counter = 1; };
  auto at = [&](EventKind kind) { events.push_back(SoundEvent{kind, r.x, r.y, 0.0f, 1.0f}); };
  switch (id) {
    case SoundId::ForestStrike:
    case SoundId::ForestStrikeRumble: once(p.flashes); at(EventKind::Flash); break;
    case SoundId::ForestFarThunder:
    case SoundId::AquariumKrakenGrowl:
    case SoundId::DesertWormGrowl: p.storm = level; break;
    case SoundId::ForestFlood:
    case SoundId::AquariumSubHiss:
    case SoundId::AquariumSubRotor:
    case SoundId::AquariumSubMachinery:
    case SoundId::DesertHelicopter:
    case SoundId::MoonBigMeteor:
    case SoundId::MountainsYetiSteps:
    case SoundId::MountainsYetiRoar:
    case SoundId::CityMonsterSteps:
    case SoundId::CityMonsterRoar: p.menace = level; break;
    case SoundId::AquariumNibble: once(p.nibbles); at(EventKind::Nibble); break;
    case SoundId::AquariumWhale: p.whale = level; break;
    case SoundId::AquariumKrakenGulp:
    case SoundId::DesertWormChew: once(p.crushes); at(EventKind::Crush); break;
    case SoundId::DesertTornado: p.tornado = level; break;
    case SoundId::DesertWormBellow: p.worm = level; break;
    case SoundId::DesertShot: once(p.shots); at(EventKind::Shot); break;
    case SoundId::MoonImpactThud:
    case SoundId::MoonImpactRumble:
    case SoundId::MoonImpactDebris: once(p.impacts); at(EventKind::Impact); break;
    case SoundId::MoonAlien: once(p.flashes); break;
    case SoundId::MountainsAvalancheRumble:
    case SoundId::MountainsAvalancheCrack: p.avalanche = level; break;
    case SoundId::MountainsSqueal: once(p.squeals); at(EventKind::Squeal); break;
    case SoundId::CitySiren: p.siren = level; break;
    case SoundId::CityWail: p.wail = level; break;
    case SoundId::CityTrain:
    case SoundId::CityTrainHorn: p.train = level; break;
    case SoundId::CityTrainBrakes:
      p.train = level;
      p.trainBrake = level;
      p.trainMotion = 0.5f;  // braking: still rolling, and the squeal's pitch is on its way down
      break;
    case SoundId::CityTrainAir: p.train = p.trainHiss = level; break;
    case SoundId::CityPlane: p.plane = level; break;
    case SoundId::CityFire: p.fire = level; break;
    case SoundId::CityScreech: p.menace = p.winged = level; break;
    case SoundId::CityFlames: p.menace = p.flames = level; break;
    case SoundId::FireplaceRoar:
    case SoundId::FireplaceCrackle: p.hearth = p.embers = level; break;
    case SoundId::FireplaceHiss: p.hearth = level; break;
    case SoundId::FireplaceThump: p.embers = level; break;
    case SoundId::FireplacePop: once(p.pops); at(EventKind::Pop); break;
    case SoundId::FireplaceSplinter: once(p.collapses); at(EventKind::Collapse); break;
    case SoundId::FireplaceLand: once(p.lands); at(EventKind::Land); break;
    case SoundId::FireplaceWater: p.water = level; break;
    case SoundId::FireplaceSteam: p.wet = level; break;
    case SoundId::FireplaceBlow: p.air = level; break;
    default: break;
  }
}
}  // namespace

bool parseSoundList(std::string_view list, std::vector<SoundId>& out, std::string& error) {
  out.clear();
  for (;;) {
    const size_t comma = list.find(',');
    const std::string_view name = list.substr(0, comma);
    const SoundInfo* info = findSound(name);
    if (!info) {
      error = "unknown sound '" + std::string(name) + "'";
      out.clear();
      return false;
    }
    out.push_back(info->id);
    if (comma == std::string_view::npos) return true;
    list.remove_prefix(comma + 1);
  }
}

std::optional<Audition> Audition::make(const AuditionRequest& r, std::string& error) {
  auto fail = [&](std::string why) -> std::optional<Audition> {
    error = std::move(why);
    return std::nullopt;
  };
  if (r.sounds.empty()) return fail("no sound selected");
  // (Written so that a NaN fails every check.)
  if (!(r.level > 0 && r.level <= 1)) return fail("the level must be above 0 and at most 1");
  if (!(r.x >= -kStageReach && r.x <= kStageReach && r.y >= 0 && r.y <= 1)) return fail("the position must be x -1.5 to 1.5 and y 0 to 1");
  if (!(r.seconds >= 0 && r.seconds <= 3600)) return fail("the length must be 0 to 3600 seconds");

  Audition a;
  a.request_ = r;
  const AmbientKind scene = soundInfo(r.sounds.front()).scene;
  const SoundInfo* night = nullptr;  // a sound that asks for each condition, for the message
  const SoundInfo* day = nullptr;
  const SoundInfo* storm = nullptr;
  const SoundInfo* calm = nullptr;
  double longest = 0;
  for (SoundId id : r.sounds) {
    const SoundInfo& info = soundInfo(id);
    if (info.scene != scene)
      return fail(std::string(info.name) + " and " + std::string(soundInfo(r.sounds.front()).name) + " are of different scenes");
    const Needs n = needsOf(id);
    if (n.night) night = &info;
    if (n.day) day = &info;
    if (n.storm) storm = &info;
    if (n.calm) calm = &info;
    longest = std::max(longest, n.seconds);
  }
  // The monster's roar and the screech take turns: with both, the second comes up to 6.5 s after the first starts.
  auto picked = [&](SoundId id) { return std::find(r.sounds.begin(), r.sounds.end(), id) != r.sounds.end(); };
  if (picked(SoundId::CityMonsterRoar) && picked(SoundId::CityScreech)) longest = std::max(longest, 9.0);
  if (day && (night || r.night)) return fail(std::string(day->name) + " is only heard by day");
  if (calm && (storm || r.storm)) return fail(std::string(calm->name) + " is not heard in a storm");

  AmbientParams& p = a.params_;
  p.kind = scene;
  p.night = (night || r.night) ? 1.0f : 0.0f;
  p.rain = (storm || r.storm) ? r.level : 0.0f;
  // Every continuous source stands at the asked place: a sound that does not follow the world ignores it.
  for (Emitter& e : p.emitters) e = Emitter{r.level, r.x, r.y, 0.0f, 0.0f};
  for (SoundId id : r.sounds) drive(id, r, p, a.events_);
  a.before_ = p;
  a.before_.flashes = a.before_.nibbles = a.before_.impacts = a.before_.crushes = a.before_.squeals = a.before_.shots = a.before_.pops = a.before_.collapses = a.before_.lands = 0;
  a.seconds_ = r.seconds > 0 ? r.seconds : longest;
  return a;
}

void Audition::prepare(Ambience& synth) const {
  synth.setAllSoundsOn(false);
  for (SoundId id : request_.sounds) synth.setSoundOn(id, true);
  // The synth takes the first counter values it sees as the starting point, so at least one frame
  // must be rendered with the counters at zero.
  constexpr int kBlock = 4800;
  std::vector<float> scratch(static_cast<size_t>(synth.layout().channels()) * kBlock);
  long long left = request_.fadeIn ? 1 : std::max(1LL, static_cast<long long>(request_.warmUpSeconds * synth.sampleRate()));
  while (left > 0) {
    const int n = static_cast<int>(std::min<long long>(left, kBlock));
    synth.render(before_, scratch.data(), n);
    left -= n;
  }
  for (const SoundEvent& e : events_) synth.event(e);
  for (SoundId id : request_.sounds) synth.trigger(id);
}

}  // namespace dio
