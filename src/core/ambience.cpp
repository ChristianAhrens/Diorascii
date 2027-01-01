/// @file core/ambience.cpp
/// @brief Procedurally synthesized ambient sound.

#include "core/ambience.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/spatializer.h"
#include "core/world.h"

namespace dio {

namespace {
constexpr double kTwoPi = 6.283185307179586;

/// White noise, -1 to 1.
float noise(Rng& r) { return static_cast<float>(r.uniform() * 2.0 - 1.0); }

/// Soft limiter that keeps the mix within -1 to 1.
float softClip(float x) { return std::tanh(x); }

/// The level of a mono sound that was once added to both ears: at the middle of the stage in stereo the
/// panning gains are 1/sqrt(2) each, so such a sound is scaled by sqrt(2) to stay as loud as it has always been.
constexpr float kStereoRef = 1.41421356f;

/// The direction of a stereo pan position (0 hard left, 1 hard right) in the synth's own constant-power
/// law: in a stereo layout the spatializer reproduces exactly that pan.
Source panSource(float pan) {
  Source s;
  s.azimuth = std::asin(std::clamp(2.0f * pan - 1.0f, -1.0f, 1.0f)) * 180.0f / 3.14159265f;
  return s;
}

/// A cricket's chirp: bursts of short pulses on a high carrier, in [0, 1].
float cricket(double t, double burstHz, double pulseHz, double carrierHz) {
  const double burst = std::fmod(t * burstHz, 1.0);
  if (burst > 0.35) return 0.0f;  // silent between bursts
  const double pulse = std::fmod(t * pulseHz, 1.0);
  const double env = pulse < 0.6 ? std::sin(pulse / 0.6 * kTwoPi / 2.0) : 0.0;
  return static_cast<float>(env * std::sin(kTwoPi * carrierHz * t));
}
}  // namespace

void Ambience::clap(double delay, double gain, bool strike) {
  Thunder& th = *std::min_element(std::begin(thunder_), std::end(thunder_),
                                  [](const Thunder& a, const Thunder& b) { return a.start < b.start; });
  th.start = t_ + delay;
  th.gain = gain;
  th.strike = strike;
  // The rumble of a strike overhead follows the crack at once, through the crackle that leads into it.
  const double lag = strike ? 0.08 : 0.0;
  th.swellAt[0] = lag;
  // A strike's rumble keeps close behind its roar; a far clap rolls on for longer.
  th.swellAt[1] = lag + (strike ? rng_.range(0.4, 0.9) : rng_.range(0.6, 1.4));
  th.swellAt[2] = lag + (strike ? rng_.range(1.1, 2.0) : rng_.range(1.6, 2.8));
  th.swellGain[0] = 1.0;
  th.swellGain[1] = rng_.range(0.4, 0.8);
  th.swellGain[2] = rng_.range(0.2, 0.5);
  // A crackle that leads the crack into the rumble and lasts about a second. (Drawn from the effects' dice, so that the
  // timing of everything else is as it was.)
  for (int i = 0; i < 5; ++i) {
    th.tearAt[i] = 0.02 + 0.16 * i + fxRng_.range(0.0, 0.1);
    th.tearGain[i] = std::pow(0.72, i) * fxRng_.range(0.7, 1.2);
    th.tearTau[i] = fxRng_.range(0.05, 0.14);
  }
}

void Ambience::thunderLevels(float crack[2], float tear[2], float rumble[2], float& snap, float& snapAge, float& farAge, bool& strikeLive) const {
  crack[0] = crack[1] = tear[0] = tear[1] = rumble[0] = rumble[1] = snap = 0;
  snapAge = farAge = 99.0f;
  strikeLive = false;
  for (const Thunder& th : thunder_) {
    const double t = t_ - th.start;
    if (th.strike && th.gain > 0 && t >= -1.0 && t <= 9.0) strikeLive = true;
    if (th.gain <= 0 || t < 0 || t > 9) continue;
    const int part = th.strike ? 0 : 1;  // a strike is heard where it struck, a far clap where the storm is
    if (th.strike) {
      crack[0] += static_cast<float>(th.gain * std::exp(-t * 30.0));  // the first crack is sharp and dies away at once
    } else {
      // A far clap is the strike's crack from a distance: the same tick, build-up, plateau and decay, shorter because the
      // sky swallows the end, and darker and softer (see the render).
      const double tick = 0.6 * (1 - std::exp(-t / 0.0002)) * std::exp(-t / 0.003);
      const double ramp = t < 0.03 ? 0.0 : t < 0.16 ? std::pow((t - 0.03) / 0.13, 2.0) : 1.0;
      const double body = t < 0.5 ? ramp : std::exp(-(t - 0.5) * 1.6);
      crack[1] += static_cast<float>(th.gain * (tick + body));
      farAge = std::min(farAge, static_cast<float>(t));
    }
    if (th.strike && t < 5.0) {
      // The snap, shaped after a recording of a close strike: a tick, a crackle that builds over about 150 ms, a loud plateau of broadband
      // roar for half a second and then a long decay (about 9 dB a second), while the high end fades first (see the render).
      const double tick = 0.6 * (1 - std::exp(-t / 0.0002)) * std::exp(-t / 0.003);
      const double ramp = t < 0.03 ? 0.0 : t < 0.16 ? std::pow((t - 0.03) / 0.13, 2.0) : 1.0;
      const double body = t < 0.7 ? ramp : std::exp(-(t - 0.7) * 1.25);
      const double second = t > 0.22 ? 0.4 * std::exp(-(t - 0.22) / 0.08) : 0.0;  // the second flash
      snap += static_cast<float>(th.gain * (tick + body + second));
      snapAge = std::min(snapAge, static_cast<float>(t));
    }
    if (t < 2.5) {
      for (int i = 0; i < 5; ++i) {
        const double s = t - th.tearAt[i];
        if (s > 0) tear[part] += static_cast<float>(th.gain * th.tearGain[i] * (1 - std::exp(-s / 0.002)) * std::exp(-s / th.tearTau[i]));
      }
    }
    for (int i = 0; i < 3; ++i) {  // rolling swells, each slowly fading
      const double s = t - th.swellAt[i];
      if (s > 0) rumble[part] += static_cast<float>(th.swellGain[i] * th.gain * (1 - std::exp(-s * (th.strike ? 8.0 : 12.0))) * std::exp(-s * (th.strike ? 0.9 : 0.7)));
    }
  }
}

AmbientParams ambientFor(const World& world) {
  AmbientParams p;
  const std::string& name = world.scene().name;
  if (name == "forest") p.kind = AmbientKind::Forest;
  else if (name == "aquarium") p.kind = AmbientKind::Aquarium;
  else if (name == "desert") p.kind = AmbientKind::Desert;
  else if (name == "moon") p.kind = AmbientKind::Moon;
  else if (name == "mountains") p.kind = AmbientKind::Mountains;
  else if (name == "city") p.kind = AmbientKind::City;
  else if (name == "fireplace") p.kind = AmbientKind::Fireplace;
  const Light l = world.light();
  p.night = world.scene().airless ? 0.0f : static_cast<float>(std::clamp(1.0 - l.sun * 2.0, 0.0, 1.0));  // the moon sounds the same all day
  p.rain = world.raining() ? 1.0f : 0.0f;
  p.flashes = world.flashCount();
  p.storm = static_cast<float>(world.stormProximity());
  p.nibbles = static_cast<unsigned>(world.foodEatenCount());
  p.whale = static_cast<float>(world.nearness("whale"));
  p.tornado = static_cast<float>(world.nearness("tornado"));
  p.impacts = world.impactCount();
  p.avalanche = static_cast<float>(world.avalancheLevel());
  p.worm = static_cast<float>(world.nearness("sandworm"));
  p.siren = static_cast<float>(world.nearness("siren"));
  p.wail = static_cast<float>(world.nearness("wail"));
  p.train = static_cast<float>(world.nearness("train"));
  const World::TrainSound ts = world.trainSound();
  p.trainMotion = static_cast<float>(ts.motion);
  p.trainBrake = static_cast<float>(ts.brake);
  p.trainHiss = static_cast<float>(ts.hiss);
  p.plane = static_cast<float>(world.nearness("plane"));
  p.fire = static_cast<float>(world.fireLevel());
  p.crushes = world.crushCount();
  p.squeals = world.squealCount();
  p.menace = static_cast<float>(std::max({world.toxinLevel(), world.floodLevel(), world.rotorLevel(), world.yetiLevel(), world.titanLevel(), world.asteroidLevel()}));
  p.shots = world.shotCount();
  p.flames = static_cast<float>(world.flameLevel());
  p.winged = static_cast<float>(world.nearness("winged_titan"));
  if (const Fireplace* f = world.fireplace()) {  // the fire: how it burns, the water and the wood
    const float flare = static_cast<float>(f->flare());
    p.hearth = std::min(1.0f, static_cast<float>(f->flame()) * (1.0f + 0.3f * flare) + 0.6f * flare);
    p.embers = static_cast<float>(f->glow());
    p.sparks = static_cast<float>(f->collapseLevel());
    p.water = static_cast<float>(f->hiss());
    p.wet = static_cast<float>(f->wet());
    p.air = static_cast<float>(f->air());
    p.pops = f->crackCount() / 3;  // a twig is heard breaking at every third spark-throwing crack: the crackling covers the rest
    p.collapses = f->collapseCount();
    p.lands = f->landCount();
  }
  for (int k = 0; k < kEmitterKeys; ++k) p.emitters[k] = world.emitter(static_cast<EmitterKey>(k));
  return p;
}

Ambience::Ambience(int sampleRate, uint64_t seed, const Layout& layout)
    : layout_(layout), rate_(sampleRate), noiseScale_(std::sqrt(static_cast<float>(sampleRate) / 48000.0f)), rng_(seed) {
  for (int c = 0; c < kMaxChannels; ++c) {
    bedRng_[c] = Rng(seed ^ (0xD1B54A32D192ED03ull * static_cast<uint64_t>(c + 1)));
    microRng_[c] = Rng(seed ^ (0x9E3779B97F4A7C15ull * static_cast<uint64_t>(c + 7)));
    // The moon pad's phase offset of chain c: 0 and 0.9 for the stereo pair, as it has always been, and
    // then steps of the golden angle, which keep any two chains as far apart in phase as 16 can be.
    const double offset = c < 2 ? 0.9 * c : std::fmod(0.9 + 2.399963229728653 * (c - 1), kTwoPi);
    padCos_[c] = std::cos(offset);
    padSin_[c] = std::sin(offset);
  }
  setAllSoundsOn(true);
  std::fill(feed_, feed_ + kMaxChannels, static_cast<int8_t>(kSilent));
  std::fill(speakerOf_, speakerOf_ + kMaxChannels, -1);
  fxRng_ = Rng(seed ^ 0xA24BAED4963EE407ull);
  stormAt_.spread = 0.7f;  // the far storm is wide
  // The crickets stand at fixed places on the ground in the surrounds (rooms only; a stereo pair keeps them in both ears).
  const float cricketAt[3] = {-112.0f, 105.0f, 158.0f};
  for (int i = 0; i < 3; ++i) place_[kCricket0 + i].src.azimuth = cricketAt[i];
  place_[kDesertCricket0].src.azimuth = -125.0f;
  place_[kDesertCricket0 + 1].src.azimuth = 100.0f;
  std::fill(rainShape_, rainShape_ + kMaxChannels, 1.0f);
  for (Place& pl : place_) pl.v = SpatialVoice(rate_);
  // How far the chains of each scene wander in level, slowly, so that wind and storms drift around the room.
  driftDepth_[static_cast<int>(AmbientKind::Forest)] = 0.3f;
  driftDepth_[static_cast<int>(AmbientKind::Aquarium)] = 0.25f;
  driftDepth_[static_cast<int>(AmbientKind::Desert)] = 0.3f;
  driftDepth_[static_cast<int>(AmbientKind::Moon)] = 0.1f;
  driftDepth_[static_cast<int>(AmbientKind::Mountains)] = 0.3f;
  driftDepth_[static_cast<int>(AmbientKind::City)] = 0.1f;
  driftDepth_[static_cast<int>(AmbientKind::Fireplace)] = 0.15f;
  route();
  std::copy(routeTarget_, routeTarget_ + kMaxChannels, routeGain_);  // the first layout needs no fade-in
  bassK_ = coeff(1.0f / spatial::kLfeCutoffHz / 6.28f);
  lowDeep_ = coeff(1.0f / 55.0f / 6.28f);
  lowWhale_ = coeff(1.0f / 900.0f / 6.28f);
  lowMachinery_ = coeff(1.0f / 1500.0f / 6.28f);
  lowKraken_ = coeff(1.0f / 900.0f / 6.28f);
  lowGravel_ = coeff(1.0f / 350.0f / 6.28f);
  {
    const float hz[3] = {110.0f, 300.0f, 700.0f};  // the kraken's throat: three resonances
    for (int i = 0; i < 3; ++i) krakenRes_[i] = 2.0f * std::sin(3.14159265f * hz[i] / static_cast<float>(rate_));
  }
  lowSandCut_ = coeff(1.0f / 1200.0f / 6.28f);
  lowSandTop_ = coeff(1.0f / 4000.0f / 6.28f);
  lowTornado_ = coeff(1.0f / 170.0f / 6.28f);
  lowMoon_ = coeff(1.0f / 120.0f / 6.28f);
  lowHearth_ = coeff(1.0f / 110.0f / 6.28f);      // the flames' roar
  lowHissCut_ = coeff(1.0f / 1200.0f / 6.28f);    // their hiss: from about 1.2 kHz ...
  lowHissTop_ = coeff(1.0f / 6000.0f / 6.28f);    // ... to about 6 kHz (two stages: the recording has little above 10 kHz)
  lowStream_ = coeff(1.0f / 4500.0f / 6.28f);     // the splash of water: up to 4.5 kHz ...
  lowStreamCut_ = coeff(1.0f / 300.0f / 6.28f);   // ... from 300 Hz
  lowBlow_ = coeff(1.0f / 2400.0f / 6.28f);       // the breath blown into the embers: up to 2.4 kHz ...
  lowBlowCut_ = coeff(1.0f / 260.0f / 6.28f);     // ... from 260 Hz
  lowFizz_ = coeff(1.0f / 3000.0f / 6.28f);       // the grains of the sizzle
  lowFizzCut_ = coeff(1.0f / 2500.0f / 6.28f);    // the steam's hiss from 2.5 kHz
  lowCrackleTop_ = coeff(1.0f / 7000.0f / 6.28f); // the crackling has little above 7 kHz
  lowRoar_ = coeff(1.0f / 600.0f / 6.28f);
  lowHiss_ = coeff(1.0f / 500.0f / 6.28f);
  lowFloodMid_ = coeff(1.0f / 480.0f / 6.28f);
  lowChop_ = coeff(1.0f / 650.0f / 6.28f);
  lowThump_ = coeff(1.0f / 190.0f / 6.28f);
  lowFlameTop_ = coeff(1.0f / 2800.0f / 6.28f);
  lowFlameBottom_ = coeff(1.0f / 320.0f / 6.28f);
  roarGritCoef_ = coeff(1.0f / 260.0f / 6.28f);
  lowFlameRip_ = coeff(1.0f / 160.0f / 6.28f);
  lowCrunch_ = coeff(1.0f / 480.0f / 6.28f);
  lowCrunchTop_ = coeff(1.0f / 800.0f / 6.28f);
  lowCar_ = coeff(1.0f / 230.0f / 6.28f);
  lowCarMid_ = coeff(1.0f / 1500.0f / 6.28f);
  lowCarTop_ = coeff(1.0f / 450.0f / 6.28f);
  lowEngine_ = coeff(1.0f / 480.0f / 6.28f);
  lowHorn_ = coeff(1.0f / 2600.0f / 6.28f);
  lowTrain_ = coeff(1.0f / 130.0f / 6.28f);
  lowTrainBand_ = coeff(1.0f / 1300.0f / 6.28f);
  lowKlack_ = coeff(1.0f / 200.0f / 6.28f);
  lowFire_ = coeff(1.0f / 420.0f / 6.28f);
  lowJet_ = coeff(1.0f / 700.0f / 6.28f);
  lowSqueal_ = coeff(1.0f / 1800.0f / 6.28f);
  lowSlide_ = coeff(1.0f / 95.0f / 6.28f);
  lowSlideMid_ = coeff(1.0f / 900.0f / 6.28f);
  lowStreamTop_ = coeff(1.0f / 1300.0f / 6.28f);
  lowStreamBottom_ = coeff(1.0f / 380.0f / 6.28f);
  lowIce_ = coeff(1.0f / 2500.0f / 6.28f);
}

void Ambience::route() {
  // The directional speaker nearest the left and right of the room play chains 0 and 1, which carry
  // the voices as well as the bed; every other directional speaker gets a bed chain of its own, in
  // output order; the LFE channel plays the bass of all of them.
  int8_t next[kMaxChannels];
  int* speakerOf = speakerOf_;  // the output channel of each chain
  std::fill(next, next + kMaxChannels, static_cast<int8_t>(kSilent));
  std::fill(speakerOf, speakerOf + kMaxChannels, -1);
  int left, right, used = 2;
  if (layout_.stereoPair(left, right)) {
    if (left == right) {
      next[left] = kBoth;
    } else {
      next[left] = 0;
      next[right] = 1;
    }
    speakerOf[0] = left;
    speakerOf[1] = right;
  }
  for (int c = 0; c < layout_.channels(); ++c) {
    if (next[c] != kSilent) continue;
    if (c == layout_.lfeIndex()) next[c] = kBass;
    else if (layout_.speaker(c).isDirectional() && used < kMaxChannels) {
      speakerOf[used] = c;
      next[c] = static_cast<int8_t>(used++);
    }
  }
  chains_ = used;

  // The level of every chain in every scene: the rear a little quieter, the centre not to form a
  // phantom image, the heights by how much of the scene's bed is overhead (none for the aquarium).
  static constexpr float kHeightShare[kAmbientKinds] = {0.0f, 0.6f, 0.5f, 0.7f, 0.4f, 0.7f, 0.0f, 0.3f};
  for (int k = 0; k < kAmbientKinds; ++k) {
    liveMask_[k] = 0;
    for (int ch = 0; ch < kMaxChannels; ++ch) {
      float t = 0;
      if (ch < 2) {
        t = 1.0f;  // the stereo pair is the synth as it always was
      } else if (ch < chains_) {
        const Speaker& sp = layout_.speaker(speakerOf[ch]);
        if (sp.elevation > 1.0f) t = kHeightShare[k];
        else if (std::fabs(sp.azimuth) > 100.0f) t = 0.85f;
        else if (std::fabs(sp.azimuth) < 5.0f) t = 0.7f;
        else t = 1.0f;
      }
      trim_[k][ch] = t;
      if (k == static_cast<int>(AmbientKind::Forest) && ch >= 2 && ch < chains_) {  // the rain falls from above: overhead most, in front least
        const Speaker& rs = layout_.speaker(speakerOf[ch]);
        rainShape_[ch] = rs.elevation > 1.0f ? 1.5f : std::fabs(rs.azimuth) < 50.0f ? 0.8f : 1.0f;
      }
      if (t > 0) liveMask_[k] |= 1u << ch;
    }
  }
  stereoRef_ = layout_.channels() == 1 ? 1.0f : kStereoRef;  // a single speaker plays the mean of the old stereo pair, so a placed sound is not doubled there
  updateDrift();
  for (Place& pl : place_) pl.v.setTarget(layout_, forLayout(pl.src), false);  // placed sounds glide to their place in the new layout

  for (int c = 0; c < kMaxChannels; ++c) {
    routeTarget_[c] = next[c] == kSilent ? 0.0f : 1.0f;
    if (next[c] != feed_[c]) routeGain_[c] = 0;  // a channel with a new role fades in
    feed_[c] = next[c];
  }
}

void Ambience::updateDrift() {
  for (int k = 0; k < kAmbientKinds; ++k) {
    for (int ch = 0; ch < kMaxChannels; ++ch) {
      // The stereo pair does not drift. The others swell and ebb at slightly different, very slow
      // rates and phases, so the wind seems to move round the room.
      const double wave = ch < 2 ? 0.0 : std::sin(kTwoPi * (0.045 + 0.0137 * ch) * t_ + 1.9 * ch);
      bedGain_[k][ch] = trim_[k][ch] * (1.0f + driftDepth_[k] * static_cast<float>(wave));
    }
  }
}

Source Ambience::stageSource(float x, float y, float spread, float lfeSend) {
  Source s;
  const float ax = std::fabs(x);
  // The screen is a window of +-45 degrees; beyond it the sound moves round to the side (110 degrees at the limit).
  const float az = ax <= 1.0f ? ax * 45.0f : 45.0f + (std::min(ax, kStageReach) - 1.0f) * (110.0f - 45.0f) / (kStageReach - 1.0f);
  s.azimuth = x < 0 ? -az : az;
  s.elevation = std::clamp(y, 0.0f, 1.0f) * 60.0f;
  s.spread = spread;
  s.lfeSend = lfeSend;
  return s;
}

void Ambience::aim(int id, const Source& src) {
  Place& pl = place_[id];
  pl.src = src;
  pl.v.setTarget(layout_, forLayout(src), !pl.on);
  pl.on = true;
}

void Ambience::stepPlaces() {
  const int n = layout_.channels();
  for (Place& pl : place_)
    if (pl.on) pl.v.step(n);
}

float Ambience::weight(int id, int chain) const {
  const Place& pl = place_[id];
  if (!pl.on || speakerOf_[chain] < 0) return 0.0f;
  return pl.v.gain(speakerOf_[chain]) * stereoRef_;
}

void Ambience::flushRoom(float bus[kMaxChannels], float scale) {
  for (int k = 0; k < chains_; ++k)
    if (speakerOf_[k] >= 0) bus[k] += room_[speakerOf_[k]] * scale;
  if (layout_.lfeIndex() >= 0) bassExtra_ += room_[layout_.lfeIndex()] * scale;
  std::fill(room_, room_ + layout_.channels(), 0.0f);
}

void Ambience::aimCity(const AmbientParams& p) {
  // A place is aimed when its sound is wanted: at the emitter if the world has one (it keeps its last
  // place while the emitter is gone and the sound dies away), else straight ahead.
  auto emitter = [&](int id, EmitterKey key, bool wanted, float spread, float lfe) {
    const Emitter& e = p.emitters[static_cast<int>(key)];
    if (wanted && (e.level > 0 || !place_[id].on)) aim(id, stageSource(e.x, e.y, spread, lfe));
  };
  emitter(kSiren, EmitterKey::Siren, p.siren > 0, 0.0f, 0.0f);
  emitter(kWail, EmitterKey::Wail, p.wail > 0, 0.0f, 0.0f);
  emitter(kTrain, EmitterKey::Train, p.train > 0, 0.1f, 0.5f);
  emitter(kPlane, EmitterKey::Plane, p.plane > 0, 0.3f, 0.0f);
  emitter(kFire, EmitterKey::Fire, p.fire > 0, 0.2f + 0.5f * p.fire, 0.0f);
  emitter(kFlames, EmitterKey::Flames, p.flames > 0 && p.menace > 0, 0.4f, 0.0f);
  emitter(kTitan, EmitterKey::Titan, p.menace > 0, 0.1f, 1.0f);
  emitter(kWinged, EmitterKey::Winged, p.menace > 0 && p.winged > 0, 0.4f, 0.0f);
}

void Ambience::aimMountains(const AmbientParams& p) {
  auto emitter = [&](int id, EmitterKey key, bool wanted, float spread, float lfe) {
    const Emitter& e = p.emitters[static_cast<int>(key)];
    if (wanted && (e.level > 0 || !place_[id].on)) aim(id, stageSource(e.x, e.y, spread, lfe));
  };
  emitter(kSlide, EmitterKey::Avalanche, p.avalanche > 0, 0.7f, 1.0f);  // moves down the slope with the slide
  emitter(kBeast, EmitterKey::Beast, p.menace > 0, 0.1f, 0.8f);
  if (p.rain > 0 || place_[kWhistle].on) {  // the whistle drifts slowly round the room
    Source s;
    s.azimuth = 70.0f * static_cast<float>(std::sin(kTwoPi * 0.03 * t_ + 1.0));
    s.elevation = 20.0f;
    s.spread = 0.2f;
    aim(kWhistle, s);
  }
}

void Ambience::aimDesert(const AmbientParams& p) {
  auto emitter = [&](int id, EmitterKey key, bool wanted, float spread, float lfe, float swirl) {
    const Emitter& e = p.emitters[static_cast<int>(key)];
    if (wanted && (e.level > 0 || !place_[id].on)) {
      Source s = stageSource(e.x, e.y, spread, lfe);
      s.azimuth += swirl;
      aim(id, s);
    }
  };
  // The tornado's spin is heard as a turn round its place where there are speakers to turn through (in
  // stereo it stays the swell of the roar).
  const float swirl = layout_.channels() > 2 ? 30.0f * static_cast<float>(std::sin(tornadoPhase_)) : 0.0f;
  emitter(kTornado, EmitterKey::Tornado, p.tornado > 0, 0.4f, 0.0f, swirl);
  emitter(kWorm, EmitterKey::Worm, p.worm > 0 || p.storm > 0, 0.5f, 1.0f, 0.0f);
  emitter(kChopper, EmitterKey::Chopper, p.menace > 0, 0.4f, 0.0f, 0.0f);
}

void Ambience::bubbleString(Rng& rng, int n, Source* out) {
  // It starts at a place anywhere round the listener (a little more than the front half-circle, so also
  // behind) and every bubble is higher than the one before; a lone bubble may be anywhere up to the middle height.
  const float azimuth = static_cast<float>(rng.range(-150.0, 150.0));
  const float elevation = static_cast<float>(n > 1 ? rng.range(0.0, 12.0) : rng.range(0.0, 40.0));
  const float climb = static_cast<float>(rng.range(10.0, 20.0));
  for (int i = 0; i < n; ++i) {
    out[i] = Source();
    out[i].azimuth = azimuth + static_cast<float>(rng.range(-8.0, 8.0));
    out[i].elevation = std::min(elevation + i * climb, 75.0f);
  }
}

void Ambience::aimAquarium(const AmbientParams& p) {
  auto emitter = [&](int id, EmitterKey key, bool wanted, float spread, float lfe) {
    const Emitter& e = p.emitters[static_cast<int>(key)];
    if (wanted && (e.level > 0 || !place_[id].on)) aim(id, stageSource(e.x, e.y, spread, lfe));
  };
  emitter(kGrowl, EmitterKey::Gloom, p.storm > 0, 0.5f, 1.0f);  // the kraken
  emitter(kSub, EmitterKey::Submarine, p.menace > 0, 0.35f, 0.0f);
  const Emitter& whale = p.emitters[static_cast<int>(EmitterKey::Whale)];  // a phrase follows the whale as it swims
  if (place_[kWhale].on && whale.level > 0) aim(kWhale, stageSource(whale.x, whale.y, 0.6f, 0.4f));
}

void Ambience::aimForest(const AmbientParams& p) {
  const Emitter& cloud = p.emitters[static_cast<int>(EmitterKey::Gloom)];  // the storm's far claps and rumble come from the thundercloud
  if (cloud.level > 0) {
    stormAt_ = stageSource(cloud.x, cloud.y, 0.7f, 0.0f);
    if (place_[kCloud].on) aim(kCloud, stormAt_);
  }
  const Emitter& flood = p.emitters[static_cast<int>(EmitterKey::Flood)];  // the flood's roar follows the front of the water
  if (p.menace > 0 && (flood.level > 0 || !place_[kFlood].on)) aim(kFlood, stageSource(flood.x, flood.y, 0.8f, 0.6f));
}

void Ambience::aimMoon(const AmbientParams& p) {
  const Emitter& alien = p.emitters[static_cast<int>(EmitterKey::Alien)];  // the warble follows the alien while it sounds
  if (place_[kZap].on && alien.level > 0) aim(kZap, stageSource(alien.x, alien.y, 0.2f, 0.0f));
  // The big meteor comes in from afar, high up, and gets lower and wider (it fills the room as it lands).
  const Emitter& meteor = p.emitters[static_cast<int>(EmitterKey::Meteor)];
  if (p.menace > 0 && (meteor.level > 0 || !place_[kMeteor].on))
    aim(kMeteor, stageSource(meteor.x, meteor.y, 0.2f + 0.8f * meteor.level * meteor.level, 1.0f));
}

void Ambience::event(const SoundEvent& e) {
  if (e.kind == EventKind::Impact) impactAt_ = stageSource(e.x, e.y, e.strength > 1.5f ? 1.0f : 0.2f, 1.0f);  // the big one fills the whole width
  if (e.kind == EventKind::Flash) flashAt_ = stageSource(e.x, e.y, 0.3f, 0.0f);
  if (e.kind == EventKind::Pop) {
    popAt_ = stageSource(e.x, e.y, 0.0f, 0.1f);
    popFresh_ = true;
  }
  if (e.kind == EventKind::Collapse) {
    collapseAt_ = stageSource(e.x, e.y, 0.1f, 0.3f);
    collapseFresh_ = true;
  }
  if (e.kind == EventKind::Land) {
    landAt_ = stageSource(e.x, e.y, 0.2f, 1.0f);
    landFresh_ = true;
  }
  if (e.kind == EventKind::Squeal) squealAt_ = stageSource(e.x, e.y, 0.0f, 0.0f);
  if (e.kind == EventKind::Crush) crushAt_ = stageSource(e.x, e.y, 0.0f, 0.4f);
  if (e.kind == EventKind::Nibble) {
    nibbleAt_ = stageSource(e.x, e.y, 0.0f, 0.0f);
    nibbleFresh_ = true;
  }
  if (e.kind == EventKind::Shot) {
    shotAt_ = stageSource(e.x, e.y, 0.0f, 0.0f);
    shotFresh_ = true;
  }
  if (pendingCount_ == kMaxPendingEvents) {  // keep the newest
    std::copy(pending_ + 1, pending_ + kMaxPendingEvents, pending_);
    --pendingCount_;
  }
  pending_[pendingCount_++] = e;
}

void Ambience::setAllSoundsOn(bool on) { std::fill(gate_, gate_ + kSoundCount, on ? 1.0f : 0.0f); }

void Ambience::trigger(SoundId id) {
  const double now = std::max(t_, 1e-9);  // (a timer at exactly 0 means "not planned")
  once_[static_cast<int>(id)] = true;
  switch (id) {
    case SoundId::ForestFarThunder:
      std::fill(std::begin(thunder_), std::end(thunder_), Thunder{});
      nextFarClap_ = now;
      break;
    case SoundId::AquariumBubbles:
      std::fill(std::begin(bubbles_), std::end(bubbles_), Bubble{});
      nextBubble_ = now;
      break;
    case SoundId::AquariumWhale:
      song_ = Song{};
      nextSong_ = now;
      break;
    case SoundId::AquariumKrakenGrowl:
      growlStart_ = -10;
      nextGrowl_ = now;
      break;
    case SoundId::AquariumSubMachinery:
      mach_ = Machine{};
      mach_.next = now;
      mach_.sequence = 1;  // a ping, a creak and a clank, one after the other
      break;
    case SoundId::DesertWormBellow:
      roarStart_ = -10;
      nextRoar_ = now;
      break;
    case SoundId::FireplaceThump: nextThump_ = now; break;
    case SoundId::MountainsEagle: nextCry_ = now; break;
    case SoundId::MountainsWoodpecker: nextPeck_ = now; break;
    case SoundId::MountainsAvalancheCrack: slideBroke_ = false; break;  // the slab breaks loose again
    case SoundId::MountainsYetiRoar:
    case SoundId::CityMonsterRoar:
    case SoundId::CityScreech:
      // The two voices of the city take turns: set the one before the wanted one.
      menaceRoarVoice_ = id == SoundId::CityScreech ? 0 : 1;
      menaceRoarStart_ = -10;
      nextMenaceRoar_ = now;
      roarsLeft_ = roarsLeft_ < 0 ? 1 : roarsLeft_ + 1;
      break;
    case SoundId::CityCar:
      std::fill(std::begin(passes_), std::end(passes_), Pass{});
      std::fill(std::begin(engineLow_), std::end(engineLow_), 0.0f);
      nextPass_ = now;
      break;
    case SoundId::CityHorn:
      std::fill(std::begin(honks_), std::end(honks_), Honk{});
      hornLow_ = 0;
      nextHonk_ = now;
      break;
    case SoundId::CityTrainHorn: trainHorned_ = false; break;
    default: break;
  }
}

void Ambience::setLayout(const Layout& layout) {
  layout_ = layout;
  route();
}

void Ambience::bubble(SoundId sound, double delay, float f0, float dur, float amp, const Source* at) {
  Bubble& b = *std::min_element(std::begin(bubbles_), std::end(bubbles_),
                                [](const Bubble& x, const Bubble& y) { return x.start < y.start; });
  b.start = t_ + delay;
  b.f0 = f0;
  b.dur = dur;
  b.amp = amp;
  b.sound = sound;
  b.pan = static_cast<float>(rng_.range(0.2, 0.8));
  Place& pl = place_[kBubble0 + static_cast<int>(&b - bubbles_)];  // each blip has a place of its own
  pl.src = at ? *at : panSource(b.pan);
  pl.v.setTarget(layout_, forLayout(pl.src), true);
  pl.on = true;
}

void Ambience::moonSample(const AmbientParams& p, float out[kMaxChannels]) {
  (void)p;
  const double dt = 1.0 / rate_;
  const int nch = layout_.channels();
  const bool room3d = nch > 2;
  const float mixMoon = mix_[static_cast<int>(AmbientKind::Moon)];
  // No air, so nothing to hear but what could be felt through the ground: a faint, deep drone of
  // stacked fifths that drifts slowly, with a hint of shimmer above it.
  const double drift = 0.7 + 0.3 * std::sin(kTwoPi * 0.043 * t_);
  const double shimmer = 0.5 + 0.5 * std::sin(kTwoPi * 0.11 * t_ + 0.8);
  float pad[kMaxChannels];
  for (int ch = 0; ch < 2; ++ch) {
    const double o = ch ? 0.9 : 0.0;
    pad[ch] = static_cast<float>(
        drift * (0.5 * std::sin(kTwoPi * 55.0 * t_ + o) + 0.35 * std::sin(kTwoPi * 82.5 * t_ + 1.0 + o)) +
        0.18 * std::sin(kTwoPi * 220.0 * t_ + 2.0 + o) * drift +
        0.07 * shimmer * std::sin(kTwoPi * 330.7 * t_ + o) + 0.03 * (1 - shimmer) * std::sin(kTwoPi * 441.0 * t_ + o)) * 0.06f;
  }
  if (chains_ > 2) {
    // The other speakers play the same chord with their own phase offsets. The sine and cosine of
    // each partial are computed once, and every chain rotates them: sin(a + o) = sin a cos o + cos a sin o.
    const double arg[5] = {kTwoPi * 55.0 * t_, kTwoPi * 82.5 * t_ + 1.0, kTwoPi * 220.0 * t_ + 2.0, kTwoPi * 330.7 * t_, kTwoPi * 441.0 * t_};
    double sn[5], cs[5];
    for (int k = 0; k < 5; ++k) {
      sn[k] = std::sin(arg[k]);
      cs[k] = std::cos(arg[k]);
    }
    for (int ch = 2; ch < chains_; ++ch) {
      if (!live(AmbientKind::Moon, ch)) continue;
      double s[5];
      for (int k = 0; k < 5; ++k) s[k] = sn[k] * padCos_[ch] + cs[k] * padSin_[ch];
      pad[ch] = static_cast<float>(drift * (0.5 * s[0] + 0.35 * s[1]) + 0.18 * s[2] * drift + 0.07 * shimmer * s[3] +
                                   0.03 * (1 - shimmer) * s[4]) * 0.06f;
    }
  }

  // A meteorite strike: a thud that thumps up out of the ground and falls away, a dull rumble,
  // and then debris pattering down slowly in the low gravity.
  float thud = 0, rumble = 0, patter = 0, click = 0;
  bool striking = false;  // a meteorite's sound is pending or still ringing
  for (const Impact& im : impacts_) {
    const double tau = t_ - im.start;
    if (im.gain > 0 && tau >= -0.2 && tau <= 9) striking = true;
    if (im.gain <= 0 || tau < 0 || tau > 9) continue;
    const double sweep = 34.0 * tau + 70.0 * (1.0 - std::exp(-9.0 * tau)) / 9.0;  // 104 Hz sinking to 34 Hz
    thud += static_cast<float>(std::sin(kTwoPi * sweep) * (1.0 - std::exp(-tau * 400.0)) * std::exp(-tau * 3.2)) * im.gain;
    rumble += static_cast<float>(im.gain * std::exp(-tau * 1.3) * (1.0 - std::exp(-tau * 30.0)));
    if (tau > 0.5) {
      const double density = 60.0 * std::exp(-(tau - 0.5) * 0.8);  // clicks per second
      if (rng_.uniform() < density * dt) {
        // (the strength is drawn before the sign: operands and arguments are evaluated in no fixed order, and the draws must not depend on the compiler)
        const double strength = rng_.range(0.4, 1.0);
        click += static_cast<float>(strength * (rng_.chance(0.5) ? 1 : -1)) * im.gain;
      }
    }
  }
  patter = click;
  if (!striking) place_[kThud].on = place_[kDebris].on = false;
  if (click != 0 && room3d && place_[kDebris].on) {  // in a room each piece of debris lands somewhere round the impact
    Source s = impactAt_;
    s.azimuth += static_cast<float>(fxRng_.range(-35.0, 35.0));
    s.elevation = static_cast<float>(fxRng_.range(0.0, 25.0));
    s.spread = 0.0f;
    place_[kDebris].v.setTarget(layout_, forLayout(s), true);
  }
  if (place_[kThud].on) place_[kThud].v.add(gate(SoundId::MoonImpactThud) * thud * 0.55f * stereoRef_, room_, nch);  // thumps up out of the ground where it struck

  // The alien: an eerie rising warble.
  float zap = 0;
  const double zt = t_ - zapStart_;
  if (zt >= 0.9) place_[kZap].on = false;
  if (zapStart_ > 0 && zt >= 0 && zt < 0.9) {
    const double f = 350.0 + 1000.0 * (zt / 0.9) + 120.0 * std::sin(kTwoPi * 17.0 * zt);
    zapPhase_ += kTwoPi * f * dt;
    const double env = std::pow(std::sin(3.14159265 * zt / 0.9), 1.5);
    zap = static_cast<float>((std::sin(zapPhase_) + 0.3 * std::sin(1.5 * zapPhase_)) * env) * 0.12f;
    if (place_[kZap].on) place_[kZap].v.add(gate(SoundId::MoonAlien) * zap * stereoRef_, room_, nch);  // from the alien
  }

  const float debrisF = 2.0f * std::sin(3.14159265f * std::min(900.0f, static_cast<float>(rate_) / 7.0f) / static_cast<float>(rate_));
  // The drone and the impacts' rumble are the bed, one chain per speaker; the thud, the debris
  // and the warble are voices, which only the stereo pair carries until they are placed.
  // Debris: each click rings a short, dull resonance (one sound: it was the same in both ears).
  debrisLow_[0] += debrisF * debrisBand_[0];
  const float high = patter * 6.0f - debrisLow_[0] - 0.6f * debrisBand_[0];
  debrisBand_[0] += debrisF * high;
  if (place_[kDebris].on) place_[kDebris].v.add(gate(SoundId::MoonImpactDebris) * debrisBand_[0] * 0.3f * stereoRef_, room_, nch);
  for (int ch = 0; ch < chains_; ++ch) {
    if (!live(AmbientKind::Moon, ch)) continue;
    const float n = noise(chainRng(ch)) * noiseScale_;
    moonLow_[ch][0] += (n - moonLow_[ch][0]) * lowMoon_;
    moonLow_[ch][1] += (moonLow_[ch][0] - moonLow_[ch][1]) * lowMoon_;
    const float drone = gate(SoundId::MoonDrone) * pad[ch];
    out[ch] = drone + gate(SoundId::MoonImpactRumble) * moonLow_[ch][1] * 14.0f * rumble * 0.35f;  // the rumble rolls all round (a bed)
  }
  flushRoom(voiceOut_, mixMoon);
}

void Ambience::aimFireplace(const AmbientParams& p) {
  // The fire is a wide source low in the screen; the splash of water is where it hits the logs.
  const Emitter& hearth = p.emitters[static_cast<int>(EmitterKey::Hearth)];
  if (hearth.level > 0 || !place_[kHearth].on) aim(kHearth, stageSource(hearth.x, hearth.y, 0.6f, 0.2f));
  const Emitter& stream = p.emitters[static_cast<int>(EmitterKey::Stream)];
  if (p.water > 0 && (stream.level > 0 || !place_[kStream].on)) aim(kStream, stageSource(stream.x, stream.y, 0.3f, 0.0f));
}

void Ambience::fireVoice(SoundId sound, double delay, float hz, float tau, float amp, const Source* at) {
  int slot = 0;  // a free slot, or else the one that started first
  for (int i = 0; i < kFireVoices; ++i) {
    if (!crackles_[i].live) { slot = i; break; }
    if (crackles_[i].start < crackles_[slot].start) slot = i;
  }
  Crackle& c = crackles_[slot];
  c = Crackle{};
  c.start = t_ + delay;
  c.amp = amp;
  c.tau = tau;
  c.hz = hz;
  c.coef = 2.0f * std::sin(3.14159265f * std::min(hz, static_cast<float>(rate_) / 7.0f) / static_cast<float>(rate_));
  c.norm = 1.0f / std::sqrt(c.coef);
  c.live = true;
  c.sound = sound;
  Place& pl = place_[kCrackle0 + slot];
  pl.src = at ? *at : place_[kHearth].src;
  pl.v.setTarget(layout_, forLayout(pl.src), true);
  pl.on = true;
}

void Ambience::fireBreak(SoundId sound, double strength, const Source* at) {
  // (each draw is its own statement: the order of evaluation in a call is unspecified)
  const double uGapB = rng_.uniform();
  const double uGapC = rng_.uniform();
  const double uPitch = rng_.uniform();
  const double uBody = rng_.uniform();
  const double uLast = rng_.uniform();
  const float s = static_cast<float>(strength);
  const bool threeSnaps = uLast < 0.6 || strength > 0.8;
  // A first, smaller snap: the fibres let go.
  fireVoice(sound, 0.0, static_cast<float>(1100.0 + 700.0 * uPitch), 0.010f, 6.3f * s, at);
  fireVoice(sound, 0.0, static_cast<float>(3000.0 + 1000.0 * uPitch), 0.004f, 5.6f * s, at);
  // The main snap: a knock with a body, a mid crack and a bright tick all at once, but not like a shot: the body is short.
  const double tB = 0.025 + 0.03 * uGapB;
  fireVoice(sound, tB, static_cast<float>(230.0 + 110.0 * uBody), 0.022f, 10.5f * s, at);
  fireVoice(sound, tB, static_cast<float>(800.0 + 400.0 * uPitch), 0.012f, 12.6f * s, at);
  fireVoice(sound, tB, static_cast<float>(3200.0 + 900.0 * uBody), 0.005f, 9.8f * s, at);
  // A third one, the wood tearing on: a little smaller.
  if (threeSnaps) {
    const double tC = tB + 0.02 + 0.045 * uGapC;
    fireVoice(sound, tC, static_cast<float>(1300.0 + 600.0 * uBody), 0.008f, 7.0f * s, at);
    fireVoice(sound, tC, static_cast<float>(4200.0 + 800.0 * uPitch), 0.004f, 5.6f * s, at);
  }
  // Then the splinters: the crackling races for a third of a second.
  tickUntil_ = std::max(tickUntil_, t_ + tB + 0.35);
  tickGain_ = std::max(tickGain_, s);
  if (nextCrackle_ != 0) nextCrackle_ = std::min(nextCrackle_, t_ + tB);  // (the timer may be waiting out a long gap)
}

void Ambience::fireplaceSample(const AmbientParams& p, float out[kMaxChannels]) {
  const int nch = layout_.channels();
  const float mixFire = mix_[static_cast<int>(AmbientKind::Fireplace)];
  const float hearth = std::clamp(hearth_, 0.0f, 1.0f), embers = std::clamp(embers_, 0.0f, 1.0f);

  // The first counter values seen are the starting point, not events.
  if (!fireSynced_) {
    seenPops_ = p.pops;
    seenCollapses_ = p.collapses;
    seenLands_ = p.lands;
    fireSynced_ = true;
  }
  const Source hearthAt = place_[kHearth].src;
  // A twig cracks in the fire: a small break, but only now and then (AmbientParams::pops counts every third crack).
  if (p.pops != seenPops_) {
    if (p.pops > seenPops_) {
      const double strength = rng_.range(0.35, 0.6);
      const Source at = popFresh_ ? popAt_ : hearthAt;
      fireBreak(SoundId::FireplacePop, strength, &at);
      popFresh_ = false;
    }
    seenPops_ = p.pops;
  }
  // A log breaks: the loudest thing in the fire, made of what the crackling is made of (after a recording of sticks
  // breaking): a few snaps in quick succession and then a shower of ticks.
  if (p.collapses != seenCollapses_) {
    if (p.collapses > seenCollapses_) {
      const double strength = rng_.range(0.8, 1.0);
      const Source at = collapseFresh_ ? collapseAt_ : hearthAt;
      fireBreak(SoundId::FireplaceSplinter, strength, &at);
      collapseFresh_ = false;
    }
    seenCollapses_ = p.collapses;
  }
  // The broken half lands on the logs below: a heavy thump and the rattle of the logs that shift under it.
  if (p.lands != seenLands_) {
    if (p.lands > seenLands_) {
      const Source at = landFresh_ ? landAt_ : hearthAt;
      thumps_[1].start = t_;
      thumps_[1].gain = 1.0f;
      thumps_[1].hz = 120.0f;
      place_[kLand].src = at;
      place_[kLand].v.setTarget(layout_, forLayout(at), true);
      place_[kLand].on = true;
      for (int k = 0; k < 5; ++k) {  // (each draw is its own statement: the order of evaluation in a call is unspecified)
        const double delay = rng_.range(0.02, 0.4);
        const double hz = rng_.range(250.0, 950.0);
        const double tau = rng_.range(0.025, 0.07);
        const double amp = rng_.range(2.0, 4.5);
        fireVoice(SoundId::FireplaceLand, delay, static_cast<float>(hz), static_cast<float>(tau), static_cast<float>(amp), &at);
      }
      landFresh_ = false;
    }
    seenLands_ = p.lands;
  }

  // A log settles in the fire now and then: a deep thump, by day and by night.
  if (nextThump_ == 0) nextThump_ = t_ + rng_.range(8.0, 30.0);
  if (t_ >= nextThump_) {
    const double hz = rng_.range(70.0, 100.0);
    const double level = rng_.range(0.6, 1.0);
    const double sx = fxRng_.range(-0.3, 0.3);
    nextThump_ = t_ + rng_.range(20.0, 70.0);
    holdIfOnce(SoundId::FireplaceThump, nextThump_);
    if (embers > 0.03f) {
      thumps_[0].start = t_;
      thumps_[0].gain = static_cast<float>(level) * (0.5f + 0.5f * hearth);
      thumps_[0].hz = static_cast<float>(hz);
      Source at = hearthAt;
      at.azimuth += static_cast<float>(sx * 45.0);
      at.spread = 0.0f;
      at.lfeSend = 1.0f;
      place_[kLogThump].src = at;
      place_[kLogThump].v.setTarget(layout_, forLayout(at), true);
      place_[kLogThump].on = true;
    }
  }
  for (int k = 0; k < 2; ++k) {
    Thump& th = thumps_[k];
    Place& pl = place_[k == 0 ? kLogThump : kLand];
    const double s = t_ - th.start;
    if (s < 0) continue;
    if (s > 0.9) {
      pl.on = false;
      th.gain = 0;
      continue;
    }
    // A tone that sinks by a third or so within a tenth of a second, and dies away.
    const double phase = kTwoPi * th.hz * (0.55 * s + 0.45 * 0.07 * (1.0 - std::exp(-s / 0.07)));
    const float env = static_cast<float>((1.0 - std::exp(-s / 0.004)) * std::exp(-s / (k == 0 ? 0.09 : 0.13)));
    const float tone = static_cast<float>(std::sin(phase)) * env * th.gain;
    if (pl.on) pl.v.add(gate(k == 0 ? SoundId::FireplaceThump : SoundId::FireplaceLand) * tone * (k == 0 ? 0.20f : 0.25f) * stereoRef_, room_, nch);
  }
  // The crackling: short voices in clusters, as in the recording, on the fire. By day it crackles about nineteen times a
  // second, most of them within a tenth of a second of the one before; embers tick now and then and softly; a collapse's
  // shower of sparks makes it race.
  // The shower of ticks after a break (fireBreak) races it further, and the ticks are louder, the harder it broke.
  const bool showering = t_ < tickUntil_;
  const float race = showering ? 1.0f + 6.0f * tickGain_ * static_cast<float>((tickUntil_ - t_) / 0.35) : 1.0f;
  if (!showering) tickGain_ = 0.0f;
  const float rate = (0.16f + 0.84f * hearth) * (0.6f + 0.4f * embers) * (1.0f + 3.0f * sparks_) * race;
  if (nextCrackle_ == 0) nextCrackle_ = t_ + 0.05;
  if (t_ >= nextCrackle_) {
    const double uf = rng_.uniform();
    const double ut = rng_.uniform();
    const double ua = rng_.uniform();
    const double uc = rng_.uniform();
    const double ug = rng_.uniform();
    const double dx = fxRng_.range(-0.5, 0.5);
    const double dy = fxRng_.range(0.0, 12.0);
    const double gap = uc < 0.82 ? 0.003 - std::log(1.0 - ug) * 0.022 : 0.08 - std::log(1.0 - ug) * 0.18;
    nextCrackle_ = t_ + gap / std::max(rate, 0.05f);
    if (hearth + 0.4f * embers > 0.03f) {
      const double x = std::min(-std::log(1.0 - ua), 5.5);  // loudness: exponentially spread, as measured (-8 dB to +20 dB about the bed)
      const float amp = static_cast<float>(std::pow(10.0, (-8.5 + 6.3 * x) / 20.0)) * (uf < 0.08 ? 0.5f : 1.0f) * (0.2f + 0.8f * std::min(1.0f, hearth + 0.35f * embers)) * (showering ? 1.0f + 1.5f * tickGain_ : 1.0f);
      // Most are ticks (2 to 6 kHz), one in twelve a duller knock (170 to 500 Hz); embers tick a little higher.
      const bool knock = uf < 0.08;
      const float hz = static_cast<float>((knock ? 170.0 * std::pow(3.0, uf / 0.08) : 2000.0 * std::pow(3.0, (uf - 0.08) / 0.92)) * (1.0 + 0.3 * (1.0 - hearth)));
      const float tau = static_cast<float>((knock ? 0.03 * std::pow(5.0, ut) : 0.004 * std::pow(12.0, 0.7 * (1.0 - uf) + 0.3 * ut)));  // the lower, the longer
      Source at = hearthAt;
      at.azimuth += static_cast<float>(dx * 45.0);
      at.elevation += static_cast<float>(dy);
      at.spread = 0.0f;
      at.lfeSend = 0.1f;
      fireVoice(SoundId::FireplaceCrackle, 0.0, hz, tau, amp, &at);
    }
  }
  for (int i = 0; i < kFireVoices; ++i) {
    Crackle& c = crackles_[i];
    if (!c.live) continue;
    const double s = t_ - c.start;
    if (s < 0) continue;
    Place& pl = place_[kCrackle0 + i];
    if (s > 9.0 * c.tau + 0.01) {
      c.live = false;
      pl.on = false;
      continue;
    }
    const float env = static_cast<float>((1.0 - std::exp(-s / 0.0004)) * std::exp(-s / c.tau));
    const float burst = noise(rng_) * env * c.amp;
    c.low += c.coef * c.band;
    const float high = burst - c.low - 0.7f * c.band;
    c.band += c.coef * high;
    c.top += (c.band - c.top) * lowCrackleTop_;
    pl.v.add(gate(c.sound) * c.top * c.norm * 0.027f * stereoRef_, room_, nch);
  }

  // Slow unevenness of the roar and a quick flutter of the hiss, shared by every speaker.
  const float wanderK = coeff(1.0f / 0.7f / 6.28f), flutterK = coeff(1.0f / 9.0f / 6.28f), splashK = coeff(1.0f / 28.0f / 6.28f);
  const float w0 = noise(rng_);
  const float w1 = noise(rng_);
  const float w2 = noise(rng_);
  hearthWander_ += (w0 / (0.577f * std::sqrt(wanderK / 2.0f)) - hearthWander_) * wanderK;
  hearthFlutter_ += (w1 / (0.577f * std::sqrt(flutterK / 2.0f)) - hearthFlutter_) * flutterK;
  streamSplash_ += (w2 / (0.577f * std::sqrt(splashK / 2.0f)) - streamSplash_) * splashK;
  const float roarMod = std::clamp(1.0f + 0.25f * hearthWander_, 0.3f, 1.8f);
  const float hissMod = std::clamp(1.0f + 0.35f * hearthFlutter_, 0.2f, 2.0f);
  const float splashMod = std::clamp(0.7f + 0.5f * streamSplash_, 0.1f, 1.8f);
  const float roarGain = 0.2f * embers * embers + 0.8f * hearth;
  const float hissGain = std::pow(hearth, 1.3f);
  const float sizzle = wetness_ * wetness_;

  for (int ch = 0; ch < chains_; ++ch) {
    if (!live(AmbientKind::Fireplace, ch)) continue;
    Rng& r = chainRng(ch);
    const float n1 = noise(r) * noiseScale_;
    const float n2 = noise(r) * noiseScale_;
    const float n3 = noise(r) * noiseScale_;
    const float n4 = noise(r) * noiseScale_;
    // The roar: low-passed noise (the recording's power sits under 120 Hz), a faint breath for embers.
    hearthLow_[ch][0] += (n1 - hearthLow_[ch][0]) * lowHearth_;
    hearthLow_[ch][1] += (hearthLow_[ch][0] - hearthLow_[ch][1]) * lowHearth_;
    const float roar = gate(SoundId::FireplaceRoar) * hearthLow_[ch][1] * 1.6f * roarGain * roarMod;
    // The hiss of the flames: noise between 1.2 and 9 kHz, fluttering, from where the fire is.
    fireHissLow_[ch] += (n2 - fireHissLow_[ch]) * lowHissCut_;
    fireHissTop_[ch][0] += (n2 - fireHissTop_[ch][0]) * lowHissTop_;
    fireHissTop_[ch][1] += (fireHissTop_[ch][0] - fireHissTop_[ch][1]) * lowHissTop_;
    const float hiss = gate(SoundId::FireplaceHiss) * weight(kHearth, ch) * (fireHissTop_[ch][1] - fireHissLow_[ch]) * 0.035f * hissGain * hissMod;
    // The splash of water: noise from 300 Hz to 4.5 kHz that splashes unevenly, from where it hits.
    waterLow_[ch][0] += (n3 - waterLow_[ch][0]) * lowStream_;
    waterLow_[ch][1] += (n3 - waterLow_[ch][1]) * lowStreamCut_;
    const float water = gate(SoundId::FireplaceWater) * weight(kStream, ch) * (waterLow_[ch][0] - waterLow_[ch][1]) * 0.45f * water_ * splashMod;
    // Steam and the sizzle of the soaked wood: a bright hiss and a patter of tiny grains (the peaks of the noise), dying with the wet.
    fizz_[ch][0] += (n4 * n4 * n4 * 3.0f - fizz_[ch][0]) * lowFizz_;
    fizz_[ch][1] += (n4 - fizz_[ch][1]) * lowFizzCut_;
    const float steam = gate(SoundId::FireplaceSteam) * weight(kHearth, ch) * ((n4 - fizz_[ch][1]) * 0.08f + fizz_[ch][0] * 0.3f) * sizzle * (0.4f + 0.6f * water_);
    // The air blown into the embers: a soft, breathy noise from 260 Hz to 2.4 kHz that swells with each puff, from the coals.
    blowLow_[ch][0] += (n3 - blowLow_[ch][0]) * lowBlow_;
    blowLow_[ch][1] += (n3 - blowLow_[ch][1]) * lowBlowCut_;
    const float blow = gate(SoundId::FireplaceBlow) * weight(kHearth, ch) * (blowLow_[ch][0] - blowLow_[ch][1]) * 0.5f * air_ * air_;
    out[ch] = roar + hiss + water + steam + blow;
  }
  flushRoom(voiceOut_, mixFire);
}

void Ambience::mountainSample(const AmbientParams& p, float out[kMaxChannels]) {
  (void)p;
  const double dt = 1.0 / rate_;
  // Thin alpine wind. In a snowstorm it is much stronger and higher, with a whistle that glides
  // with the gusts and the fine hiss of ice crystals on top.
  const float cutoffHz = (380.0f + 220.0f * gust_) * (1.0f + 1.3f * rain_);
  const float lowWind = 1.0f - std::exp(-6.2831853f * cutoffHz / static_cast<float>(rate_));
  const float windGain = (0.55f + 0.35f * gust_) * (1.0f + 3.2f * rain_) * 0.06f;
  const int nch = layout_.channels();
  whistlePhase_ += kTwoPi * (620.0 + 340.0 * gust_ + 60.0 * std::sin(0.4 * t_)) * dt;
  const float whistle = rain_ * rain_ * gust_ * 0.014f * static_cast<float>(std::sin(whistlePhase_));
  if (rain_ < 1e-3f && !(p.rain > 0)) place_[kWhistle].on = false;
  if (place_[kWhistle].on) place_[kWhistle].v.add(gate(SoundId::MountainsWhistle) * whistle * stereoRef_, room_, nch);  // drifting round the room
  const float hiss = rain_ * (0.05f + 0.035f * gust_);
  // The stream: noise between two low-passes, quietly, that bubbles and gurgles: it is broken up by
  // a few unrelated fast ripples so that it does not sound like steady brushing.
  const float babble = std::clamp(0.35f + 0.65f * static_cast<float>(
      std::sin(kTwoPi * 6.1 * t_ + 2.0 * std::sin(kTwoPi * 0.7 * t_)) *
      std::sin(kTwoPi * 9.7 * t_ + 1.3 * std::sin(kTwoPi * 1.3 * t_ + 1.0))), 0.0f, 1.0f);
  // An eagle's cry now and then, by day only and not in a snowstorm: a few shrill, falling notes.
  const float day = (1.0f - night_) * (1.0f - std::min(1.0f, 2.0f * rain_));
  if (nextCry_ == 0) nextCry_ = t_ + rng_.range(5.0, 15.0);
  if (t_ >= nextCry_) {
    cryStart_ = t_;
    cryPan_ = static_cast<float>(rng_.range(0.2, 0.8));
    cryPitch_ = static_cast<float>(rng_.range(0.9, 1.12));
    nextCry_ = t_ + rng_.range(15.0, 35.0);
    holdIfOnce(SoundId::MountainsEagle, nextCry_);
    place_[kEagle].src = panSource(cryPan_);  // the eagle is in the sky
    place_[kEagle].src.elevation = 35.0f;
    place_[kEagle].v.setTarget(layout_, forLayout(place_[kEagle].src), true);
  }
  float cry = 0;
  const double ct = t_ - cryStart_;
  if (ct >= 0 && ct < 1.3) {
    const double syl = std::fmod(ct, 0.42), n = std::floor(ct / 0.42);  // three notes, 0.42 s apart
    if (n < 3 && syl < 0.3) {
      const double x = syl / 0.3;
      const double f = cryPitch_ * (3400.0 - 1300.0 * x) * (1.0 - 0.05 * n) + 60.0 * std::sin(kTwoPi * 38.0 * syl);
      cryPhase_ += kTwoPi * f * dt;
      const double env = std::sin(3.14159265 * x) * (1.0 - 0.18 * n);
      cry = static_cast<float>((std::sin(cryPhase_) + 0.5 * std::sin(2 * cryPhase_ + 0.4) + 0.3 * noise(rng_)) * env) * 0.09f * day;
    }
  }
  if (cry != 0) place_[kEagle].v.add(gate(SoundId::MountainsEagle) * cry * 1.4f, room_, nch);
  // A woodpecker drums on a tree now and then, as often as the eagle cries: a quick run of dry,
  // woody knocks that dies away a little. Same rules: by day, not in a snowstorm.
  if (nextPeck_ == 0) nextPeck_ = t_ + rng_.range(8.0, 20.0);
  if (t_ >= nextPeck_) {
    peckStart_ = t_;
    peckKnocks_ = rng_.rangeInt(7, 13);
    peckPan_ = static_cast<float>(rng_.range(0.15, 0.85));
    peckPitch_ = static_cast<float>(rng_.range(0.85, 1.2));
    nextPeck_ = t_ + rng_.range(15.0, 35.0);
    holdIfOnce(SoundId::MountainsWoodpecker, nextPeck_);
    place_[kPecker].src = panSource(peckPan_);  // on a tree, low
    place_[kPecker].src.elevation = 5.0f;
    place_[kPecker].v.setTarget(layout_, forLayout(place_[kPecker].src), true);
  }
  float peck = 0;
  const double pt = t_ - peckStart_;
  constexpr double kKnockHz = 16.0;
  if (pt >= 0 && pt < peckKnocks_ / kKnockHz) {
    const int k = static_cast<int>(pt * kKnockHz);
    const double lt = pt - k / kKnockHz;  // time since this knock began
    const double amp = 1.0 - 0.5 * k / peckKnocks_;
    peck = static_cast<float>((std::sin(kTwoPi * 1150.0 * peckPitch_ * lt) * std::exp(-lt * 150.0) +
                               0.5 * std::sin(kTwoPi * 2300.0 * peckPitch_ * lt) * std::exp(-lt * 260.0) +
                               0.3 * noise(rng_) * std::exp(-lt * 500.0)) * amp) * 0.12f * day;
  }
  if (peck != 0) place_[kPecker].v.add(gate(SoundId::MountainsWoodpecker) * peck * 1.4f, room_, nch);
  // An avalanche: when the slab breaks and while it tumbles, snow, rock and trees knock against
  // each other: a burst of crackling at the start, then clicks and now and then a dull thump with
  // a crack when something big goes down.
  if (p.avalanche > 0.7f && !slideBroke_) { slideBroke_ = true; breakEnv_ = 1.0f; thumpEnv_ = 1.0f; thumpFreq_ = 60.0f; }
  if (p.avalanche < 0.3f) slideBroke_ = false;
  breakEnv_ -= breakEnv_ * static_cast<float>(dt / 1.1);
  if (p.avalanche > 0.5f && rng_.chance(1.3 * p.avalanche * dt)) {
    thumpEnv_ = static_cast<float>(rng_.range(0.4, 0.9));
    thumpFreq_ = static_cast<float>(rng_.range(55, 120));
  }
  thumpEnv_ -= thumpEnv_ * static_cast<float>(dt * 7.0);
  thumpPhase_ += kTwoPi * thumpFreq_ * dt;
  const float thump = static_cast<float>(std::sin(thumpPhase_)) * thumpEnv_ * 0.35f;
  const double clickRate = 220.0 * breakEnv_ + 18.0 * p.avalanche * p.avalanche + 260.0 * thumpEnv_;
  float click = 0;
  if (clickRate > 0 && rng_.uniform() < clickRate * dt) {
    const float strength = static_cast<float>(rng_.range(0.4, 1.0));  // (drawn before the sign: the order of operands is not fixed)
    click = strength * (rng_.chance(0.5) ? 1.0f : -1.0f);
  }
  const float crackF = 2.0f * std::sin(3.14159265f * std::min(1800.0f, static_cast<float>(rate_) / 7.0f) / static_cast<float>(rate_));
  // An avalanche: a deep rumble that swells as it gets going, and the roar and crackle of tumbling
  // snow and rock on top of it.
  const float slide = avalanche_;
  const float roll = std::clamp(0.7f + 0.3f * roll_, 0.2f, 1.0f);
  // An animal buried by the snow: a short squeal that sinks in pitch, heard through the snow
  // (low-passed hard, so it is muted).
  for (int i = 0; i < 3; ++i) {  // each animal's squeal is low-passed on its own and placed where it was buried
    Squeal& s = squealVoices_[i];
    float squeal = 0;
    const double tau = t_ - s.start;
    if (!(!s.used || tau < 0 || tau > 0.6)) {
      const double hz = s.pitch * (1150.0 - 450.0 * tau / 0.6) * (1.0 + 0.03 * std::sin(kTwoPi * 11.0 * tau));
      s.phase += kTwoPi * hz * dt;
      const double env = std::min(1.0, tau / 0.03) * std::exp(-tau / 0.25);
      squeal = static_cast<float>(env * (std::sin(s.phase) + 0.5 * std::sin(2 * s.phase) + 0.3 * std::sin(3 * s.phase)));
    }
    squealLow_[i][0] += (squeal - squealLow_[i][0]) * lowSqueal_;
    squealLow_[i][1] += (squealLow_[i][0] - squealLow_[i][1]) * lowSqueal_;
    if (squeal != 0 || std::fabs(squealLow_[i][1]) > 1e-7f) place_[kSqueal0 + i].v.add(gate(SoundId::MountainsSqueal) * squealLow_[i][1] * 0.6f * stereoRef_, room_, nch);
  }
  // The avalanche's crackle and thump are voices at the slide (a place with a full bass send); its rumble
  // and roar are noise, one chain per speaker, weighted by how near each speaker is to the slide.
  if (avalanche_ < 1e-3f && !(p.avalanche > 0)) place_[kSlide].on = false;
  crackLowAv_[0] += crackF * crackBandAv_[0];
  crackBandAv_[0] += crackF * (click * 8.0f - crackLowAv_[0] - 0.5f * crackBandAv_[0]);
  if (place_[kSlide].on) place_[kSlide].v.add(gate(SoundId::MountainsAvalancheCrack) * (crackBandAv_[0] * 0.35f + thump) * stereoRef_, room_, nch);
  const float mixMountains = mix_[static_cast<int>(AmbientKind::Mountains)];

  // Wind, ice and the stream are the bed, one chain per speaker (the stream runs on the ground, so
  // the overhead speakers do not play it). The avalanche's rumble and roar are noise placed at the slide.
  // The first two chains always run, so that the draws of the shared generator do not depend on where
  // anything is.
  for (int ch = 0; ch < chains_; ++ch) {
    const bool bed = live(AmbientKind::Mountains, ch);
    const float wSlide = weight(kSlide, ch);
    const bool slideOn = ch < 2 || wSlide >= 1e-3f;
    if (!bed && !slideOn) continue;
    const bool ground = speakerOf_[ch] < 0 || layout_.speaker(speakerOf_[ch]).elevation <= 1.0f;
    Rng& r = chainRng(ch);
    if (bed) {
      const float n = noise(r) * noiseScale_;
      mountLow_[ch][0] += (n - mountLow_[ch][0]) * lowWind;
      mountLow_[ch][1] += (mountLow_[ch][0] - mountLow_[ch][1]) * lowWind;
      const float n2 = noise(r) * noiseScale_;
      iceLow_[ch] += (n2 - iceLow_[ch]) * lowIce_;
      float streamOut = 0;
      if (ch < 2 || ground) {
        const float n3 = noise(r) * noiseScale_;
        streamLow_[ch][0] += (n3 - streamLow_[ch][0]) * lowStreamTop_;
        streamLow_[ch][1] += (n3 - streamLow_[ch][1]) * lowStreamBottom_;
        streamOut = gate(SoundId::MountainsStream) * (streamLow_[ch][0] - streamLow_[ch][1]) * 0.085f * babble * (1.0f - 0.5f * rain_);
      }
      out[ch] = gate(SoundId::MountainsWind) * mountLow_[ch][1] * 6.3f * windGain + gate(SoundId::MountainsIce) * (n2 - iceLow_[ch]) * 0.24f * hiss + streamOut;
    }
    if (slideOn) {
      const float n4 = noise(r) * noiseScale_;
      slideLow_[ch][0] += (n4 - slideLow_[ch][0]) * lowSlide_;
      slideLow_[ch][1] += (slideLow_[ch][0] - slideLow_[ch][1]) * lowSlide_;
      const float n5 = noise(r) * noiseScale_;
      slideMid_[ch] += (n5 - slideMid_[ch]) * lowSlideMid_;
      voiceOut_[ch] += gate(SoundId::MountainsAvalancheRumble) * wSlide * (slideLow_[ch][1] * 14.0f * slide * slide * roll + slideMid_[ch] * 0.7f * slide * slide * slide * roll) * mixMountains;
    }
  }
  flushRoom(voiceOut_, mixMountains);
}

void Ambience::desertSample(const AmbientParams& p, float out[kMaxChannels]) {
  const double dt = 1.0 / rate_;
  const int nch = layout_.channels();
  const float mixDesert = mix_[static_cast<int>(AmbientKind::Desert)];
  if (tornado_ < 1e-3f && !(p.tornado > 0)) place_[kTornado].on = false;
  if (wormNear_ < 1e-3f && storm_ < 1e-3f && !(p.worm > 0) && !(p.storm > 0)) place_[kWorm].on = false;
  // Dry wind, after a recording of sand and wind: a thin howl, noise through a narrow resonance (Q about 7) at 420-570 Hz that drifts with the
  // gusts (higher in a sandstorm), with the hiss of blown sand on top.
  const float howlHz = (420.0f + 150.0f * gust_) * (1.0f + 0.3f * std::min(1.0f, rain_));
  const float lowWind = 1.0f - std::exp(-6.2831853f * 220.0f / static_cast<float>(rate_));
  const float howlF = 2.0f * std::sin(3.14159265f * howlHz / static_cast<float>(rate_));
  // Calm weather is barely a breath; a sandstorm or a tornado brings the full wind.
  const float calm = 0.4f + 0.6f * std::min(1.0f, rain_ + tornado_);
  const float windGain = (0.45f + 0.8f * gust_) * (1.0f + 3.0f * rain_ + 0.8f * tornado_) *
                         (1.0f - 0.3f * night_) * calm * 0.085f;
  // (the sand is always there as a faint hiss that swells with the gusts, and a storm brings the full hiss)
  const float sandLevel = std::max(rain_, tornado_ * 0.6f) * (0.55f + 0.45f * gust_) + 0.1f * (0.3f + 0.7f * gust_ * gust_);
  // A tornado: a deep roar that turns, loud and quiet about three times a second.
  tornadoPhase_ += kTwoPi * 2.8 * dt;
  const float spin = 0.65f + 0.35f * static_cast<float>(std::sin(tornadoPhase_));
  const float roar = tornado_ * std::sqrt(tornado_) * spin * 2.0f;
  // Crickets at night, fewer than in the forest.
  const float cricketA = cricket(t_, 2.1, 33, 4300), cricketB = 0.7f * cricket(t_ + 0.5, 1.7, 28, 4800);
  const float chirps = gate(SoundId::DesertCrickets) * night_ * 0.014f * (cricketA + cricketB);
  const bool singing = nch > 2 && night_ > 1e-3f;  // in a room each cricket is a voice at its own place
  for (int i = 0; i < 2; ++i) {
    Place& pl = place_[kDesertCricket0 + i];
    if (pl.on != singing) {
      pl.on = singing;
      if (singing) pl.v.setTarget(layout_, forLayout(pl.src), true);
    }
    if (singing) pl.v.add(gate(SoundId::DesertCrickets) * night_ * 0.014f * (i ? cricketB : cricketA) * stereoRef_, room_, nch);
  }
  // The sandworm below, as it nears: a growl in the ground.
  const float growl = storm_ * storm_ * 0.5f * std::clamp(0.55f + 0.45f * roll_, 0.1f, 1.0f);
  // Under it a drone, after a recording of sandworm sounds: a tone that wanders between 22 and 50 Hz with strong harmonics to 200 Hz, trembling about
  // 21 times a second (14 to 28, unevenly) and swelling slowly, over the noise of the ground. (Phases only; no dice.)
  float drone = 0;
  if (growl > 0) {
    const double f = 36.0 + 10.0 * std::sin(kTwoPi * 0.07 * t_) + 4.0 * std::sin(kTwoPi * 0.19 * t_ + 1.0);
    wormPhase_ += kTwoPi * f * dt;
    wormTrem_ += kTwoPi * (21.0 + 7.0 * std::sin(kTwoPi * 0.11 * t_)) * dt;
    const double tone = std::sin(wormPhase_) + 0.6 * std::sin(2 * wormPhase_ + 0.5) + 0.4 * std::sin(3 * wormPhase_ + 1.0) +
                        0.25 * std::sin(4 * wormPhase_ + 2.0) + 0.12 * std::sin(5 * wormPhase_ + 0.3);
    drone = static_cast<float>(std::tanh(0.9 * tone) * (1.0 - 0.35 * (0.5 + 0.5 * std::sin(wormTrem_))) * (0.8 + 0.2 * std::sin(kTwoPi * 0.4 * t_)));
  }
  // The worm bellows now and then while it crosses: a very deep, trumpeting roar. The pitch
  // swoops up and sinks again, the tone is rough (a fast tremble) and low-passed to stay deep.
  if (wormNear_ > 0.05f) {
    if (nextRoar_ == 0) nextRoar_ = t_ + rng_.range(0.3, 1.2);
    if (t_ >= nextRoar_) {
      roarStart_ = t_;
      roarDur_ = rng_.range(2.0, 2.8);
      nextRoar_ = t_ + roarDur_ + rng_.range(1.2, 3.5);
      holdIfOnce(SoundId::DesertWormBellow, nextRoar_);
    }
  } else {
    nextRoar_ = 0;
  }
  float bellow = 0;
  const double rt = t_ - roarStart_;
  if (rt >= 0 && rt < roarDur_) {
    const double u = rt / roarDur_;
    const double env = std::min(1.0, rt / 0.3) * std::min(1.0, (roarDur_ - rt) / 0.8);
    const double hz = 30.0 + 56.0 * std::sin(3.14159265 * std::pow(u, 0.7)) + 3.0 * std::sin(kTwoPi * 5.5 * rt);
    roarPhase_ += kTwoPi * hz * dt;
    // After a recording of sandworm sounds: a very deep, rough tone with strong harmonics up to about 200 Hz, trembling 17 to 34 times a second (unevenly).
    roarTrem_ += kTwoPi * (26.0 + 8.0 * std::sin(kTwoPi * 0.9 * rt)) * dt;
    const double tone = std::tanh(2.4 * std::sin(roarPhase_) + 1.5 * std::sin(2 * roarPhase_ + 0.6) +
                                  1.0 * std::sin(3 * roarPhase_ + 1.1) + 0.5 * std::sin(4 * roarPhase_ + 1.7));
    bellow = static_cast<float>(tone * env * (1.0 + 0.3 * std::sin(roarTrem_)));
  }
  roarLow_[0] += (bellow - roarLow_[0]) * lowRoar_;
  roarLow_[1] += (roarLow_[0] - roarLow_[1]) * lowRoar_;
  const float roarOut = roarLow_[1] * 0.45f * wormNear_;
  if (place_[kWorm].on && std::fabs(roarOut) > 1e-9f) place_[kWorm].v.add(gate(SoundId::DesertWormBellow) * roarOut * stereoRef_, room_, nch);  // the bellow comes from the worm (nothing to add between bellows)
  // Crushing: chewing. Each thing it swallows is ground between a few soft bites, every one a
  // short swell of low-passed noise (no sharp start, so it never sounds like a shot), over a faint
  // low grumble.
  float crunchEnv[4] = {};  // the chewing of each slot (placed where it was crushed)
  for (int i = 0; i < 4; ++i) {
    const Crunch& c = crunches_[i];
    const double tau = t_ - c.start;
    if (c.gain <= 0 || tau > 2.4) place_[kCrunch0 + i].on = false;
    if (c.gain <= 0 || tau < 0 || tau > 2.4) continue;
    for (int b = 0; b < c.bites; ++b) {
      // A wet chomp, after a recording of a monster biting: it swells over about 70 ms and fades over about 130 ms, gritty throughout.
      const double bt = tau - c.bite[b];
      if (bt < 0 || bt > 0.3) continue;
      const double swell = bt < 0.07 ? std::pow(bt / 0.07, 1.5) : std::exp(-(bt - 0.07) / 0.06);
      const double grit = 0.65 + 0.35 * std::sin(kTwoPi * 61.0 * bt + c.bite[b] * 40.0) * std::sin(kTwoPi * 37.0 * bt + 1.0);
      crunchEnv[i] += static_cast<float>(c.gain * c.force[b] * swell * grit);
    }
    const float g = static_cast<float>(c.gain * std::sin(kTwoPi * 62.0 * tau) * std::min(1.0, tau / 0.12) * std::exp(-tau / 0.7));
    if (place_[kCrunch0 + i].on) place_[kCrunch0 + i].v.add(gate(SoundId::DesertWormChew) * g * 0.03f * stereoRef_, room_, nch);
  }
  const bool chewing = crunchEnv[0] > 0 || crunchEnv[1] > 0 || crunchEnv[2] > 0 || crunchEnv[3] > 0;

  // Wind and sand are the bed, one chain per speaker. The tornado's roar, the worm's growl and the
  // chewing are placed: noise per chain, weighted by how near each speaker is to the sound. The
  // crickets are voices, which only the stereo pair carries until they are placed.
  for (int ch = 0; ch < chains_; ++ch) {
    if (!live(AmbientKind::Desert, ch)) continue;
    Rng& r = chainRng(ch);
    const float n = noise(r) * noiseScale_;
    howl_[ch][0] += howlF * howl_[ch][1];  // a state-variable resonance: [0] its low-pass, [1] its band-pass (the howl)
    howl_[ch][1] += howlF * (n - howl_[ch][0] - 0.14f * howl_[ch][1]);
    desertLow_[ch][0] += (n - desertLow_[ch][0]) * lowWind;  // and under it a soft body (a breath, the bass channel has it)
    desertLow_[ch][1] += (desertLow_[ch][0] - desertLow_[ch][1]) * lowWind;
    // (Past the stereo pair, whose generator must advance as it always did, a layer that is silent is not computed.)
    if (ch < 2 || sandLevel > 0) {
      const float n2 = noise(r) * noiseScale_;
      sandLow_[ch][0] += (n2 - sandLow_[ch][0]) * lowSandCut_;
      sandLow_[ch][1] += (n2 - sandLow_[ch][1]) * lowSandTop_;
    }
    if (ch < 2 || roar > 0) {
      const float n3 = noise(r) * noiseScale_;
      tornadoLow_[ch][0] += (n3 - tornadoLow_[ch][0]) * lowTornado_;
      tornadoLow_[ch][1] += (tornadoLow_[ch][0] - tornadoLow_[ch][1]) * lowTornado_;
    }
    // The chewing: the slots' envelopes weighted for this chain. Only the stereo pair keeps its
    // noise running while nothing chews (its generator must advance as it always did).
    float chew = 0;
    if (chewing)
      for (int i = 0; i < 4; ++i)
        if (crunchEnv[i] > 0) chew += weight(kCrunch0 + i, ch) * crunchEnv[i];
    float crunchOut = 0;
    if (ch < 2 || chewing) {
      const float nc = noise(r) * noiseScale_;
      crunchLow_[ch][0] += (nc - crunchLow_[ch][0]) * lowCrunch_;
      crunchLow_[ch][1] += (crunchLow_[ch][0] - crunchLow_[ch][1]) * lowCrunch_;
      // the wet crunch: noise below about 800 Hz (steeply: the recording has its energy at 250 Hz to 1 kHz and next to nothing above 4 kHz), over a little grinding
      crunchTop_[ch][0] += (nc - crunchTop_[ch][0]) * lowCrunchTop_;
      crunchTop_[ch][1] += (crunchTop_[ch][0] - crunchTop_[ch][1]) * lowCrunchTop_;
      crunchTop_[ch][2] += (crunchTop_[ch][1] - crunchTop_[ch][2]) * lowCrunchTop_;
      crunchOut = gate(SoundId::DesertWormChew) * (crunchLow_[ch][1] * 1.0f + crunchTop_[ch][2] * 12.0f) * chew;
    }
    if (ch < 2 || growl > 0) {
      const float n4 = noise(r) * noiseScale_;
      deepLow_[ch][0] += (n4 - deepLow_[ch][0]) * lowDeep_;
      deepLow_[ch][1] += (deepLow_[ch][0] - deepLow_[ch][1]) * lowDeep_;
    }
    float placed = crunchOut;
    if (roar > 0) placed += gate(SoundId::DesertTornado) * weight(kTornado, ch) * tornadoLow_[ch][1] * 8.0f * roar;
    if (growl > 0) placed += gate(SoundId::DesertWormGrowl) * weight(kWorm, ch) * (drone * 0.8f + deepLow_[ch][1] * 7.0f) * growl;
    voiceOut_[ch] += placed * mixDesert;
    out[ch] = gate(SoundId::DesertWind) * (howl_[ch][1] * 1.9f + desertLow_[ch][1] * 1.6f) * windGain + gate(SoundId::DesertSand) * (sandLow_[ch][1] - sandLow_[ch][0]) * 0.12f * sandLevel +
              (ch < 2 && nch <= 2 ? chirps * (ch ? 0.9f : 1.0f) : 0.0f);
  }
  flushRoom(voiceOut_, mixDesert);
}

void Ambience::citySample(const AmbientParams& p, float out[kMaxChannels]) {
  (void)p;
  const double dt = 1.0 / rate_;
  const float day = 1.0f - 0.55f * night_;
  // Cars passing by now and then: an engine swell that sinks in pitch as it goes, panned across.
  if (nextPass_ == 0) nextPass_ = t_ + rng_.range(0.3, 1.5);
  if (t_ >= nextPass_) {
    Pass& v = *std::min_element(std::begin(passes_), std::end(passes_), [](const Pass& a, const Pass& b) { return a.start < b.start; });
    v.start = t_;
    v.dur = rng_.range(1.4, 2.6);
    v.pitch = static_cast<float>(rng_.range(80, 125));
    v.pan = static_cast<float>(rng_.range(0.1, 0.9));
    v.gain = static_cast<float>(rng_.range(0.5, 1.0));
    nextPass_ = t_ + rng_.range(1.2, 4.5) * (1.0 + 2.0 * night_);
    holdIfOnce(SoundId::CityCar, nextPass_);
    Place& pl = place_[kEngine0 + static_cast<int>(&v - passes_)];  // the car is placed where its pan says
    pl.src = panSource(v.pan);
    pl.v.setTarget(layout_, pl.src, true);
  }
  // Each engine is one mono sound, low-passed on its own and placed; the stereo pan is the spatializer's.
  const int nch = layout_.channels();
  for (int i = 0; i < 4; ++i) {
    Pass& v = passes_[i];
    float tone = 0;
    const double tau = t_ - v.start;
    if (!(v.gain <= 0 || tau < 0 || tau > v.dur)) {
      const double u = tau / v.dur;
      const double env = std::sin(3.14159265 * u) * std::sin(3.14159265 * u);
      v.phase += kTwoPi * v.pitch * (1.3 - 0.55 * u) * dt;  // the pitch sinks as it drives away
      tone = static_cast<float>(std::tanh(1.8 * std::sin(v.phase) + 0.8 * std::sin(2 * v.phase + 0.4) + 0.5 * std::sin(3 * v.phase)) * env * v.gain);
    }
    engineLow_[i] += (tone - engineLow_[i]) * lowEngine_;
    if (tone != 0 || std::fabs(engineLow_[i]) > 1e-7f) place_[kEngine0 + i].v.add(gate(SoundId::CityCar) * engineLow_[i] * 0.16f * day, room_, nch);
  }
  // Horns: now and then one or two honks, rarer at night.
  if (nextHonk_ == 0) nextHonk_ = t_ + rng_.range(2.0, 6.0);
  if (t_ >= nextHonk_) {
    Honk& h = *std::min_element(std::begin(honks_), std::end(honks_), [](const Honk& a, const Honk& b) { return a.start < b.start; });
    h.start = t_;
    h.pitch = static_cast<float>(rng_.range(0.88, 1.18));
    h.pan = static_cast<float>(rng_.range(0.1, 0.9));
    h.gain = static_cast<float>(rng_.range(0.6, 1.0));
    h.long_ = rng_.chance(0.2) ? 1.0f : 0.0f;
    h.count = (h.long_ > 0 || rng_.chance(0.55)) ? 1 : 2;
    nextHonk_ = t_ + rng_.range(5.0, 16.0) * (1.0 + 2.5 * night_);
    holdIfOnce(SoundId::CityHorn, nextHonk_);
    place_[kHorn].src = panSource(h.pan);  // honks are seconds apart: one place serves them all
    place_[kHorn].v.setTarget(layout_, place_[kHorn].src, true);
  }
  float horn = 0;
  for (Honk& h : honks_) {
    const double tau = t_ - h.start;
    if (h.gain <= 0 || tau < 0 || tau > 1.2) continue;
    const double len = h.long_ > 0 ? 0.8 : 0.22, gap = 0.34;
    for (int k = 0; k < h.count; ++k) {
      const double lt = tau - k * gap;
      if (lt < 0 || lt > len) continue;
      const double env = std::min(1.0, lt / 0.01) * std::min(1.0, (len - lt) / 0.04);
      h.phaseA += kTwoPi * 420.0 * h.pitch * dt;
      h.phaseB += kTwoPi * 530.0 * h.pitch * dt;  // two notes a third apart, like a car horn
      const float s = static_cast<float>((std::tanh(3.0 * std::sin(h.phaseA)) + std::tanh(3.0 * std::sin(h.phaseB))) * 0.5 * env * h.gain);
      horn += s;
    }
  }
  hornLow_ += (horn - hornLow_) * lowHorn_;
  if (horn != 0 || std::fabs(hornLow_) > 1e-7f) place_[kHorn].v.add(gate(SoundId::CityHorn) * hornLow_ * 0.045f, room_, nch);
  // The siren of an ambulance or a fire engine: two notes, the pitch gliding between them.
  const float sirenTarget = std::fmod(t_, 1.0) < 0.5 ? 960.0f : 770.0f;
  sirenFreq_ += (sirenTarget - sirenFreq_) * 0.0025f * 48000.0f / static_cast<float>(rate_);
  sirenPhase_ += kTwoPi * sirenFreq_ * dt;
  const float siren = static_cast<float>(std::tanh(1.6 * std::sin(sirenPhase_)) * 0.8 + 0.25 * std::sin(2 * sirenPhase_)) * sirenNear_ * std::sqrt(sirenNear_);
  // The fire engine's siren is a slow wail: the pitch rises and falls smoothly over about three and a
  // half seconds ("uuhh-wwiiww-hhuu"), with a little vibrato and a vowel-like roundness, where the
  // ambulance's is a quick alternation of two notes.
  const double sweep = 0.5 - 0.5 * std::cos(kTwoPi * t_ / 3.5);
  const double wailHz = (430.0 + 520.0 * sweep) * (1.0 + 0.012 * std::sin(kTwoPi * 5.5 * t_));
  wailPhase_ += kTwoPi * wailHz * dt;
  const float wail = static_cast<float>(std::tanh(1.3 * std::sin(wailPhase_)) * 0.75 + 0.3 * std::sin(2 * wailPhase_ + 0.7) +
                                        0.15 * std::sin(0.5 * wailPhase_)) *
                     wailNear_ * std::sqrt(wailNear_) * (0.8f + 0.2f * static_cast<float>(sweep));
  // A train: a deep rumble and the clatter of wheels over the rail joints, and a horn as it arrives.
  // The wheels beat out "klack-klack ... klack-klack": two quick knocks, then a pause, over and over
  // (the two axles of a bogie crossing a rail joint). Each knock is a woody thunk, not a click.
  // The wheels only knock while the train rolls, and slower as it slows down; standing at the
  // platform it is silent, apart from the squeal of the brakes and the hiss of the air as it stops.
  trainClock_ += dt * trainMove_ * (1.0 + 0.2 * trainNear_);
  if (trainClock_ >= kKlackPeriod) trainClock_ -= kKlackPeriod;
  float clack = 0, thunk = 0;
  for (int k = 0; k < 2; ++k) {
    const double tau = trainClock_ - k * 0.21;
    if (tau < 0 || tau > 0.4) continue;
    const double rise = 1.0 - std::exp(-tau / 0.004);
    const double gain = k ? 0.8 : 1.0;  // the second knock is a little softer
    clack += static_cast<float>(gain * rise * std::exp(-tau / 0.05));
    thunk += static_cast<float>(gain * rise * std::exp(-tau / 0.09) * std::sin(kTwoPi * (k ? 105.0 : 92.0) * tau));
  }
  const double squealHz = 1500.0 + 900.0 * trainMove_;  // the pitch falls as the train slows
  trainSquealPhase_ += kTwoPi * squealHz * dt;
  const float squeal = static_cast<float>(std::tanh(1.5 * std::sin(trainSquealPhase_)) * 0.6 + 0.4 * std::sin(trainSquealPhase_ * 1.51 + 0.4)) *
                       trainBrake_ * (0.85f + 0.15f * static_cast<float>(std::sin(kTwoPi * 7.0 * t_))) * trainNear_;  // a wavering squeal
  if (trainNear_ > 0.2f && !trainHorned_) { trainHorned_ = true; trainHornStart_ = t_; }
  if (trainNear_ < 0.03f) trainHorned_ = false;
  float trainHorn = 0;
  const double th = t_ - trainHornStart_;
  if (th >= 0 && th < 1.4) {
    const double env = std::min(1.0, th / 0.05) * std::min(1.0, (1.4 - th) / 0.25);
    trainHornPhase_ += kTwoPi * 311.0 * dt;
    trainHorn = static_cast<float>(env * (std::tanh(2.0 * std::sin(trainHornPhase_)) + 0.7 * std::tanh(2.0 * std::sin(trainHornPhase_ * 1.26)))) * 0.5f;
  }
  // A fire: a low roar and crackling.
  const bool crackle = rng_.uniform() < std::min(1.0, 90.0 * fireNear_ * dt * 4.0);
  float spark = 0.0f;
  if (crackle) {
    const float strength = static_cast<float>(rng_.range(0.4, 1.0));  // (drawn before the sign: the order of operands is not fixed)
    spark = strength * (rng_.chance(0.5) ? 1.0f : -1.0f);
  }
  fireCrack_ += (spark - fireCrack_) * 0.35f;

  // The sources the world has a place for sound from where they are: the sirens, the train's knocks and
  // horn and the fire's sparks are mono sounds, placed at their emitters (a place that is off is silent).
  // (Switched off once the sound has died away and is not wanted any more; a wanted one that is still
  // swelling in stays on, so that it is placed from its first moment.)
  if (sirenNear_ < 1e-3f && !(p.siren > 0)) place_[kSiren].on = false;
  if (wailNear_ < 1e-3f && !(p.wail > 0)) place_[kWail].on = false;
  if (trainNear_ < 1e-3f && !(p.train > 0)) place_[kTrain].on = false;
  if (planeNear_ < 1e-3f && !(p.plane > 0)) place_[kPlane].on = false;
  if (fireNear_ < 1e-3f && !(p.fire > 0)) place_[kFire].on = false;
  if (place_[kSiren].on) place_[kSiren].v.add(gate(SoundId::CitySiren) * siren * 0.15f * stereoRef_, room_, nch);
  if (place_[kWail].on) place_[kWail].v.add(gate(SoundId::CityWail) * wail * 0.13f * stereoRef_, room_, nch);
  if (place_[kTrain].on) place_[kTrain].v.add((gate(SoundId::CityTrain) * thunk * 0.12f * trainNear_ * trainMove_ + gate(SoundId::CityTrainHorn) * trainHorn * 0.05f * trainNear_ +
                                              gate(SoundId::CityTrainBrakes) * squeal * 0.08f) * stereoRef_, room_, nch);
  if (place_[kFire].on) place_[kFire].v.add(gate(SoundId::CityFire) * fireCrack_ * 0.3f * fireNear_ * stereoRef_, room_, nch);

  const float mixCity = mix_[static_cast<int>(AmbientKind::City)];
  // Traffic is the bed, one chain per speaker. The train's rumble and clatter, the fire's roar and the
  // jet are noise too, but they come from somewhere: each chain plays its own noise (so they stay wide
  // and unlike one another) weighted by how near the speaker is to the source. The first two chains
  // always run, so that the draws of the shared generator do not depend on where anything is.
  for (int ch = 0; ch < chains_; ++ch) {
    const bool bed = live(AmbientKind::City, ch);
    const float wTrain = weight(kTrain, ch), wFire = weight(kFire, ch), wPlane = weight(kPlane, ch);
    const bool train = ch < 2 || wTrain >= 1e-3f, fire = ch < 2 || wFire >= 1e-3f, plane = ch < 2 || wPlane >= 1e-3f;
    if (!bed && !train && !fire && !plane) continue;
    Rng& r = chainRng(ch);
    if (bed) {
      const float n = noise(r) * noiseScale_;
      carLow_[ch][0] += (n - carLow_[ch][0]) * lowCar_;
      carLow_[ch][1] += (carLow_[ch][0] - carLow_[ch][1]) * lowCar_;
      const float n2 = noise(r) * noiseScale_;
      carMid_[ch][0] += (n2 - carMid_[ch][0]) * lowCarMid_;
      carMid_[ch][1] += (n2 - carMid_[ch][1]) * lowCarTop_;
      out[ch] = gate(SoundId::CityTraffic) * carLow_[ch][1] * 9.0f * 0.075f * day + gate(SoundId::CityTraffic) * (carMid_[ch][0] - carMid_[ch][1]) * 0.45f * 0.04f * day;
    }
    float placed = 0;
    if (train) {
      const float n3 = noise(r) * noiseScale_;
      trainLow_[ch][0] += (n3 - trainLow_[ch][0]) * lowTrain_;
      trainLow_[ch][1] += (trainLow_[ch][0] - trainLow_[ch][1]) * lowTrain_;
      const float n4 = noise(r) * noiseScale_;
      trainBand_[ch][0] += (n4 - trainBand_[ch][0]) * lowTrainBand_;
      trainBand_[ch][1] += (n4 - trainBand_[ch][1]) * lowKlack_;
      trainHissLow_[ch] += (n4 - trainHissLow_[ch]) * 0.25f;  // what the low-pass leaves of the noise is the hiss
      placed += wTrain * ((gate(SoundId::CityTrain) * trainLow_[ch][1] * 9.0f * 0.07f * trainNear_ * trainNear_ +
                           gate(SoundId::CityTrain) * (trainBand_[ch][0] - trainBand_[ch][1]) * 1.6f * clack * trainNear_) * trainMove_ +
                          gate(SoundId::CityTrainAir) * (n4 - trainHissLow_[ch]) * 0.9f * trainHiss_ * trainNear_);
    }
    if (fire) {
      const float n5 = noise(r) * noiseScale_;
      fireLow_[ch][0] += (n5 - fireLow_[ch][0]) * lowFire_;
      fireLow_[ch][1] += (fireLow_[ch][0] - fireLow_[ch][1]) * lowFire_;
      placed += gate(SoundId::CityFire) * wFire * fireLow_[ch][1] * 9.0f * 0.11f * fireNear_;
    }
    if (plane) {
      const float n6 = noise(r) * noiseScale_;
      planeLow_[ch][0] += (n6 - planeLow_[ch][0]) * lowJet_;
      planeLow_[ch][1] += (planeLow_[ch][0] - planeLow_[ch][1]) * lowJet_;
      placed += gate(SoundId::CityPlane) * wPlane * planeLow_[ch][1] * 9.0f * 0.06f * planeNear_ * planeNear_;
    }
    voiceOut_[ch] += placed * mixCity;
  }
  flushRoom(voiceOut_, mixCity);
}

float Ambience::krakenVoice(KrakenVoice& v, double f0, float rough, float gravel) {
  v.phase += f0 / rate_;
  if (v.phase >= 1.0) {
    v.phase -= 1.0;
    ++v.cycle;
  }
  // A glottal pulse: a sharp rise that dies away (its mean is taken off). With roughness every second pulse is weaker, which is
  // what makes a big cat's roar harsh, and an octave of subharmonic roughness underneath it.
  const float strength = (v.cycle & 1u) ? 1.0f - 0.5f * rough : 1.0f;
  const float pulse = strength * (static_cast<float>(std::exp(-7.0 * v.phase)) - 0.14f);
  const float n = noise(fxRng_) * noiseScale_;
  v.gravel += (n - v.gravel) * lowGravel_;
  const float src = pulse + gravel * v.gravel * 4.0f;
  float sum = 0;
  const float gains[3] = {1.0f, 0.8f, 0.45f};
  for (int i = 0; i < 3; ++i) {  // three resonances (state-variable filters), Q about 4
    v.res[i][0] += krakenRes_[i] * v.res[i][1];
    const float high = src - v.res[i][0] - 0.25f * v.res[i][1];
    v.res[i][1] += krakenRes_[i] * high;
    sum += gains[i] * v.res[i][1];
  }
  v.low[0] += (sum - v.low[0]) * lowKraken_;
  v.low[1] += (v.low[0] - v.low[1]) * lowKraken_;
  return v.low[1];
}

void Ambience::aquariumSample(const AmbientParams& p, float out[kMaxChannels]) {
  const double dt = 1.0 / rate_;
  const int nch = layout_.channels();
  const bool room3d = nch > 2;  // in a room the water is all around: bubbles rise at every side
  const float mixAq = mix_[static_cast<int>(AmbientKind::Aquarium)];
  if (storm_ < 1e-3f && !(p.storm > 0)) place_[kGrowl].on = false;
  // An aquarium is all but silent: bubbles, glints of tiny ones, and what swims by.
  // Random bubbles rise now and then, sometimes in a little cluster.
  if (nextBubble_ == 0) nextBubble_ = t_ + 0.5;
  if (t_ >= nextBubble_) {
    const int n = rng_.chance(0.25) ? rng_.rangeInt(2, 3) : 1;
    // In a room a cluster is a string of bubbles that rises through the water (see bubbleString).
    Source string[3];
    if (room3d) bubbleString(fxRng_, n, string);
    for (int i = 0; i < n; ++i) {
      // (the draws are made one after the other: the arguments of a call are evaluated in no fixed order, and the sound must not depend on the compiler)
      const double delay = i * rng_.range(0.05, 0.22);
      const float hz = static_cast<float>(rng_.range(350, 1100));
      const float length = static_cast<float>(rng_.range(0.04, 0.10));
      const float gain = static_cast<float>(rng_.range(0.03, 0.07));
      bubble(SoundId::AquariumBubbles, delay, hz, length, gain, room3d ? &string[i] : nullptr);
    }
    nextBubble_ = t_ + rng_.range(0.25, 1.4) * (1.0 + 0.8 * night_);
  }
  for (int i = 0; i < 10; ++i) {
    const Bubble& b = bubbles_[i];
    const double tau = t_ - b.start;
    if (tau > b.dur) place_[kBubble0 + i].on = false;
    if (b.amp <= 0 || tau < 0 || tau > b.dur) continue;
    // A bubble sings a short rising note: it starts at f0 and climbs as it shrinks.
    const double phase = kTwoPi * b.f0 * (tau + 1.1 * tau * tau / b.dur);
    const float v = static_cast<float>(std::sin(phase) * (1.0 - std::exp(-tau * 900.0)) *
                                       std::exp(-tau / (b.dur * 0.38))) * b.amp;
    if (place_[kBubble0 + i].on) place_[kBubble0 + i].v.add(gate(b.sound) * v, room_, nch);  // the blip's own pan law, or its place in the room
  }

  // A whale passing: a phrase of three to five units that repeats while it is near. Each unit is a tone that glides, with harmonics under a
  // formant that rises during it, sometimes a subharmonic and a pulsing grunt, and a breath of noise; it is heard through the water.
  float song = 0;
  const float whaleLevel = whale_ * std::sqrt(whale_);
  if (whale_ > 0.03f) {
    if (nextSong_ == 0) nextSong_ = t_ + rng_.range(1.0, 3.0);
    const bool singing = t_ - song_.start <= song_.dur && song_.dur > 0;
    if (!singing && t_ >= nextSong_) {
      const double dur = rng_.range(3.0, 5.0);
      rng_.range(70, 110);  // (the old pitch draw, kept so that the other sounds' dice stay as they are)
      song_ = Song{};
      song_.start = t_;
      song_.dur = dur;
      song_.pan = static_cast<float>(rng_.range(0.3, 0.7));
      nextSong_ = t_ + song_.dur + rng_.range(3.0, 8.0) * (1.6 - whale_);
      holdIfOnce(SoundId::AquariumWhale, nextSong_);
      // One or two units share the phrase; their pitches are drawn from the effects' dice.
      song_.units = dur > 4.4 ? 2 : 1;
      const double gap = 0.4;
      double at = 0.05;
      for (int i = 0; i < song_.units; ++i) {
        Song::Unit& u = song_.unit[i];
        u.at = at;
        u.len = (dur - 0.1 - gap * (song_.units - 1)) / song_.units;
        at += u.len + gap;
        const float top = static_cast<float>(fxRng_.range(160.0, 215.0));
        for (int k = 0; k < 4; ++k) u.f[k] = static_cast<float>(fxRng_.range(135.0, top));
        if (fxRng_.chance(0.5)) u.f[0] = top;  // some start high and sink, some start low
      }
      // The phrase starts where the whale is (a caller that has no whale on the stage keeps the old random pan).
      const Emitter& whale = p.emitters[static_cast<int>(EmitterKey::Whale)];
      place_[kWhale].src = whale.level > 0 ? stageSource(whale.x, whale.y, 0.6f, 0.4f) : panSource(song_.pan);
      place_[kWhale].v.setTarget(layout_, forLayout(place_[kWhale].src), true);
      place_[kWhale].on = true;
    }
  } else {
    nextSong_ = 0;
  }
  if (t_ - song_.start <= song_.dur && song_.dur > 0) {
    const double tau = t_ - song_.start;
    double sum = 0;
    for (int i = 0; i < song_.units; ++i) {
      const Song::Unit& u = song_.unit[i];
      const double local = tau - u.at;
      if (local < 0 || local > u.len) continue;
      const double x = local / u.len;
      const double rise = std::clamp(x / 0.55, 0.0, 1.0), fall = std::clamp((1.0 - x) / 0.3, 0.0, 1.0);
      const double env = std::min(rise * rise * (3.0 - 2.0 * rise), fall * fall * (3.0 - 2.0 * fall));  // a slow swell and a quicker fade
      const double seg = x * 3.0;
      const int k = std::min(2, static_cast<int>(seg));
      const double m = seg - k, smooth = m * m * (3.0 - 2.0 * m);
      const double f = u.f[k] + (u.f[k + 1] - u.f[k]) * smooth;
      song_.phase += kTwoPi * f * dt;
      sum += (std::sin(song_.phase) + 0.02 * std::sin(2.0 * song_.phase + 0.3) + 0.03 * std::sin(3.0 * song_.phase + 0.6)) * env;
    }
    whaleLow_[0] += (static_cast<float>(sum) - whaleLow_[0]) * lowWhale_;
    whaleLow_[1] += (whaleLow_[0] - whaleLow_[1]) * lowWhale_;
    song = whaleLow_[1] * whaleLevel * 0.25f;
    if (place_[kWhale].on) place_[kWhale].v.add(gate(SoundId::AquariumWhale) * song * 1.4f, room_, nch);
  } else {
    place_[kWhale].on = false;
  }

  // The kraken as it nears: now and then a growl, a rough, pulsing voice like a lion's but far lower, from where it is.
  if (storm_ > 0.04f) {
    if (nextGrowl_ == 0) nextGrowl_ = t_ + rng_.range(0.5, 1.5);
    if (t_ >= nextGrowl_ && t_ - growlStart_ > growlDur_) {
      growlStart_ = t_;
      growlDur_ = rng_.range(1.2, 2.2);
      nextGrowl_ = t_ + growlDur_ + rng_.range(2.0, 5.0) * (1.5 - std::min(1.0f, storm_));
      holdIfOnce(SoundId::AquariumKrakenGrowl, nextGrowl_);
    }
  } else {
    nextGrowl_ = 0;
  }
  if (t_ - growlStart_ <= growlDur_ && place_[kGrowl].on) {
    const double tau = t_ - growlStart_, x = tau / growlDur_;
    const double env = std::pow(std::sin(3.14159265 * x), 0.6) * (0.65 + 0.35 * std::sin(kTwoPi * 21.0 * tau));  // it pulses, about 21 times a second
    const double f0 = 30.0 + 22.0 * std::sin(3.14159265 * x) * (1.0 + 0.1 * std::sin(kTwoPi * 7.0 * tau));  // it rises and falls, as a roar does
    const float v = krakenVoice(growlVoice_, f0, static_cast<float>(0.4 + 0.5 * x), 0.5f);
    place_[kGrowl].v.add(gate(SoundId::AquariumKrakenGrowl) * v * static_cast<float>(env) * std::min(1.0f, storm_) * 1.1f * stereoRef_, room_, nch);
  }
  // What its tentacles catch is gulped: a tick of the jaws, then four muffled glugs, each an almost pure tone that sinks in pitch (after a recording:
  // the first swells over 70 ms, the second pops, the third is faint, the fourth climbs).
  float bite = 0;
  bool biting = false;  // a gulp is under way or about to start
  struct Glug { double at, from, to, rate, attack, decay, gain; };  // start, pitch it starts and settles at (Hz), how fast it settles (s), its swell and fade (s), its level
  static constexpr Glug kGlugs[4] = {{0.06, 800.0, 230.0, 0.05, 0.05, 0.12, 0.7},  {0.215, 360.0, 120.0, 0.03, 0.003, 0.03, 0.75},
                                     {0.275, 420.0, 130.0, 0.04, 0.003, 0.03, 0.25}, {0.355, 260.0, 380.0, 0.03, 0.02, 0.05, 0.3}};
  for (const Gulp& g : gulps_) {
    const double tau = t_ - g.start;
    if (g.used && tau <= 0.5) biting = true;
    if (!g.used || tau < 0 || tau > 0.5) continue;
    if (tau < 0.012) bite += noise(fxRng_) * static_cast<float>(std::exp(-tau / 0.0012)) * 0.9f;  // the jaws: a click, bright and short
    for (const Glug& gl : kGlugs) {
      const double s = tau - gl.at * g.pitch;
      if (s < 0 || s > 0.3) continue;
      const double phase = kTwoPi * g.pitch * (gl.to * s + (gl.from - gl.to) * gl.rate * (1.0 - std::exp(-s / gl.rate)));
      bite += static_cast<float>((std::sin(phase) + 0.1 * std::sin(2.0 * phase + 0.5)) * (1.0 - std::exp(-s / gl.attack)) * std::exp(-s / gl.decay) * gl.gain);
    }
  }
  if (place_[kGulp].on) {
    place_[kGulp].v.add(gate(SoundId::AquariumKrakenGulp) * bite * 0.7f * stereoRef_, room_, nch);  // from the kraken's mouth
    if (!biting) place_[kGulp].on = false;
  }

  // The bed is the glints of tiny bubbles, each speaker (or ear) with its own. Bubbles, song, growl and bites are voices, each with its place.
  for (int ch = 0; ch < chains_; ++ch) {
    if (!live(AmbientKind::Aquarium, ch)) continue;
    float glint = 0;
    Micro& m = micro_[ch];
    if (m.env > 1e-4f) {
      m.phase += m.inc;
      m.inc *= 1.00012f;  // it climbs as it shrinks, like the bubbles do
      glint = gate(SoundId::AquariumGlints) * std::sin(m.phase) * m.env;
      m.env *= m.decay;
    } else if (microRng_[ch].uniform() < 1.5 * dt) {  // about one tiny bubble a second and a half in each speaker
      m.env = static_cast<float>(microRng_[ch].range(0.008, 0.020)) * (1.0f - 0.25f * night_);
      m.inc = static_cast<float>(kTwoPi * microRng_[ch].range(1500.0, 5000.0) / rate_);
      m.decay = static_cast<float>(std::exp(-1.0 / (rate_ * microRng_[ch].range(0.008, 0.02))));
      m.phase = 0;
    }
    out[ch] = glint;
  }
  flushRoom(voiceOut_, mixAq);
}

float Ambience::coeff(float seconds) const {
  return 1.0f - std::exp(-1.0f / (static_cast<float>(rate_) * seconds));
}

void Ambience::menaceSample(const AmbientParams& p, float out[kMaxChannels]) {
  std::fill(out, out + chains_, 0.0f);
  if (menace_ < 1e-3f) {  // nothing of the catastrophe sounds: its placed sources are off (unless it is just swelling in)
    if (!(p.menace > 0)) place_[kTitan].on = place_[kWinged].on = place_[kFlames].on = place_[kBeast].on = place_[kChopper].on = place_[kSub].on = place_[kFlood].on = place_[kMeteor].on = false;
    return;
  }
  if (flames_ < 1e-3f && !(p.flames > 0)) place_[kFlames].on = false;
  if (wingedNear_ < 1e-3f && !(p.winged > 0)) place_[kWinged].on = false;
  const int nch = layout_.channels();
  const double dt = 1.0 / rate_;
  const float level = menace_;
  // The rush, the hiss and the rotor's chop are noise, one chain per speaker; the whine, the
  // thumps, the roars and the bubbles are voices of the stereo pair.
  const double chop = p.kind == AmbientKind::Desert ? std::pow(0.5 + 0.5 * std::sin(kTwoPi * 11.5 * t_), 2.2) : 0.0;
  double blade = 0;
  float rotorTone = 0;
  if (p.kind == AmbientKind::Aquarium) {
    rotorPhase_ += kTwoPi * 6.9 * dt;
    blade = std::pow(0.5 + 0.5 * std::sin(rotorPhase_), 1.4);
    rotorTone = static_cast<float>((std::sin(rotorPhase_ * 8.0) + 0.6 * std::sin(rotorPhase_ * 16.0 + 1.0) + 0.35 * std::sin(rotorPhase_ * 24.0 + 2.0)) * (0.55 + 0.45 * blade));
  }
  for (int ch = 0; ch < chains_; ++ch) {
    if (!live(p.kind, ch)) continue;
    const float n = noise(chainRng(ch)) * noiseScale_;
    menaceLow_[ch][0] += (n - menaceLow_[ch][0]) * lowThump_;
    menaceLow_[ch][1] += (menaceLow_[ch][0] - menaceLow_[ch][1]) * lowThump_;
    out[ch] = 0;
    switch (p.kind) {
      case AmbientKind::Aquarium: {  // the submarine: gas leaking out in a low, muffled hiss, and the propeller's thrum under water
        menaceHigh_[ch] += (n - menaceHigh_[ch]) * lowHiss_;
        hissLow_[ch] += (menaceHigh_[ch] - hissLow_[ch]) * lowHiss_;
        menaceBus_[ch] += gate(SoundId::AquariumSubHiss) * weight(kSub, ch) * hissLow_[ch] * 1.6f * level *  // the hiss comes from the submarine
                          (0.7f + 0.3f * static_cast<float>(std::sin(kTwoPi * 0.7 * t_ + ch)));
        // The propeller: cavitation noise below about 200 Hz that beats with the blades (three of them, 2.3 turns a second), and the machinery's
        // hum on a shaft's harmonics, beating with them too.
        menaceBus_[ch] += gate(SoundId::AquariumSubRotor) * weight(kSub, ch) * (menaceLow_[ch][1] * 2.4f * static_cast<float>(blade) + rotorTone * 0.05f) * level;
        break;
      }
      case AmbientKind::Forest: {  // a flood: the deep roar of rushing water, surging, and the gurgling and slapping of its turbulence above it
        // (all of it below about 500 Hz: no hiss)
        floodMid_[ch][0] += (n - floodMid_[ch][0]) * lowFloodMid_;
        floodMid_[ch][1] += (floodMid_[ch][0] - floodMid_[ch][1]) * lowFloodMid_;
        const double c = static_cast<double>(ch);
        const float surge = 0.72f + 0.28f * static_cast<float>(std::sin(kTwoPi * 0.23 * t_ + 1.7 * c)) + 0.12f * static_cast<float>(std::sin(kTwoPi * 0.57 * t_ + 0.9 * c));
        const float gurgle = std::clamp(0.3f + 0.7f * static_cast<float>(std::sin(kTwoPi * 3.1 * t_ + 2.1 * c + 1.4 * std::sin(kTwoPi * 0.4 * t_)) *
                                                                         std::sin(kTwoPi * 5.3 * t_ + 1.3 * c + 1.0 * std::sin(kTwoPi * 0.9 * t_))), 0.0f, 1.0f);
        const float band = floodMid_[ch][1] - menaceLow_[ch][1];  // about 190 to 480 Hz
        menaceBus_[ch] += gate(SoundId::ForestFlood) * weight(kFlood, ch) * (menaceLow_[ch][1] * 3.2f * surge + band * 7.0f * gurgle) *
                          0.42f * level;  // the roar follows the front of the water
        break;
      }
      case AmbientKind::Desert: {  // a helicopter: the chop of the rotor, placed at the helicopter
        menaceHigh_[ch] += (n - menaceHigh_[ch]) * lowChop_;
        menaceBus_[ch] += gate(SoundId::DesertHelicopter) * weight(kChopper, ch) * (menaceHigh_[ch] * static_cast<float>(chop) * 1.9f +
                                                  menaceLow_[ch][1] * 1.5f * static_cast<float>(chop)) * 0.7f * level;
        break;
      }
      case AmbientKind::Moon: {  // the big meteor: a rumble in the ground that swells as it nears
        menaceBus_[ch] += gate(SoundId::MoonBigMeteor) * weight(kMeteor, ch) * menaceLow_[ch][1] * 4.5f * level * level;  // from where the meteor is
        break;
      }
      default: break;
    }
  }
  if (p.kind == AmbientKind::Desert) {  // the whine over the chop: one voice from the helicopter
    menacePhase_[1] += kTwoPi * 390.0 * dt;
    if (place_[kChopper].on) place_[kChopper].v.add(gate(SoundId::DesertHelicopter) * 0.012f * static_cast<float>(std::sin(menacePhase_[1])) * 0.7f * level * stereoRef_, room_, nch);
  }
  if (p.kind == AmbientKind::Aquarium) {
    // What goes on aboard now and then: a sonar ping, a creak of the hull, the clank of a valve and a pump.
    if (mach_.next == 0) mach_.next = t_ + rng_.range(1.0, 3.0);
    if (t_ >= mach_.next && t_ - mach_.at > mach_.dur) {
      mach_.kind = mach_.sequence > 0 ? mach_.sequence - 1 : (rng_.chance(0.45) ? 0 : rng_.chance(0.55) ? 1 : 2);
      mach_.at = t_;
      mach_.hz = mach_.kind == 0 ? rng_.range(1400.0, 3200.0) : mach_.kind == 1 ? rng_.range(220.0, 520.0) : rng_.range(70.0, 110.0);
      mach_.dur = mach_.kind == 0 ? 1.6 : mach_.kind == 1 ? rng_.range(0.6, 1.0) : 0.5;
      creakRes_[0] = creakRes_[1] = 0;
      mach_.next = t_ + rng_.range(3.0, 8.0) / std::max(0.4f, level);
      if (mach_.sequence > 0) {  // an audition: all three, 2 s apart
        mach_.sequence = mach_.sequence >= 3 ? 0 : mach_.sequence + 1;
        mach_.next = mach_.sequence > 0 ? t_ + 2.0 : kNever;
      } else {
        holdIfOnce(SoundId::AquariumSubMachinery, mach_.next);
      }
    }
    const double tau = t_ - mach_.at;
    float m = 0;
    if (tau >= 0 && tau <= mach_.dur) {
      if (mach_.kind == 0) {  // a ping: a pure tone that rings out, and its echo off something far away
        const double e = (1.0 - std::exp(-tau / 0.003)) * std::exp(-tau / 0.3) + (tau > 0.7 ? 0.3 * (1.0 - std::exp(-(tau - 0.7) / 0.01)) * std::exp(-(tau - 0.7) / 0.25) : 0.0);
        m = static_cast<float>(std::sin(kTwoPi * mach_.hz * tau) * e * 0.5);
      } else if (mach_.kind == 1) {  // a creak: the hull sticks and slips, a rough run of clicks of uneven strength that ring a low resonance, and the pitch sags
        const double x = tau / mach_.dur;
        const double rate = 30.0 + 20.0 * std::sin(3.14159265 * x);  // clicks a second
        float click = 0;
        if (fxRng_.uniform() < rate * dt) {
          const float strength = static_cast<float>(fxRng_.range(0.3, 1.0));  // (drawn before the sign: the order of operands is not fixed)
          click = strength * (fxRng_.chance(0.5) ? 1.0f : -1.0f);
        }
        const float fc = static_cast<float>(kTwoPi * mach_.hz * (1.0 - 0.3 * x) / rate_);
        creakRes_[0] += fc * creakRes_[1];
        creakRes_[1] += fc * (click * 6.0f - creakRes_[0] - 0.12f * creakRes_[1]);
        m = creakRes_[1] * static_cast<float>(std::sin(3.14159265 * x)) * 0.25f;
      } else {  // a clank: a dull thunk of metal on metal (noise through the muffling, and a low body), then a pump: two low thumps
        const float cn = noise(fxRng_) * noiseScale_;
        m = static_cast<float>(0.5 * std::exp(-tau / 0.03)) * cn + static_cast<float>(0.5 * std::sin(kTwoPi * mach_.hz * tau) * std::exp(-tau / 0.06));
        for (int k = 0; k < 2; ++k) {
          const double s = tau - 0.22 - 0.2 * k;
          if (s > 0) m += static_cast<float>(0.5 * std::sin(kTwoPi * 62.0 * s) * std::exp(-s / 0.05));
        }
      }
    }
    machLow_ += (m - machLow_) * (mach_.kind == 0 ? 1.0f : lowMachinery_);  // (a ping is not muffled; the rest are, a little)
    if (place_[kSub].on) place_[kSub].v.add(gate(SoundId::AquariumSubMachinery) * machLow_ * level * stereoRef_, room_, nch);
  }
  if (p.kind == AmbientKind::City && flames_ > 1e-3f) {
    const float ripScale = 1.3f / (0.577f * std::sqrt(lowFlameRip_ / 2.0f));  // back to about unit spread (the filter has two stages)
    // The streams of fire and plasma: a rushing roar (broad noise over a deep body) that is torn: the rush is chopped
    // by an irregular ripping, about a hundred small tears a second, with a bright hiss of plasma on top that tears
    // harder than the rest, and sharp crackles and zaps. Nothing in it beats in time.
    flameWander_ += (noise(rng_) - flameWander_) * static_cast<float>(1.0 - std::exp(-kTwoPi * 2.0 * dt));
    const float swell = 0.88f + 0.12f * std::clamp(flameWander_ * 45.0f, -1.0f, 1.0f);
    // The streams are placed at the monsters' fight: every chain plays its own noise, weighted by how
    // near its speaker is to the streams (the first two always run, to keep the generator's draws).
    for (int ch = 0; ch < chains_; ++ch) {
      const float w = weight(kFlames, ch);
      if (ch >= 2 && w < 1e-3f) continue;
      Rng& r = chainRng(ch);
      const float n = noise(r) * noiseScale_;
      flameHi_[ch] += (n - flameHi_[ch]) * lowFlameTop_;
      flameLo_[ch] += (n - flameLo_[ch]) * lowFlameBottom_;
      const float band = flameHi_[ch] - flameLo_[ch];  // the rush
      const float body = flameLo_[ch];                 // the deep roar under it
      const float hiss = n - flameHi_[ch];             // the plasma's bright hiss above 2.8 kHz
      flameRip_[ch][0] += (noise(r) * noiseScale_ - flameRip_[ch][0]) * lowFlameRip_;
      flameRip_[ch][1] += (flameRip_[ch][0] - flameRip_[ch][1]) * lowFlameRip_;
      const float rip = std::clamp(0.55f + 0.6f * flameRip_[ch][1] * ripScale, 0.0f, 1.8f);  // the tearing: uneven, 0 to 1.8
      float crackle = 0;
      if (r.uniform() < 40.0 * dt) crackle = noise(r) * 0.25f;
      menaceBus_[ch] += gate(SoundId::CityFlames) * w * (band * 3.2f * (0.3f + 0.7f * rip) + hiss * 0.25f * rip * rip + body * 1.0f + crackle) * swell * 0.7f * flames_;
    }
  }
  if (p.kind != AmbientKind::Mountains && p.kind != AmbientKind::City) return;
  // A creature: heavy steps and a roar now and then. The monsters of the city are bigger and slower.
  const bool big = p.kind == AmbientKind::City;
  const double period = big ? 0.95 : 0.55;
  const double ph = std::fmod(t_, period);
  const float thump = static_cast<float>(std::exp(-ph / (big ? 0.2 : 0.11)) * std::sin(kTwoPi * (big ? 44.0 : 62.0) * ph));
  const float stampRumble = (big ? 1.3f : 1.2f) * level * static_cast<float>(std::exp(-ph / 0.25));
  // The stamps are placed at the creature (the lizard, the yeti): the thump is one mono sound with a
  // bass send, the rumble under it noise per chain, weighted by how near each speaker is.
  const int body = big ? kTitan : kBeast;
  const SoundId steps = big ? SoundId::CityMonsterSteps : SoundId::MountainsYetiSteps;
  if (place_[body].on) place_[body].v.add(gate(steps) * thump * (big ? 0.36f : 0.38f) * level * stereoRef_, room_, nch);
  for (int ch = 0; ch < chains_; ++ch) {
    const float w = weight(body, ch);
    if (w >= 1e-3f && live(p.kind, ch)) menaceBus_[ch] += gate(steps) * w * menaceLow_[ch][1] * stampRumble;
  }
  if (nextMenaceRoar_ == 0) nextMenaceRoar_ = t_ + rng_.range(0.5, 1.5);
  if (t_ >= nextMenaceRoar_) {
    menaceRoarStart_ = t_;
    menaceRoarDur_ = big ? rng_.range(1.3, 2.0) : rng_.range(0.7, 1.1);  // (the yeti shouts: short)
    menaceRoarVoice_ = big && wingedNear_ > 0.5f ? (menaceRoarVoice_ + 1) % 2 : 0;  // the screech needs the winged one alive
    nextMenaceRoar_ = t_ + menaceRoarDur_ + rng_.range(2.0, 4.5);
    if (roarsLeft_ > 0 && --roarsLeft_ == 0) nextMenaceRoar_ = kNever;
  }
  const double rt = t_ - menaceRoarStart_;
  // The city's voices fade away after the breath they are given (a decaying tail); the yeti's stops with it.
  const bool screech = menaceRoarVoice_ == 1;
  const double tail = big ? (screech ? 1.0 : 1.5) : 0.0;
  if (rt >= 0 && rt < menaceRoarDur_ + tail) {
    const double u = std::min(1.0, rt / menaceRoarDur_);
    const double held = 0.55 * menaceRoarDur_;  // the city's voices hold until here and then die away
    const double fade = rt < held ? 1.0 : std::exp(-(rt - held) * (screech ? 3.2 : 2.0));
    float roar = 0;
    if (screech) {
      // The winged monster's scream: a shrill, torn cry that climbs fast (to about 2.8 kHz), shivers (a vibrato of 38 times a second, a
      // jitter in the pitch), is frequency-modulated by an inharmonic partner so that it is harsh, not sung, and has the hiss of
      // its breath in it; in its decay it drops away in pitch like a shriek that is cut short.
      const double rise = 1.0 - std::exp(-rt * 7.0);
      double hz = 1000.0 + 1300.0 * rise * (1.0 - 0.3 * u);
      if (rt > held) hz *= std::exp(-0.7 * (rt - held));
      screechJitter_ += (noise(rng_) - screechJitter_) * 0.02f;
      hz *= (1.0 + 0.045 * std::sin(kTwoPi * 38.0 * rt) + 1.0 * screechJitter_);
      menacePhase_[0] += kTwoPi * hz * dt;
      menaceMod_ += kTwoPi * hz * 1.414 * dt;
      const double index = 0.5 + 1.0 * fade;
      screechTone_ += (static_cast<float>(std::tanh(2.0 * std::sin(menacePhase_[0] + index * std::sin(menaceMod_)))) - screechTone_) * 0.35f;  // (the top is taken off: it is a cry, not a buzz)
      const double tone = screechTone_;
      const float nn = noise(rng_);
      screechHiss_ += (nn - screechHiss_) * 0.3f;
      const double hiss = nn - screechHiss_;  // the bright part of white noise
      const double rough = 1.0 + 0.5 * std::sin(kTwoPi * 83.0 * rt);
      const double attack = std::min(1.0, rt / 0.03);
      roar = static_cast<float>((tone * rough * 1.1 + hiss * 0.07) * attack * fade) * level * 0.12f * wingedNear_;
    } else if (!big) {
      // The yeti's shout: abrupt, loud and voiced, a huge creature's "HAAH!" in rage: it starts at once and falls fast (125 Hz to 62 Hz
      // in about a second), its twelve lowest harmonics are weighted by two deep vowel formants at 450 and 800 Hz, and it is hoarse (a
      // jitter in the pitch, a shiver of 7 times a second and the breath of noise in it). It is struck at once and dies away at once.
      screechJitter_ += (noise(rng_) - screechJitter_) * 0.02f;
      double hz = 62.0 + 63.0 * std::exp(-rt / 0.3);
      hz *= 1.0 + 0.03 * std::sin(kTwoPi * 7.0 * rt) + 0.8 * screechJitter_;
      menacePhase_[0] += kTwoPi * hz * dt;
      double voiced = 0;
      for (int k = 1; k <= 12; ++k) {
        const double f = k * hz;
        const double formant = 1.0 + 2.5 * std::exp(-std::pow((f - 450.0) / 180.0, 2.0)) + 1.5 * std::exp(-std::pow((f - 800.0) / 200.0, 2.0));
        voiced += formant / std::pow(k, 0.5) * std::sin(k * menacePhase_[0] + 0.7 * k);
      }
      const float nn = noise(rng_);
      screechHiss_ += (nn - screechHiss_) * 0.3f;  // (the bright part of the noise: the breath)
      const double env = (1.0 - std::exp(-rt / 0.02)) * std::exp(-rt / 0.45) * std::min(1.0, (menaceRoarDur_ - rt) / 0.15);
      roar = static_cast<float>((std::tanh(0.4 * voiced) + 0.5 * (nn - screechHiss_) * 0.12) * env) * level * 0.17f;
    } else {
      // The roars of the yeti and the lizard follow the recording of sandworm sounds: a deep, rough tone that wanders a little, with strong
      // harmonics and an uneven tremble of 18 to 34 times a second, over a growl of noise. The lizard's is lower and dies away slowly.
      double hz = (big ? 34.0 : 96.0) + (big ? 52.0 : 50.0) * std::sin(3.14159265 * std::pow(u, 0.8));
      if (big && rt > held) hz *= std::exp(-0.25 * (rt - held));
      menacePhase_[0] += kTwoPi * hz * (1.0 + 0.04 * std::sin(kTwoPi * 0.7 * rt)) * dt;
      menaceTrem_ += kTwoPi * (26.0 + 8.0 * std::sin(kTwoPi * 0.9 * rt)) * dt;
      const double tone = std::tanh(2.2 * std::sin(menacePhase_[0]) + 1.3 * std::sin(2 * menacePhase_[0] + 0.5) + 0.8 * std::sin(3 * menacePhase_[0] + 1.0) +
                                    0.5 * std::sin(4 * menacePhase_[0] + 1.7));
      const double env = std::min(1.0, rt / 0.15) * (big ? fade : std::min(1.0, (menaceRoarDur_ - rt) / 0.5));
      const double trem = 1.0 + 0.3 * std::sin(menaceTrem_);
      roar = static_cast<float>(tone * env * trem) * level * 0.13f;
      if (big) {  // the grit of the throat: noise under 300 Hz that shakes with the tremble
        const float gn = noise(rng_) * noiseScale_;
        roarGrit_[0] += (gn - roarGrit_[0]) * roarGritCoef_;
        roarGrit_[1] += (roarGrit_[0] - roarGrit_[1]) * roarGritCoef_;
        roar += roarGrit_[1] * static_cast<float>(env * (0.6 + 0.4 * std::sin(menaceTrem_))) * level * 1.2f;
      }
    }
    // The lizard and the yeti bellow from where they stand, the winged monster screeches from where it flies.
    const int id = big ? (screech ? kWinged : kTitan) : kBeast;
    const SoundId voice = !big ? SoundId::MountainsYetiRoar : screech ? SoundId::CityScreech : SoundId::CityMonsterRoar;
    if (place_[id].on) place_[id].v.add(gate(voice) * roar * stereoRef_, room_, nch);
  }
}

void Ambience::render(const AmbientParams& p, float* out, int frames) {
  const float kPresence = coeff(0.6f), kRain = coeff(1.5f), kNight = coeff(3.0f), kVolume = coeff(0.05f), kStorm = coeff(2.0f), kSlide = coeff(0.4f), kFast = coeff(12.0f), kHearth = coeff(0.5f), kSparks = coeff(0.3f);
  const float lowRoll = coeff(1.0f / 0.35f / 6.28f);
  const float rollScale = 1.0f / (0.577f * std::sqrt(lowRoll / 2.0f));
  const float lowRain = coeff(1.0f / 2500.0f / 6.28f), lowRainBody = coeff(1.0f / 1200.0f / 6.28f), lowRainPatter = coeff(1.0f / 900.0f / 6.28f);
  const float lowCrack = coeff(1.0f / 4500.0f / 6.28f), lowTear = coeff(1.0f / 400.0f / 6.28f), lowRumble = coeff(1.0f / 140.0f / 6.28f);
  const float lowSnap = coeff(1.0f / 200.0f / 6.28f);
  const float humF = 2.0f * std::sin(3.14159265f * 95.0f / static_cast<float>(rate_));  // the calm wind's hum: a soft resonance at about 95 Hz
  const int channels = layout_.channels();
  const float bassNorm = 1.0f / std::sqrt(static_cast<float>(chains_));
  const float kRoute = coeff(spatial::kSmoothingSeconds);
  const double dt = 1.0 / rate_;
  const float lowWander = coeff(1.0f / 0.45f / 6.28f);
  const float wanderScale = 1.0f / (0.577f * std::sqrt(lowWander / 2.0f));  // back to unit spread

  if (p.kind == AmbientKind::City) aimCity(p);  // the placed sounds follow their emitters, once per block
  if (p.kind == AmbientKind::Mountains) aimMountains(p);
  if (p.kind == AmbientKind::Desert) aimDesert(p);
  if (p.kind == AmbientKind::Aquarium) aimAquarium(p);
  if (p.kind == AmbientKind::Forest) aimForest(p);
  if (p.kind == AmbientKind::Moon) aimMoon(p);
  if (p.kind == AmbientKind::Fireplace) aimFireplace(p);
  if (!flashesSynced_) { seenFlashes_ = p.flashes; flashesSynced_ = true; }
  // Lightning: each new flash brings an immediate clap.
  if (p.flashes != seenFlashes_) {
    // (The counter drops when the world is rebuilt; that is no lightning.)
    if (p.flashes > seenFlashes_ && p.kind == AmbientKind::Forest) {
      clap(rng_.range(0.03, 0.10), 1.0, true);  // the strike is overhead: sound follows at once
      place_[kThunder].src = flashAt_;  // its crack comes from where it struck
      place_[kThunder].v.setTarget(layout_, forLayout(place_[kThunder].src), true);
      place_[kThunder].on = true;
    }
    if (p.flashes > seenFlashes_ && p.kind == AmbientKind::Moon) {  // the alien's flash and warble, from where the alien is
      zapStart_ = t_;
      const Emitter& alien = p.emitters[static_cast<int>(EmitterKey::Alien)];
      place_[kZap].src = stageSource(alien.x, alien.y, 0.2f, 0.0f);
      place_[kZap].v.setTarget(layout_, forLayout(place_[kZap].src), true);
      place_[kZap].on = true;
    }
    seenFlashes_ = p.flashes;
  }

  for (int i = 0; i < frames; ++i, t_ += dt) {
    for (int k = 0; k < kAmbientKinds; ++k) approach(mix_[k], static_cast<int>(p.kind) == k ? 1.0f : 0.0f, kPresence);
    approach(rain_, p.rain, kRain);
    approach(night_, p.night, kNight);
    approach(storm_, p.storm, kStorm);
    approach(tornado_, p.kind == AmbientKind::Desert ? p.tornado : 0.0f, kStorm);
    approach(whale_, p.kind == AmbientKind::Aquarium ? p.whale : 0.0f, kStorm);
    approach(avalanche_, p.kind == AmbientKind::Mountains ? p.avalanche : 0.0f, kSlide);
    approach(wormNear_, p.kind == AmbientKind::Desert ? p.worm : 0.0f, kStorm);
    approach(sirenNear_, p.kind == AmbientKind::City ? p.siren : 0.0f, kRain);
    approach(wailNear_, p.kind == AmbientKind::City ? p.wail : 0.0f, kRain);
    approach(trainNear_, p.kind == AmbientKind::City ? p.train : 0.0f, kRain);
    approach(trainMove_, p.trainMotion, kRain);
    approach(trainBrake_, p.trainBrake, kRain);
    approach(trainHiss_, p.trainHiss, kRain);
    approach(planeNear_, p.kind == AmbientKind::City ? p.plane : 0.0f, kStorm);
    approach(fireNear_, p.kind == AmbientKind::City ? p.fire : 0.0f, kRain);
    approach(menace_, p.menace, kStorm);
    approach(flames_, p.kind == AmbientKind::City ? p.flames : 0.0f, kFast);
    approach(wingedNear_, p.kind == AmbientKind::City ? (p.winged > 0.0f ? 1.0f : 0.0f) : 0.0f, kFast);
    approach(hearth_, p.kind == AmbientKind::Fireplace ? p.hearth : 0.0f, kHearth);
    approach(embers_, p.kind == AmbientKind::Fireplace ? p.embers : 0.0f, kHearth);
    approach(sparks_, p.kind == AmbientKind::Fireplace ? p.sparks : 0.0f, kSparks);
    approach(water_, p.kind == AmbientKind::Fireplace ? p.water : 0.0f, kSparks);
    approach(wetness_, p.kind == AmbientKind::Fireplace ? p.wet : 0.0f, kRain);
    approach(air_, p.kind == AmbientKind::Fireplace ? p.air : 0.0f, kSparks);
    approach(volume_, p.volume, kVolume);

    // Gusts: slow swells plus a random drift, so they never repeat evenly.
    // In calm weather they are slow and relaxed; rain and storm quicken them.
    const double pace = 0.2 + 0.8 * rain_;
    gustPhaseA_ += kTwoPi * 0.09 * pace * dt;
    gustPhaseB_ += kTwoPi * 0.23 * pace * dt;
    approach(wander_, noise(rng_) * wanderScale, lowWander * static_cast<float>(pace));
    const float gust = std::clamp(
        0.45f + 0.20f * static_cast<float>(std::sin(gustPhaseA_)) +
            0.12f * static_cast<float>(std::sin(gustPhaseB_ + 1.3)) + 0.25f * wander_,
        0.0f, 1.0f);
    gust_ = gust;
    // The forest's own sounds (wind, rain, thunder, crickets) are made only while the forest is
    // audible: its presence below 0.001 is silence, as for the other scenes. What the other scenes
    // share with it (the gust, and every draw from the random generator) runs regardless, so that
    // the noise and the events of the other scenes are exactly what they were when this chain
    // always ran.
    const bool forestOn = mix_[static_cast<int>(AmbientKind::Forest)] > 1e-3f;
    // Soft wind in the trees is low-passed noise that swells with the gusts. A gust lifts the
    // pitch a little; in a storm the wind is deeper and stronger.
    // In calm weather the wind is a very soft, muffled hum and hiss: lower and quieter the calmer it is. A storm's
    // wind is as it was.
    const float calm = 1.0f - std::min(1.0f, rain_);
    float lowWind = 0, windGain = 0, humGain = 0;
    if (forestOn) {
      const float cutoffHz = (230.0f + 230.0f * gust) * (1.0f - 0.35f * rain_) * (1.0f - 0.45f * calm);
      lowWind = 1.0f - std::exp(-6.2831853f * cutoffHz / static_cast<float>(rate_));
      windGain = (0.45f + 0.4f * gust) * (1.0f + 2.0f * rain_) * 0.065f * (1.0f - 0.35f * calm);
      humGain = calm * (0.4f + 0.6f * gust) * 0.05f;
    }
    float crackParts[2], tearParts[2], rumbleParts[2], snapEnv;
    bool strikeLive;
    float snapAge, farAge;
    thunderLevels(crackParts, tearParts, rumbleParts, snapEnv, snapAge, farAge, strikeLive);
    // A storm on its way: a soft rolling rumble that grows as it nears, and far-off claps now
    // and then, well before the first strike.
    // The crack: lightning snaps with no run-up, as bright noise (the same for both ears, so it sits in the
    // middle) that is cut off within a few milliseconds and tears on in a few sharp sub-bursts.
    float snapNoise = 0;
    if (snapEnv > 1e-3f) {
      // Pink noise (as much power in every octave, as in the recording) from 200 Hz up, and a low-pass that sinks as the strike ages: the high end fades first.
      const float w = noise(rng_);
      snapPink_[0] = 0.99765f * snapPink_[0] + w * 0.0990460f;
      snapPink_[1] = 0.96300f * snapPink_[1] + w * 0.2965164f;
      snapPink_[2] = 0.57000f * snapPink_[2] + w * 1.0526913f;
      const float pink = snapPink_[0] + snapPink_[1] + snapPink_[2] + w * 0.1848f;
      snapLow_ += (pink - snapLow_) * lowSnap;
      const float cutoff = std::max(450.0f, 10000.0f * std::exp(-1.4f * std::max(0.0f, snapAge - 0.5f)));
      const float kTop = 1.0f - std::exp(-6.2831853f * cutoff / static_cast<float>(rate_));
      snapTop_[0] += (pink - snapLow_ - snapTop_[0]) * kTop;
      snapTop_[1] += (snapTop_[0] - snapTop_[1]) * kTop;
      snapNoise = snapTop_[1] * 0.65f;
    }
    // The far claps' crack is the same pink noise, darker (the high end is gone before it gets here) and
    // sinking faster.
    float farNoise = 0;
    if (crackParts[1] > 1e-3f) {
      const float w = noise(rng_);
      farPink_[0] = 0.99765f * farPink_[0] + w * 0.0990460f;
      farPink_[1] = 0.96300f * farPink_[1] + w * 0.2965164f;
      farPink_[2] = 0.57000f * farPink_[2] + w * 1.0526913f;
      const float pink = farPink_[0] + farPink_[1] + farPink_[2] + w * 0.1848f;
      farSnapLow_ += (pink - farSnapLow_) * lowSnap;
      const float cutoff = std::max(300.0f, 3500.0f * std::exp(-1.4f * std::max(0.0f, farAge - 0.3f)));
      const float kTop = 1.0f - std::exp(-6.2831853f * cutoff / static_cast<float>(rate_));
      farSnapTop_[0] += (pink - farSnapLow_ - farSnapTop_[0]) * kTop;
      farSnapTop_[1] += (farSnapTop_[0] - farSnapTop_[1]) * kTop;
      farNoise = farSnapTop_[1] * 0.65f;
    }
    approach(roll_, noise(rng_) * rollScale, lowRoll);
    if (storm_ > 0.04f && p.kind == AmbientKind::Forest) {
      rumbleParts[1] += storm_ * storm_ * 0.16f * std::clamp(0.55f + 0.45f * roll_, 0.1f, 1.0f);
      if (nextFarClap_ == 0) nextFarClap_ = t_ + rng_.range(2.0, 5.0);
      if (t_ >= nextFarClap_) {
        clap(0.0, 0.2 + 0.4 * storm_);
        nextFarClap_ = t_ + rng_.range(7.0, 16.0) * (1.4 - storm_);
        holdIfOnce(SoundId::ForestFarThunder, nextFarClap_);
      }
    } else {
      nextFarClap_ = 0;
    }
    const float crackEnv = crackParts[0] + crackParts[1] + tearParts[0] + tearParts[1], rumbleEnv = rumbleParts[0] + rumbleParts[1];
    // Crickets: three of them. A stereo pair hears them in both ears; in a room each is a voice at its own place.
    const bool room3d = layout_.channels() > 2;
    const float crickets[3] = {forestOn ? cricket(t_, 2.3, 34, 4200) : 0.0f, forestOn ? 0.8f * cricket(t_ + 0.4, 1.9, 29, 4650) : 0.0f,
                               forestOn ? 0.6f * cricket(t_ + 0.9, 2.9, 31, 3900) : 0.0f};
    const float chirps = !forestOn ? 0.0f : gate(SoundId::ForestCrickets) * night_ * 0.035f * (crickets[0] + crickets[1] + crickets[2]);

    // Nibbles at food: each one a little blip (the very first value seen is the starting point).
    if (!nibblesSynced_) { seenNibbles_ = p.nibbles; nibblesSynced_ = true; }
    if (p.nibbles != seenNibbles_) {
      if (p.nibbles > seenNibbles_ && p.kind == AmbientKind::Aquarium) {
        for (unsigned n = 0; n < std::min(p.nibbles - seenNibbles_, 4u); ++n) {
          // (the draws are made one after the other: the arguments of a call are evaluated in no fixed order)
          const double delay = rng_.range(0.0, 0.25);
          const float hz = static_cast<float>(rng_.range(900, 1500));
          const float gain = static_cast<float>(rng_.range(0.15, 0.22));
          bubble(SoundId::AquariumNibble, delay, hz, 0.05f, gain, nibbleFresh_ ? &nibbleAt_ : nullptr);  // at the fish's mouth
        }
        nibbleFresh_ = false;
      }
      seenNibbles_ = p.nibbles;
    }
    // Things the sandworm swallows and animals an avalanche buries (the first values seen are starting points).
    if (!crushesSynced_) { seenCrushes_ = p.crushes; crushesSynced_ = true; }
    if (p.crushes != seenCrushes_) {
      if (p.crushes > seenCrushes_ && p.kind == AmbientKind::Desert) {
        for (unsigned n = 0; n < std::min(p.crushes - seenCrushes_, 3u); ++n) {
          Crunch& c = *std::min_element(std::begin(crunches_), std::end(crunches_),
                                        [](const Crunch& a, const Crunch& b) { return a.start < b.start; });
          c.start = t_ + n * rng_.range(0.05, 0.2);
          c.gain = static_cast<float>(rng_.range(0.8, 1.0));
          Place& pl = place_[kCrunch0 + static_cast<int>(&c - crunches_)];  // the chewing is where the thing was crushed
          pl.src = crushAt_;
          pl.v.setTarget(layout_, forLayout(pl.src), true);
          pl.on = true;
          c.bites = rng_.rangeInt(4, 6);
          float at = static_cast<float>(rng_.range(0.0, 0.05));
          for (int b = 0; b < c.bites; ++b) {  // irregular chomps that ease off, a few tenths of a second apart
            c.bite[b] = at;
            c.force[b] = static_cast<float>(rng_.range(0.55, 1.0)) * (1.0f - 0.55f * b / c.bites);
            at += static_cast<float>(rng_.range(0.2, 0.4));
          }
        }
      }
      if (p.crushes > seenCrushes_ && p.kind == AmbientKind::Aquarium) {
        for (unsigned n = 0; n < std::min(p.crushes - seenCrushes_, 3u); ++n) {
          Gulp& g = *std::min_element(std::begin(gulps_), std::end(gulps_),
                                      [](const Gulp& a, const Gulp& b) { return a.start < b.start; });
          g.start = t_ + n * rng_.range(0.08, 0.3);
          g.pitch = static_cast<float>(rng_.range(0.85, 1.2));
          g.used = true;
          Place& pl = place_[kGulp];  // the gulp is at the kraken's mouth
          pl.src = crushAt_;
          pl.src.lfeSend = 0.3f;
          pl.v.setTarget(layout_, forLayout(pl.src), !pl.on);
          pl.on = true;
        }
      }
      seenCrushes_ = p.crushes;
    }
    if (!squealsSynced_) { seenSqueals_ = p.squeals; squealsSynced_ = true; }
    if (p.squeals != seenSqueals_) {
      if (p.squeals > seenSqueals_ && p.kind == AmbientKind::Mountains) {
        for (unsigned n = 0; n < std::min(p.squeals - seenSqueals_, 3u); ++n) {
          Squeal& s = *std::min_element(std::begin(squealVoices_), std::end(squealVoices_),
                                        [](const Squeal& a, const Squeal& b) { return a.start < b.start; });
          s.start = t_ + n * rng_.range(0.05, 0.25);
          s.pitch = static_cast<float>(rng_.range(0.8, 1.3));
          s.used = true;
          Place& pl = place_[kSqueal0 + static_cast<int>(&s - squealVoices_)];  // where the animal was buried
          pl.src = squealAt_;
          pl.v.setTarget(layout_, forLayout(pl.src), true);
        }
      }
      seenSqueals_ = p.squeals;
    }
    // Meteorite strikes and the alien's flash on the moon (first values seen are starting points).
    if (!impactsSynced_) { seenImpacts_ = p.impacts; impactsSynced_ = true; }
    if (p.impacts != seenImpacts_) {
      if (p.impacts > seenImpacts_ && p.kind == AmbientKind::Moon) {
        Impact& im = *std::min_element(std::begin(impacts_), std::end(impacts_),
                                       [](const Impact& a, const Impact& b) { return a.start < b.start; });
        im.start = t_ + rng_.range(0.0, 0.05);
        im.gain = 1.0f;
        for (int id : {kThud, kDebris}) {  // the thud and the debris come from where it struck
          place_[id].src = impactAt_;
          place_[id].v.setTarget(layout_, forLayout(place_[id].src), true);
          place_[id].on = true;
        }
      }
      seenImpacts_ = p.impacts;
    }
    // Rifle shots (the poachers' helicopter): each one cracks (the first value seen is the starting point).
    if (!shotsSynced_) { seenShots_ = p.shots; shotsSynced_ = true; }
    if (p.shots != seenShots_) {
      if (p.shots > seenShots_ && p.kind == AmbientKind::Desert) {
        Shot& s = *std::min_element(std::begin(shotVoices_), std::end(shotVoices_),
                                    [](const Shot& a, const Shot& b) { return a.start < b.start; });
        s.start = t_ + rng_.range(0.0, 0.06);
        s.pan = static_cast<float>(rng_.range(0.25, 0.75));
        Place& pl = place_[kShot0 + static_cast<int>(&s - shotVoices_)];  // from the muzzle (a headless caller without events: the random pan)
        pl.src = shotFresh_ ? shotAt_ : panSource(s.pan);
        shotFresh_ = false;
        pl.v.setTarget(layout_, forLayout(pl.src), true);
        pl.on = true;
      }
      seenShots_ = p.shots;
    }
    if ((driftTick_++ & 31u) == 0) updateDrift();
    std::fill(voiceOut_, voiceOut_ + chains_, 0.0f);
    std::fill(menaceBus_, menaceBus_ + chains_, 0.0f);
    bassExtra_ = 0;
    stepPlaces();
    float menaceOut[kMaxChannels];
    menaceSample(p, menaceOut);
    // A rifle shot is the lightning's crack and nothing of its roar: the tick and the burst of bright pink noise that opens a
    // strike, over in a few hundredths of a second, with no body and no tail, from where the shot was fired.
    float shotEnv[4] = {};
    float shotSum = 0;
    for (int shot = 0; shot < 4; ++shot) {
      const Shot& s = shotVoices_[shot];
      const double tau = t_ - s.start;
      if (tau > 0.3) place_[kShot0 + shot].on = false;
      if (tau < 0 || tau > 0.3) continue;
      const double tick = 0.9 * (1 - std::exp(-tau / 0.0002)) * std::exp(-tau / 0.003);
      const double burst = tau < 0.002 ? 0.0 : 0.55 * (1 - std::exp(-(tau - 0.002) / 0.002)) * std::exp(-(tau - 0.002) / 0.016);
      shotEnv[shot] = static_cast<float>(tick + burst);
      shotSum += shotEnv[shot];
    }
    if (shotSum > 1e-4f) {
      const float w = noise(rng_);
      shotPink_[0] = 0.99765f * shotPink_[0] + w * 0.0990460f;
      shotPink_[1] = 0.96300f * shotPink_[1] + w * 0.2965164f;
      shotPink_[2] = 0.57000f * shotPink_[2] + w * 1.0526913f;
      const float pink = shotPink_[0] + shotPink_[1] + shotPink_[2] + w * 0.1848f;
      shotLow_ += (pink - shotLow_) * lowSnap;
      const float crack = (pink - shotLow_) * 0.65f;
      for (int shot = 0; shot < 4; ++shot)
        if (shotEnv[shot] > 0 && place_[kShot0 + shot].on) place_[kShot0 + shot].v.add(gate(SoundId::DesertShot) * crack * shotEnv[shot] * 0.35f * stereoRef_, room_, layout_.channels());
    }
    flushRoom(menaceBus_, 1.0f);
    float aq[kMaxChannels], desert[kMaxChannels], moon[kMaxChannels], mountains[kMaxChannels], city[kMaxChannels], fire[kMaxChannels];
    std::fill(aq, aq + chains_, 0.0f);
    std::fill(desert, desert + chains_, 0.0f);
    std::fill(moon, moon + chains_, 0.0f);
    std::fill(mountains, mountains + chains_, 0.0f);
    std::fill(city, city + chains_, 0.0f);
    std::fill(fire, fire + chains_, 0.0f);
    if (mix_[static_cast<int>(AmbientKind::Aquarium)] > 1e-3f) aquariumSample(p, aq);
    if (mix_[static_cast<int>(AmbientKind::Desert)] > 1e-3f) desertSample(p, desert);
    if (mix_[static_cast<int>(AmbientKind::Moon)] > 1e-3f) moonSample(p, moon);
    if (mix_[static_cast<int>(AmbientKind::Mountains)] > 1e-3f) mountainSample(p, mountains);
    if (mix_[static_cast<int>(AmbientKind::City)] > 1e-3f) citySample(p, city);
    if (mix_[static_cast<int>(AmbientKind::Fireplace)] > 1e-3f) fireplaceSample(p, fire);

    // The forest's voices: the lightning's snap (a single sound, which is the same in both ears of a stereo
    // pair) from where it struck, and the crickets, each at its own place in a room.
    if (forestOn) {
      const int nch = layout_.channels();
      if (!strikeLive && snapEnv < 1e-3f) place_[kThunder].on = false;
      const bool farLive = crackParts[1] > 1e-4f || rumbleParts[1] > 1e-4f;
      if (farLive && !place_[kCloud].on) {  // the far storm takes its place the first time it is heard
        place_[kCloud].src = stormAt_;
        place_[kCloud].v.setTarget(layout_, forLayout(place_[kCloud].src), true);
        place_[kCloud].on = true;
      } else if (!farLive) {
        place_[kCloud].on = false;
      }
      if (snapEnv > 1e-3f && place_[kThunder].on) place_[kThunder].v.add(gate(SoundId::ForestStrike) * snapNoise * snapEnv * 0.9f * stereoRef_, room_, nch);
      const bool singing = room3d && night_ > 1e-3f;
      for (int cricket = 0; cricket < 3; ++cricket) {
        Place& pl = place_[kCricket0 + cricket];
        if (pl.on != singing) {
          pl.on = singing;
          if (singing) pl.v.setTarget(layout_, forLayout(pl.src), true);
        }
        if (singing) pl.v.add(gate(SoundId::ForestCrickets) * night_ * 0.035f * crickets[cricket] * stereoRef_, room_, nch);
      }
      flushRoom(voiceOut_, mix_[static_cast<int>(AmbientKind::Forest)]);
    }

    const int kind = static_cast<int>(p.kind);
    float chain[kMaxChannels];  // what each bed chain plays; chains 0 and 1 are the stereo pair
    float bassIn = 0;
    for (int ch = 0; ch < chains_; ++ch) {
      float forest = 0;
      Rng& r = chainRng(ch);
      if (forestOn && live(AmbientKind::Forest, ch)) {
        // Wind: noise through two low-pass stages (no hiss, no crackle).
        const float wn = noise(r) * noiseScale_;
        windLow_[ch][0] += (wn - windLow_[ch][0]) * lowWind;
        windLow_[ch][1] += (windLow_[ch][0] - windLow_[ch][1]) * lowWind;
        windHum_[ch][0] += humF * windHum_[ch][1];  // a resonator on the same noise: a faint hum in the low end
        windHum_[ch][1] += humF * (wn - windHum_[ch][0] - 0.2f * windHum_[ch][1]);
        const float wind = gate(SoundId::ForestWind) * (windLow_[ch][1] * 9.0f * windGain + windHum_[ch][1] * humGain);

        // Rain on leaves: a soft, low-passed body, a patter of single drops (the peaks of the noise, cubed) and
        // only a trace of the hiss above.
        const float n = noise(r) * noiseScale_;
        rainLow_[ch] += (n - rainLow_[ch]) * lowRain;
        rainMid_[ch][0] += (n - rainMid_[ch][0]) * lowRainBody;
        rainMid_[ch][1] += (rainMid_[ch][0] - rainMid_[ch][1]) * lowRainBody;
        rainPatter_[ch][0] += (n * n * n * 3.0f - rainPatter_[ch][0]) * lowRainPatter;
        rainPatter_[ch][1] += (rainPatter_[ch][0] - rainPatter_[ch][1]) * lowRainPatter;
        const float rain = gate(SoundId::ForestRain) * (rainMid_[ch][1] * 0.28f + rainPatter_[ch][1] * 0.25f + (n - rainLow_[ch]) * 0.003f) * rain_ * rainShape_[ch];

        // Thunder: a brief crack of mid-high noise, then deep rumbling noise.
        float thunder = 0;
        if (crackEnv > 1e-4f || rumbleEnv > 1e-4f) {
          const float tn = noise(r) * noiseScale_;
          crackLow_[ch] += (tn - crackLow_[ch]) * lowCrack;
          tearLow_[ch] += (tn - tearLow_[ch]) * lowTear;
          rumbleLow_[ch][0] += (tn - rumbleLow_[ch][0]) * lowRumble;
          rumbleLow_[ch][1] += (rumbleLow_[ch][0] - rumbleLow_[ch][1]) * lowRumble;
          // A strike's crack is heard where it struck and the far claps where the storm is; the strikes' rumble
          // rolls all round (it is a bed).
          const float wStorm = weight(kCloud, ch);
          const float strikeRumble = gate(SoundId::ForestStrikeRumble) * rumbleParts[0] * 0.45f;  // (it sits under the strike's roar)
          // The crackle between the crack and the rumble: noise from about 400 Hz to 4 kHz that is bright first and sparse
          // later. A strike's is heard where it struck (it is the start of the strike's rumble), a far clap's is softer
          // and where the storm is.
          const float crackle = (crackLow_[ch] - tearLow_[ch]) * (gate(SoundId::ForestStrikeRumble) * weight(kThunder, ch) * tearParts[0] * 0.5f + 0.35f * gate(SoundId::ForestFarThunder) * wStorm * tearParts[1]) * 1.6f;
          thunder += crackLow_[ch] * gate(SoundId::ForestStrike) * weight(kThunder, ch) * crackParts[0] * 0.85f +
                     farNoise * gate(SoundId::ForestFarThunder) * wStorm * crackParts[1] * 0.5f +
                     rumbleLow_[ch][1] * (strikeRumble + gate(SoundId::ForestFarThunder) * wStorm * rumbleParts[1] * 0.4f) * 17.0f + crackle;
        }
        forest = wind + rain + thunder + (ch < 2 && !room3d ? chirps * (ch ? 0.9f : 1.0f) : 0.0f);  // (in a room the crickets are placed)
      } else if (ch < 2) {
        // Silent, but the generator advances as if the chain had run: one draw each for the wind
        // and the rain, and one for the thunder's noise while a clap is still ringing.
        noise(rng_);
        noise(rng_);
        if (crackEnv > 1e-4f || rumbleEnv > 1e-4f) noise(rng_);
      }

      // Every scene's level in this chain: its presence times the chain's own level (1 for the stereo pair).
      const float sample = menaceOut[ch] * trim_[kind][ch] + menaceBus_[ch] +
                           forest * (mix_[static_cast<int>(AmbientKind::Forest)] * bedGain_[static_cast<int>(AmbientKind::Forest)][ch]) +
                           aq[ch] * (mix_[static_cast<int>(AmbientKind::Aquarium)] * bedGain_[static_cast<int>(AmbientKind::Aquarium)][ch]) +
                           desert[ch] * (mix_[static_cast<int>(AmbientKind::Desert)] * bedGain_[static_cast<int>(AmbientKind::Desert)][ch]) +
                           moon[ch] * (mix_[static_cast<int>(AmbientKind::Moon)] * bedGain_[static_cast<int>(AmbientKind::Moon)][ch]) +
                           mountains[ch] * (mix_[static_cast<int>(AmbientKind::Mountains)] * bedGain_[static_cast<int>(AmbientKind::Mountains)][ch]) +
                           city[ch] * (mix_[static_cast<int>(AmbientKind::City)] * bedGain_[static_cast<int>(AmbientKind::City)][ch]) +
                           fire[ch] * (mix_[static_cast<int>(AmbientKind::Fireplace)] * bedGain_[static_cast<int>(AmbientKind::Fireplace)][ch]) +
                           voiceOut_[ch];  // (the placed sounds of the scenes are scaled by their scene's presence already)
      chain[ch] = softClip(sample) * volume_ * 0.8f;
      bassIn += chain[ch];
    }
    // The bass channel plays what is low in all the chains together: their sum, scaled to the level
    // of one chain (they are independent), through two low-pass stages.
    if (layout_.lfeIndex() >= 0) {
      bassIn = bassIn * bassNorm + bassExtra_;  // plus the bass sends of the placed sounds
      bassLow_[0] += (bassIn - bassLow_[0]) * bassK_;
      bassLow_[1] += (bassLow_[0] - bassLow_[1]) * bassK_;
    }
    float* frame = out + static_cast<size_t>(i) * channels;
    for (int c = 0; c < channels; ++c) {
      routeGain_[c] += (routeTarget_[c] - routeGain_[c]) * kRoute;
      const int f = feed_[c];
      const float x = f == kSilent ? 0.0f : f == kBoth ? 0.5f * (chain[0] + chain[1]) : f == kBass ? std::clamp(bassLow_[1], -1.0f, 1.0f) : chain[f];
      frame[c] = x * routeGain_[c];
    }
  }
  pendingCount_ = 0;  // the events of this block have been heard (by the sounds that use them, in phase 6)
}

}  // namespace dio
