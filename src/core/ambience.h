/// @file core/ambience.h
/// @brief Procedurally synthesized ambient sound for a scene.

#pragma once
#include <cstdint>

#include "core/ambience_kind.h"
#include "core/layout.h"
#include "core/rng.h"
#include "core/spatializer.h"
#include "core/sounds.h"
#include "core/soundstage.h"

namespace dio {

class World;

/// What the sound should reflect right now. All levels run from 0 to 1.
/// The audio backends hand the whole struct to the audio thread as one copy (core/seqlock.h), so a
/// new field needs no change in them. It must stay trivially copyable (plain numbers and enums only).
struct AmbientParams {
  AmbientKind kind = AmbientKind::Silent;
  float night = 0;   ///< how dark it is
  float rain = 0;    ///< how hard it rains (or a sandstorm blows)
  float volume = 1;  ///< master volume; 0 mutes
  /// Counts lightning flashes (World::flashCount()). Every increase makes thunder roll in
  /// a moment later, as sound travels slower than light.
  unsigned flashes = 0;
  /// How near a thundercloud is, from 0 to 1 (World::stormProximity()): distant rumbling and
  /// far-off claps start as it moves in, before the first strike.
  float storm = 0;
  /// Counts fish nibbling at food (World::foodEatenCount()); each increase is a small blip.
  unsigned nibbles = 0;
  /// How near a whale is, from 0 to 1 (World::nearness("whale")): it sings as it passes.
  float whale = 0;
  /// How near a tornado is, from 0 to 1 (World::nearness("tornado")).
  float tornado = 0;
  /// Counts meteorite strikes (World::impactCount()); each one thuds through the ground.
  unsigned impacts = 0;
  /// How loud an avalanche is, from 0 to 1 (World::avalancheLevel()): it cracks, rumbles and roars.
  float avalanche = 0;
  /// How near a sandworm is, from 0 to 1 (World::nearness("sandworm")): it bellows as it crosses.
  float worm = 0;
  /// Counts things crushed by the sandworm or the kraken (World::crushCount()); in the desert each
  /// one is chewed, in the aquarium it is gulped down.
  unsigned crushes = 0;
  /// How near a siren is, from 0 to 1 (World::nearness("siren"): the ambulance, the fire engine).
  float siren = 0;
  /// How near a fire engine with its siren on is, from 0 to 1 (World::nearness("wail")): a slow, wailing
  /// siren, unlike the ambulance's quick two-tone one.
  float wail = 0;
  /// How near a train is, from 0 to 1 (World::nearness("train")): it rumbles, clatters and sounds its horn.
  float train = 0;
  /// How fast that train is rolling, from 0 (standing at the station) to 1 (cruising speed): the
  /// rumble and the clatter of the wheels follow it and stop when the train does (World::trainSound()).
  float trainMotion = 1;
  /// How hard that train is braking, from 0 to 1: its brakes squeal as it rolls into the station.
  float trainBrake = 0;
  /// The hiss of the compressed air that the train lets out as it comes to a stop, from 0 to 1.
  float trainHiss = 0;
  /// How near a plane is, from 0 to 1 (World::nearness("plane")): a faint, distant jet.
  float plane = 0;
  /// How fiercely a building burns, from 0 to 1 (World::fireLevel()): it crackles and roars.
  float fire = 0;
  /// Counts animals buried by an avalanche (World::squealCount()); each one is a muffled squeal.
  unsigned squeals = 0;
  /// How strong the scene's second catastrophe is, from 0 to 1 (the largest of World::toxinLevel(),
  /// floodLevel(), rotorLevel(), yetiLevel(), titanLevel() and asteroidLevel(); only the current scene's is not
  /// zero): the leaking submarine's hissing gas, the flood's rush, the poachers' helicopter, the
  /// yeti's roars and stamping, the monsters' roars and stamping, the rumble of the big meteor coming down.
  float menace = 0;
  /// How strong the monsters' streams of fire are, from 0 to 1 (World::flameLevel()): a roaring whoosh.
  float flames = 0;
  /// How near the winged monster is, from 0 to 1 (World::nearness("winged_titan")): only while it is
  /// alive does its shrill screech sound.
  float winged = 0;
  /// Counts the poachers' rifle shots (World::shotCount()); each one cracks.
  unsigned shots = 0;
  /// How strongly the fire burns, from 0 to 1 (Fireplace::flame(), lifted by the leap after a collapse): the roar,
  /// the hiss and the crackling of the flames. 0 by night and right after the water.
  float hearth = 0;
  /// How brightly the embers glow, from 0 to 1 (Fireplace::glow()): their soft breath and ticking.
  float embers = 0;
  /// The shower of sparks after a collapse, from 1 as the broken half lands to 0 (Fireplace::collapseLevel()): the crackling races.
  float sparks = 0;
  /// How hard the splash of water hits the fire, from 0 to 1 (Fireplace::hiss()).
  float water = 0;
  /// How soaked the fire is, from 0 (undisturbed) to 1 (just put out) (Fireplace::wet()): steam and the sizzle of the wet wood.
  float wet = 0;
  /// How hard air is blown into the embers, from 0 to 1 (Fireplace::air()): the puffs of the burning down's last act.
  float air = 0;
  /// Counts cracks of the wood (Fireplace::crackCount()): ambientFor passes every third one, each is heard as a small break of a twig.
  unsigned pops = 0;
  /// Counts collapses (Fireplace::collapseCount()): a log breaks, with a few snaps and a shower of ticks.
  unsigned collapses = 0;
  /// Counts broken halves that have landed (Fireplace::landCount()): a heavy thump and the rattle of the logs.
  unsigned lands = 0;
  /// Where each continuous sound source stands (World::emitter): its level is the matching field above
  /// (`whale`, `tornado`, ...) and its x, y and depth place it on the stage. Indexed by EmitterKey. Not
  /// yet used by the synth (the scenes switch to it in phase 6 of the multichannel plan).
  Emitter emitters[kEmitterKeys];
};

/// Derives the sound parameters from the state of a world (volume stays at 1).
AmbientParams ambientFor(const World& world);

/// Generates ambient sound: wind, rain, thunder and crickets at night in the forest, the deep
/// hum, bubbles and passing whales of the aquarium, the dry wind, sandstorms and tornadoes of
/// the desert, the wind, stream and avalanches of the mountains. Pure
/// computation without I/O, deterministic per seed, so it is testable without a sound device.
/// Parameter changes are smoothed, so switching scenes or muting never clicks.
class Ambience {
 public:
  /// @param sampleRate output rate in Hz
  /// @param seed seeds the noise
  /// @param layout the speakers to render for (stereo by default)
  explicit Ambience(int sampleRate, uint64_t seed = 1, const Layout& layout = Layout());
  /// Writes `frames` frames of interleaved float samples, `layout().channels()` per frame, each
  /// within -1 to 1. The continuous sounds (the bed) play in every full-range speaker with
  /// independent noise per speaker; the discrete voices are still a stereo pair (until phases 5 and
  /// 6 of the multichannel plan place them) that plays on the layout's front left and right speakers
  /// (`Layout::stereoPair`); the LFE channel plays the low end of the beds. With the stereo layout,
  /// and on the front pair of any layout, the output is exactly what the synth has always produced.
  void render(const AmbientParams& p, float* out, int frames);
  /// Changes the layout between two render calls (a route change). Nothing in the synth is reset:
  /// channels that keep their role play on without a break, new ones fade in over about 20 ms.
  void setLayout(const Layout& layout);
  /// The layout the synth renders for.
  const Layout& layout() const { return layout_; }
  /// Lets one sound be heard or silences it (all are heard at first). A silenced sound is still
  /// computed and makes the same random draws, so the others do not change; only its contribution is
  /// dropped, before the soft clipper. Takes effect at once, without a fade: set it before rendering,
  /// not while a device plays.
  void setSoundOn(SoundId id, bool on) { gate_[static_cast<int>(id)] = on ? 1.0f : 0.0f; }
  /// setSoundOn() for every sound.
  void setAllSoundsOn(bool on);
  /// True if the sound is heard.
  bool soundOn(SoundId id) const { return gate(id) > 0; }
  /// Starts a sound that otherwise waits for the synth's own random timer (or for its level to arrive
  /// again), at the next render call, and drops what is left of its earlier occurrences. That occurrence
  /// is then the only one: the timer plans no further one (the bubbles are a stream and keep coming; the
  /// monster's roar and the screech share a timer, so with both triggered each is heard once). It starts only
  /// if its parameters let it (an eagle needs day, a whale a whale near). A sound that a counter of
  /// AmbientParams starts, and one that is always on, is not affected.
  void trigger(SoundId id);
  /// The output rate in Hz.
  int sampleRate() const { return rate_; }
  /// Hands the synth a one-off sound with its place (see SoundEvent). The events wait until the next
  /// render call; at most kMaxPendingEvents are kept (the newest), and they are dropped after that
  /// call. Not used by any sound yet (the scenes switch to it in phase 6 of the multichannel plan);
  /// the counters in AmbientParams still trigger them.
  void event(const SoundEvent& e);
  /// The events handed in since the last render call (for the sounds and for tests).
  int pendingEvents() const { return pendingCount_; }
  /// Where the `n` bubbles (1 to 3) of one rising cluster are in a room: `out[0..n-1]`, all drawn from `rng`. The
  /// cluster starts anywhere round the listener, behind included, and every bubble is higher than the one
  /// before. Public so that the placement can be tested without listening for bubbles.
  static void bubbleString(Rng& rng, int n, Source* out);
  /// The most events kept between two render calls.
  static constexpr int kMaxPendingEvents = 32;

 private:
  /// The factor of a sound's contribution: 1 or 0. It goes in as the leftmost factor of a product
  /// (or in a statement of its own), so that the compiler fuses multiplications and additions as it
  /// would without it and the output stays bit for bit the same.
  float gate(SoundId id) const { return gate_[static_cast<int>(id)]; }
  /// After a timer has planned the next occurrence of a sound: cancels it if the sound was triggered. The
  /// planning's random draw has been made by then, so the other sounds do not change.
  void holdIfOnce(SoundId id, double& next) const {
    if (once_[static_cast<int>(id)]) next = kNever;
  }
  /// Moves `v` towards `target`; `k` is the per-sample smoothing coefficient.
  static void approach(float& v, float target, float k) { v += (target - v) * k; }
  /// One-pole smoothing coefficient for a time constant in seconds.
  float coeff(float seconds) const;

  /// One clap of thunder: when it starts, how loud it is, how far its rumbling swells reach.
  struct Thunder {
    double start = 0, gain = 0;
    bool strike = false;  ///< lightning overhead: adds a sharp, crackling snap
    double swellAt[3] = {}, swellGain[3] = {};
    /// The crackle that leads the crack into the rumble: bright bursts that grow darker and sparser.
    double tearAt[5] = {}, tearGain[5] = {}, tearTau[5] = {};
  };
  /// Schedules a clap `delay` seconds from now with the given loudness (0 to 1).
  void clap(double delay, double gain, bool strike = false);
  /// A rising bubble blip, `delay` seconds from now. `f0` is its starting pitch in Hz. It is heard from `at`
  /// if given, else from a random place in front (the synth's old random pan). `sound` says which sound it is.
  void bubble(SoundId sound, double delay, float f0, float dur, float amp, const Source* at = nullptr);
  /// One sample of the aquarium's sound: `out[c]` for each bed chain `c` below `chains_` (the others stay as they were).
  void aquariumSample(const AmbientParams& p, float out[kMaxChannels]);
  /// One sample of the desert's sound, per bed chain as for the aquarium.
  void desertSample(const AmbientParams& p, float out[kMaxChannels]);
  /// One sample of the moon's sound, per bed chain as for the aquarium.
  void moonSample(const AmbientParams& p, float out[kMaxChannels]);
  /// One sample of the city's sound, per bed chain as for the aquarium.
  void citySample(const AmbientParams& p, float out[kMaxChannels]);
  /// One sample of the fireplace's sound, per bed chain as for the aquarium.
  void fireplaceSample(const AmbientParams& p, float out[kMaxChannels]);
  /// Aims the fireplace's placed sounds (the fire's hiss and steam, the splash of water) at their emitters.
  void aimFireplace(const AmbientParams& p);
  /// One short voice of the fire (a slot of `crackles_`), `delay` seconds from now: a burst of noise through a resonance at `hz` that
  /// dies away with time constant `tau`, `amp` loud, heard from `at` (or from where the fire is if null). `sound`
  /// says which sound it is (crackling, a pop, the splinter of a collapse or the rattle of a landing).
  void fireVoice(SoundId sound, double delay, float hz, float tau, float amp, const Source* at = nullptr);
  /// A piece of wood breaking, the loudest thing in a fire but made of the same stuff as its crackling: two or three quick
  /// broadband snaps (a knock, a body and a tick of each) 20 to 80 ms apart, the last one the loudest, and then a shower of
  /// ticks (the crackling, raced up for a third of a second). `strength` is 1 for a log and about 0.5 for a twig.
  void fireBreak(SoundId sound, double strength, const Source* at);
  /// One sample of the mountains' sound, per bed chain as for the aquarium.
  void mountainSample(const AmbientParams& p, float out[kMaxChannels]);
  /// One sample of the second catastrophe of the current scene, per bed chain (silent without one).
  void menaceSample(const AmbientParams& p, float out[kMaxChannels]);
  /// Thunder envelopes at the current time, summed over all claps: a sharp crack, the crackle after it that leads into the
  /// rumble, and the rumble, `[0]` of the lightning strikes and `[1]` of the far claps, and the strikes' snap with the age of the newest (seconds). `crack[1]` is the far claps' snap (the strike's crack, from a distance), `farAge` the age of the newest. `strikeLive`
  /// is true while a strike is pending or still ringing.
  void thunderLevels(float crack[2], float tear[2], float rumble[2], float& snap, float& snapAge, float& farAge, bool& strikeLive) const;

  /// Chooses which bed chain each output channel plays, derives the per-chain levels of every
  /// scene, and glides to the new choice.
  void route();
  /// Recomputes the slowly drifting level of every bed chain of every scene (called every few samples).
  void updateDrift();
  /// How many voices the fire has at once (crackles, snaps of a break, rattle): a new one takes a free slot, or else the oldest.
  static constexpr int kFireVoices = 20;
  /// Where the placed sounds are (see Place): the ids of the sources of the city.
  enum PlaceId : int {
    kEngine0 = 0,                 ///< the four passing cars (kEngine0 + slot)
    kHorn = 4,                    ///< a car horn
    kSiren, kWail, kTrain,        ///< the ambulance, the fire engine, the train
    kPlane, kFire, kFlames,       ///< the jet, the burning building, the streams of fire
    kTitan, kWinged,              ///< the monsters' bodies and the winged one's screech
    kEagle, kPecker,              ///< the eagle's cry and the woodpecker's knocks
    kWhistle,                     ///< the icy wind's whistle, which drifts round the room
    kSlide,                       ///< the avalanche
    kBeast,                       ///< the yeti
    kSqueal0,                     ///< the three buried animals' squeals (kSqueal0 + slot)
    kTornado = kSqueal0 + 3,      ///< the tornado's roar
    kWorm,                        ///< the sandworm's growl and bellow
    kChopper,                     ///< the helicopter's rotor and whine
    kCrunch0,                     ///< the four chewing slots of the sandworm (kCrunch0 + slot)
    kShot0 = kCrunch0 + 4,        ///< the four rifle shots (kShot0 + slot)
    kWhale = kShot0 + 4,          ///< the whale's song
    kGrowl,                       ///< the growl of the kraken
    kGulp,                        ///< the kraken's gulps
    kSub,                         ///< the submarine's hiss
    kBubble0,                     ///< the ten bubble blips (kBubble0 + slot)
    kThunder = kBubble0 + 10,     ///< the strike's crack and snap
    kCloud,                       ///< the far claps and the rumble of the storm on its way (at the thundercloud)
    kFlood,                       ///< the rush of the flood
    kCricket0,                    ///< the forest's three crickets (kCricket0 + i), in a room
    kDesertCricket0 = kCricket0 + 3,  ///< the desert's two crickets, in a room
    kThud = kDesertCricket0 + 2,  ///< a meteorite's thud
    kDebris,                      ///< the debris that patters down round it
    kZap,                         ///< the alien's warble
    kMeteor,                      ///< the big meteor's rumble as it falls
    kHearth,                      ///< the fire: the hiss of the flames, steam and sizzle (a diffuse source)
    kStream,                      ///< the splash of water where it hits the logs
    kLand,                        ///< the thump of the broken half landing
    kLogThump,                    ///< a log settling in the fire
    kCrackle0,                    ///< the voices of the crackling (kCrackle0 + slot), which are also the pops, the breaks and the rattle
    kPlaceCount = kCrackle0 + kFireVoices
  };
  /// A sound source placed in the room: its place (a direction, spread and bass send), the smoothed
  /// gains towards every speaker, and whether it is sounding.
  struct Place {
    SpatialVoice v;      ///< the gains and the bass send
    Source src;          ///< where it should be
    bool on = false;     ///< sounding: the gains are stepped every sample and the sound is added
  };
  /// Points a place at a direction and marks it as sounding (a place that was silent starts in
  /// position instead of gliding in).
  void aim(int id, const Source& src);
  /// `src` as it is used in the current layout: a layout without a bass channel gets no bass send, because
  /// the full-range speakers already play the whole sound (the spatializer's fold-in would double its bass).
  Source forLayout(Source src) const {
    if (layout_.lfeIndex() < 0) src.lfeSend = 0;
    return src;
  }
  /// Steps the gains of every sounding place by one sample.
  void stepPlaces();
  /// The weight of place `id` in bed chain `chain`: its gain towards the chain's speaker, scaled so
  /// that a source straight ahead in stereo is 1, the level the synth has always had for mono sounds
  /// (the sum of the squares of the weights over all chains is 2 in any layout). 0 if it is off.
  float weight(int id, int chain) const;
  /// Adds the sounds placed into `room_`, times `scale`, to the chain bus `bus` and their bass send, times
  /// `scale`, to `bassExtra_`; then clears the room.
  void flushRoom(float bus[kMaxChannels], float scale);
  /// The direction of a stage position: the screen edges are +-45 degrees, +-1.5 is 110 degrees, 0 to 1 high is 0 to 60 degrees up.
  static Source stageSource(float x, float y, float spread, float lfeSend);
  /// Aims the city's places at the emitters of `p` (called once per render block).
  void aimCity(const AmbientParams& p);
  /// Aims the mountains' places (the avalanche, the yeti and the whistle) once per render block.
  void aimMountains(const AmbientParams& p);
  /// Aims the placed sounds of the desert (the tornado, the sandworm, the helicopter) at their emitters.
  void aimDesert(const AmbientParams& p);
  /// Aims the placed sounds of the forest (the storm's rumble and the flood) at their emitters.
  void aimForest(const AmbientParams& p);
  /// Aims the placed sounds of the moon (the alien's warble while it sounds, the big meteor) at their emitters.
  void aimMoon(const AmbientParams& p);
  /// Aims the placed sounds of the aquarium (the kraken's growl, the submarine, the whale while it sings) at their emitters.
  void aimAquarium(const AmbientParams& p);

  /// The random generator of bed chain `chain`: chains 0 and 1 (the stereo pair) draw from the shared
  /// generator, as the synth always has; the others have their own, so that the stereo sound and
  /// the timing of events are untouched by the layout.
  Rng& chainRng(int chain) { return chain < 2 ? rng_ : bedRng_[chain]; }
  /// True if bed chain `chain` is audible in the scene `kind` (its level there is not zero).
  bool live(AmbientKind kind, int chain) const { return (liveMask_[static_cast<int>(kind)] >> chain) & 1u; }

  /// Where an output channel gets its sound from: a bed chain (0 up to kMaxChannels - 1) or one of these.
  enum Feed : int8_t {
    kSilent = -1,  ///< nothing
    kBoth = -2,    ///< the mean of chains 0 and 1 (a layout with a single speaker)
    kBass = -3     ///< the low-frequency channel: the low-passed sum of all chains
  };

  Layout layout_;                               ///< the speakers to render for
  float gate_[kSoundCount];                     ///< 1 for a sound that is heard, 0 for a silenced one
  bool once_[kSoundCount] = {};                 ///< triggered: its timer plans nothing after the next occurrence
  int roarsLeft_ = -1;                          ///< roars the shared timer of the monsters may still start (-1: no limit)
  static constexpr double kNever = 1e300;       ///< a time no render reaches
  int8_t feed_[kMaxChannels];                   ///< what each output channel plays (a Feed or a chain index)
  int speakerOf_[kMaxChannels];                 ///< the output channel that each bed chain plays on (-1 if none)
  Place place_[kPlaceCount];                    ///< the placed sources
  float room_[kMaxChannels] = {};               ///< what the placed sounds add in this sample, by output channel
  float voiceOut_[kMaxChannels] = {};           ///< the placed sounds of the scenes in this sample, by chain (scaled by the scene's presence)
  float menaceBus_[kMaxChannels] = {};          ///< the placed sounds of the second catastrophe in this sample, by chain
  float bassExtra_ = 0;                         ///< the bass sends of the placed sounds in this sample
  Source squealAt_;                             ///< where the latest squeal event happened (the next squeal starts there)
  Source crushAt_;                              ///< where the latest crush event happened (the next chewing starts there)
  Source shotAt_;                               ///< where the latest shot event happened (the next shot starts there)
  float stereoRef_ = 1.41421356f;               ///< what a placed mono sound is scaled by to keep the level of the old dual-mono sound (1 for a single speaker)
  Source impactAt_;                             ///< where the latest meteorite struck (the next thud and its debris come from there)
  Source flashAt_;                              ///< where the latest lightning flash struck (the next strike's crack comes from there)
  Source stormAt_;                              ///< where the thundercloud is (the far claps come from there)
  float rainShape_[kMaxChannels];               ///< how much of the forest's rain each chain plays: the rain is overhead
  Source nibbleAt_;                             ///< where the latest nibble event happened (the next blip starts there)
  bool nibbleFresh_ = false;                    ///< a nibble event came in that no blip has used yet (else a blip rises at a random place)
  Rng fxRng_;                                   ///< the dice of the surround effects (where bubbles rise in a room): never the stereo sound's
  /// One speaker's own tiny bubble: the glints of the water around the listener (surround layouts only).
  struct Micro {
    float phase = 0, inc = 0;  ///< phase and phase step of its tone
    float env = 0, decay = 0;  ///< its level, and how fast it dies away
  };
  Micro micro_[kMaxChannels];                   ///< the tiny bubble of each chain
  Rng microRng_[kMaxChannels];                  ///< when each chain's next tiny bubble comes
  bool shotFresh_ = false;                      ///< a shot event came in that no shot has used yet (else a shot is placed by its random pan)
  SoundEvent pending_[kMaxPendingEvents];       ///< events handed in since the last render call
  int pendingCount_ = 0;                        ///< how many of them
  int chains_ = 2;                              ///< how many bed chains run: one per directional speaker, at least two
  Rng bedRng_[kMaxChannels];                    ///< generators of the chains from 2 up (0 and 1 use rng_)
  float trim_[kAmbientKinds][kMaxChannels];     ///< level of each chain in each scene (1 for the stereo pair)
  float bedGain_[kAmbientKinds][kMaxChannels];  ///< trim_ with the slow drift applied
  uint32_t liveMask_[kAmbientKinds] = {};       ///< bit c set: chain c is audible in the scene
  float driftDepth_[kAmbientKinds] = {};        ///< how far the chains of a scene drift in level (0 to 1)
  unsigned driftTick_ = 0;                      ///< counts samples, to update the drift every few
  float bassLow_[2] = {};                       ///< the two low-pass stages of the bass channel
  float bassK_ = 0;                             ///< their coefficient
  double padCos_[kMaxChannels] = {}, padSin_[kMaxChannels] = {};  ///< phase offset of each chain's moon pad, as cosine and sine
  float routeGain_[kMaxChannels] = {};          ///< smoothed gain of each output channel
  float routeTarget_[kMaxChannels] = {};        ///< gain each output channel glides to (1 or 0)
  int rate_;
  float noiseScale_;  ///< keeps the noise density per Hz the same at every sample rate
  Rng rng_;
  double t_ = 0;  ///< seconds rendered so far
  float mix_[kAmbientKinds] = {};  ///< how present each kind of scene is; they crossfade
  float rain_ = 0, night_ = 0, volume_ = 0;  ///< smoothed parameters
  float gust_ = 0;  ///< current gust strength, 0 to 1, shared by the wind-like sounds
  float windLow_[kMaxChannels][2] = {};  ///< two low-pass stages of the wind, per channel
  double gustPhaseA_ = 0, gustPhaseB_ = 0;  ///< phases of the two slow gust swells (they speed up with rain)
  float wander_ = 0;          ///< slow random drift that keeps gusts irregular
  float rainLow_[kMaxChannels] = {};
  float snapPink_[3] = {};                 ///< the three poles of the pink-noise filter of the strike's roar
  float shotPink_[3] = {};                 ///< the pink-noise filter of the rifle shots' crack
  float shotLow_ = 0;                      ///< its low-pass state that leaves the bright part
  float farPink_[3] = {};                  ///< the same pink-noise filter for the far claps' crack
  float farSnapLow_ = 0, farSnapTop_[2] = {};                ///< and its low-pass state
  float snapLow_ = 0, snapTop_[2] = {};                      ///< low-pass state that is taken off the snap's noise to leave its bright part
  float tearLow_[kMaxChannels] = {};       ///< low end that is taken off the crack's noise to leave the crackle, per channel
  float windHum_[kMaxChannels][2] = {};    ///< low-pass and band-pass state of the calm wind's soft hum, per channel
  float rainMid_[kMaxChannels][2] = {};    ///< two low-pass stages of the rain's body, per channel
  float rainPatter_[kMaxChannels][2] = {}; ///< two low-pass stages of the rain's patter, per channel
  float floodMid_[kMaxChannels][2] = {};   ///< two low-pass stages that give the flood's gurgling band, per channel
  float crackLow_[kMaxChannels] = {}, rumbleLow_[kMaxChannels][2] = {};  ///< thunder filter state, per channel
  Thunder thunder_[3];                              ///< claps under way or waiting (start 0 = free)
  float storm_ = 0, roll_ = 0;  ///< smoothed storm proximity; slow random roll of the distant rumble
  double nextFarClap_ = 0;      ///< when the next far-off clap comes (0 = none planned)
  unsigned seenFlashes_ = 0;
  bool flashesSynced_ = false;  ///< the first counter value seen is the starting point, not lightning

  /// A bubble blip under way or waiting (start 0 = free).
  struct Bubble {
    double start = 0;
    float f0 = 0, dur = 0.1f, amp = 0, pan = 0.5f;
    SoundId sound = SoundId::AquariumBubbles;  ///< bubbles, nibbles and the submarine's gas share the slots
  };
  Bubble bubbles_[10];
  float lowDeep_;                                   ///< filter coefficient of the worm's growl
  double nextBubble_ = 0;                           ///< when the next random bubble rises
  float deepLow_[kMaxChannels][2] = {};                        ///< the growl of the sandworm, per ear
  float whale_ = 0;                                 ///< smoothed whale proximity
  double nextSong_ = 0;                             ///< when the whale sings next (0 = not planned)
  /// A whale phrase: one or two units, each a long, almost pure moan (after a recording: harmonics 35 dB down, no vibrato) that swells slowly,
  /// glides between 135 and 215 Hz and fades faster than it swelled.
  struct Song {
    /// One unit of the phrase.
    struct Unit {
      double at = 0, len = 0;          ///< start within the phrase and length, in seconds
      float f[4] = {150, 150, 150, 150};  ///< pitch at the start, a third, two thirds and the end of the unit, in Hz
    };
    double start = 0, dur = 0;
    float pan = 0.5f;
    double phase = 0;
    int units = 0;
    Unit unit[2];
  } song_;
  float whaleLow_[2] = {};                          ///< two low-pass stages that put the song under water
  float lowWhale_;                                  ///< filter coefficient of the song
  unsigned seenNibbles_ = 0;
  bool nibblesSynced_ = false;

  double wormPhase_ = 0, wormTrem_ = 0, roarTrem_ = 0;  ///< phases of the worm's drone, of its tremble and of the bellow's tremble
  float desertLow_[kMaxChannels][2] = {};  ///< two low-pass stages of the desert wind's soft body, per ear
  float howl_[kMaxChannels][2] = {};       ///< low-pass and band-pass state of the desert wind's howl (a resonance), per ear
  float sandLow_[kMaxChannels][2] = {};    ///< band limits of the hiss of blown sand (low cut, high cut), per ear
  float tornadoLow_[kMaxChannels][2] = {}; ///< the roar of a tornado, per ear
  float tornado_ = 0;           ///< smoothed tornado proximity
  double tornadoPhase_ = 0;     ///< phase of the roar's rotation
  float lowSandCut_, lowSandTop_, lowTornado_;  ///< desert filter coefficients

  /// A meteorite strike heard through the ground: when it began and how hard it hit.
  struct Impact {
    double start = 0;
    float gain = 0;
  };
  Impact impacts_[3];
  double zapStart_ = 0;         ///< when the alien's warble began (0 = none yet)
  double zapPhase_ = 0;         ///< phase of the warble
  float moonLow_[kMaxChannels][2] = {};    ///< the dull rumble of an impact, per ear
  float debrisBand_[kMaxChannels] = {}, debrisLow_[kMaxChannels] = {};  ///< resonator that rings the pattering debris, per ear
  float lowMoon_;               ///< moon filter coefficient

  float mountLow_[kMaxChannels][2] = {};   ///< two low-pass stages of the thin mountain wind, per ear
  float iceLow_[kMaxChannels] = {};        ///< low end of the hiss of ice crystals, per ear
  float streamLow_[kMaxChannels][2] = {};  ///< band limits of the stream (high cut, low cut), per ear
  float slideLow_[kMaxChannels][2] = {};   ///< the deep rumble of an avalanche, per ear
  float slideMid_[kMaxChannels] = {};      ///< the roar and crackle of tumbling snow and rock, per ear
  float avalanche_ = 0;         ///< smoothed avalanche level
  double whistlePhase_ = 0;     ///< phase of the whistle of an icy wind
  float crackLowAv_[2] = {}, crackBandAv_[2] = {};  ///< resonator that the clicks of tumbling rock ring, per ear
  float breakEnv_ = 0;          ///< how hard the slab is still breaking up (crackling), 0 to 1
  bool slideBroke_ = false;     ///< the current avalanche has already broken loose
  float thumpEnv_ = 0, thumpFreq_ = 80;  ///< a tree or boulder knocked down: a dull thump
  double thumpPhase_ = 0;
  double nextCry_ = 0;          ///< when an eagle cries next (0 = not planned)
  double cryStart_ = -10;       ///< when the current eagle cry began
  float cryPan_ = 0.5f, cryPitch_ = 1;
  double cryPhase_ = 0;
  double nextPeck_ = 0;         ///< when a woodpecker drums next (0 = not planned)
  double peckStart_ = -10;      ///< when the current drumming began
  int peckKnocks_ = 0;          ///< how many knocks it has
  float peckPan_ = 0.5f, peckPitch_ = 1;
  float lowSlide_, lowSlideMid_, lowStreamTop_, lowStreamBottom_, lowIce_;  ///< mountain filter coefficients
  float wormNear_ = 0;                ///< smoothed sandworm proximity
  double nextRoar_ = 0;               ///< when the worm bellows next (0 = not planned)
  double roarStart_ = -10, roarDur_ = 2.4;  ///< when the current bellow began, and how long it lasts
  double roarPhase_ = 0;              ///< phase of the bellow's tone
  float roarLow_[2] = {};             ///< two low-pass stages that keep the bellow deep
  float lowRoar_;                     ///< filter coefficient of the bellow
  /// Chewing, as the worm swallows something: a series of soft, grinding bites. `bite` holds when
  /// each one starts (seconds after `start`) and how hard it is.
  struct Crunch {
    static constexpr int kBites = 9;
    double start = 0;
    float gain = 0;
    int bites = 0;
    float bite[kBites] = {}, force[kBites] = {};
  };
  Crunch crunches_[4];
  float crunchLow_[kMaxChannels][2] = {};  ///< two low-pass stages of the crunch, per chain
  float crunchTop_[kMaxChannels][3] = {};  ///< three low-pass stages that make the crunch (about 800 Hz), per chain
  float lowCrunch_, lowCrunchTop_;    ///< filter coefficients of the crunch
  /// The kraken's gulp: a tick of its jaws and four muffled glugs.
  struct Gulp {
    double start = 0;
    float pitch = 1;
    bool used = false;
  };
  Gulp gulps_[4];
  /// The voice of the kraken: a train of glottal pulses (every second one weaker when it is rough) through three resonances, which
  /// gives a lion's growl, only far lower.
  struct KrakenVoice {
    double phase = 0;                 ///< position within the current pulse, 0 to 1
    unsigned cycle = 0;               ///< number of pulses so far
    float res[3][2] = {};             ///< state of the three resonances (low-pass and band-pass)
    float low[2] = {};                ///< two low-pass stages of the output
    float gravel = 0;                 ///< low-passed noise that roughens the voice
  };
  /// One sample of `v` at the pulse rate `f0` Hz; `rough` (0 to 1) makes every second pulse weaker, `gravel` (0 to 1) mixes in noise.
  float krakenVoice(KrakenVoice& v, double f0, float rough, float gravel);
  KrakenVoice growlVoice_;            ///< the growl of the kraken
  float krakenRes_[3];                ///< resonance frequencies of the voice as filter coefficients
  float lowKraken_, lowGravel_;       ///< output and noise low-pass coefficients of the voice
  double growlStart_ = -10, growlDur_ = 0, nextGrowl_ = 0;  ///< the growl now under way and when the next one comes (0 = not planned)
  unsigned seenCrushes_ = 0;
  bool crushesSynced_ = false;
  /// A muffled squeal of an animal in an avalanche.
  struct Squeal {
    double start = 0, phase = 0;
    float pitch = 1;
    bool used = false;
  };
  Squeal squealVoices_[3];
  float squealLow_[3][2] = {};        ///< two low-pass stages that muffle each squeal
  float lowSqueal_;                   ///< filter coefficient of the squeal
  unsigned seenSqueals_ = 0;
  bool squealsSynced_ = false;
  /// A car passing by: a swell of engine noise that sinks in pitch, panned across.
  struct Pass {
    double start = 0, dur = 1, phase = 0;
    float pitch = 90, pan = 0.5f, gain = 0;
  };
  Pass passes_[4];
  double nextPass_ = 0;             ///< when the next car passes (0 = not planned)
  float carLow_[kMaxChannels][2] = {};         ///< traffic rumble, two low-pass stages per ear
  float carMid_[kMaxChannels][2] = {};         ///< the hiss of tyres: band limits per ear
  float engineLow_[4] = {};         ///< low-pass over each passing engine
  float lowCar_, lowCarMid_, lowCarTop_, lowEngine_;  ///< city filter coefficients
  /// A car horn: one or two honks.
  struct Honk {
    double start = 0, phaseA = 0, phaseB = 0;
    float pitch = 1, pan = 0.5f, gain = 0, long_ = 0;  ///< long_: 0 = short honks, 1 = one long blast
    int count = 1;
  };
  Honk honks_[3];
  double nextHonk_ = 0;             ///< when the next horn sounds (0 = not planned)
  float hornLow_ = 0;              ///< takes the edge off the horns
  float lowHorn_;                   ///< filter coefficient of the horns
  float sirenNear_ = 0, sirenFreq_ = 700;  ///< smoothed siren proximity, and the pitch it glides to
  double sirenPhase_ = 0;
  float wailNear_ = 0;              ///< smoothed proximity of the fire engine's wail
  double wailPhase_ = 0;            ///< phase of the wail's tone
  float trainNear_ = 0, planeNear_ = 0, fireNear_ = 0;  ///< smoothed proximity of train and plane, fire level
  double trainClock_ = 0;           ///< seconds into the current "klack-klack" of the wheels
  float trainMove_ = 1, trainBrake_ = 0, trainHiss_ = 0;  ///< smoothed motion, braking and air hiss of the train
  double trainSquealPhase_ = 0;     ///< phase of the brakes' squeal
  float trainHissLow_[kMaxChannels] = {};  ///< low-pass state that is taken off the noise to leave the hiss, per chain
  static constexpr double kKlackPeriod = 0.64;  ///< seconds from one "klack-klack" to the next
  double trainHornStart_ = -10, trainHornPhase_ = 0;  ///< the train's horn
  bool trainHorned_ = false;        ///< this train has sounded its horn already
  float trainLow_[kMaxChannels][2] = {}, trainBand_[kMaxChannels][2] = {};  ///< rumble and clatter filters, per chain
  float fireLow_[kMaxChannels][2] = {}, fireCrack_ = 0, planeLow_[kMaxChannels][2] = {};  ///< fire and jet filters
  float lowTrain_, lowTrainBand_, lowKlack_, lowFire_, lowJet_;  ///< their coefficients
  float menace_ = 0;                ///< smoothed strength of the second catastrophe
  float flames_ = 0, wingedNear_ = 0;  ///< smoothed strength of the fire streams, and proximity of the winged monster
  float flameLo_[kMaxChannels] = {}, flameHi_[kMaxChannels] = {};  ///< the two low-pass stages whose difference is the roar of fire, per ear
  float lowFlameTop_, lowFlameBottom_;       ///< their coefficients
  float flameRip_[kMaxChannels][2] = {};     ///< two low-pass stages that make the ripping of the fire (uneven, about 160 Hz), per ear
  float lowFlameRip_ = 0;                    ///< their coefficient
  float flameWander_ = 0;                    ///< slow, uneven swelling of the roar
  double menacePhase_[2] = {};      ///< phases of its tones (the roar, the whine)
  double menaceTrem_ = 0;           ///< phase of the roar's tremble
  double menaceMod_ = 0;            ///< phase of the screech's inharmonic modulator
  float screechJitter_ = 0;         ///< slow random wobble in the screech's pitch
  float screechTone_ = 0;           ///< low-pass state of the screech's tone
  float screechHiss_ = 0;           ///< low-pass state that leaves the bright part of the screech's breath
  float roarGrit_[2] = {};          ///< two low-pass stages that make the lizard's throat noise
  float roarGritCoef_ = 0;          ///< their coefficient (about 260 Hz)
  float menaceLow_[kMaxChannels][2] = {};      ///< low-pass stages of its noise, per ear
  float menaceHigh_[kMaxChannels] = {};        ///< what the hiss and the rush take away, per ear
  float hissLow_[kMaxChannels] = {};  ///< second low-pass stage of the submarine's hiss, per ear
  double rotorPhase_ = 0;           ///< phase of the propeller's blade rate
  float creakRes_[2] = {};          ///< state of the resonance that the hull's stick-slip clicks excite
  float machLow_ = 0;               ///< low-pass state that muffles the machinery
  float lowMachinery_;              ///< its filter coefficient (the ping is not muffled)
  /// What the submarine's machinery does now and then: a sonar ping with its echo, a hull creak, or a valve clank and a pump.
  struct Machine {
    double next = 0;                ///< when the next one comes (0 = not planned)
    int kind = 0;                   ///< 0 ping, 1 creak, 2 clank
    double at = -10, hz = 0, dur = 0;  ///< when it began, its pitch and length
    int sequence = 0;               ///< during an audition: which kind comes next (1 to 3), 0 when it is random
  } mach_;
  float lowHiss_, lowThump_;        ///< coefficients of the hiss and of the low stages
  float lowFloodMid_;               ///< coefficient of the flood's gurgling band (the corner is about 480 Hz)
  float lowChop_;                   ///< coefficient of the rotor's chop
  double nextMenaceRoar_ = 0;       ///< when the creature roars next (0 = not planned)
  double menaceRoarStart_ = -10, menaceRoarDur_ = 1.5;  ///< the current roar
  int menaceRoarVoice_ = 0;         ///< 0 the low growl, 1 the shrill cry
  /// A rifle shot: a crack with a thump.
  struct Shot {
    double start = -10;
    float pan = 0.5f;
  };
  Shot shotVoices_[4];
  unsigned seenShots_ = 0;
  bool shotsSynced_ = false;
  unsigned seenImpacts_ = 0;
  bool impactsSynced_ = false;
  /// One voice of the fire's crackling (see fireVoice()): a noise burst through a resonance.
  struct Crackle {
    double start = -10;   ///< when it starts (seconds; later than now while it waits)
    float amp = 0, tau = 0.03f, hz = 800;  ///< how loud, how fast it dies away, its pitch
    float low = 0, band = 0, top = 0;      ///< state of the resonance, and of the low-pass that takes the top off its output
    float coef = 0;                        ///< its frequency coefficient
    float norm = 1;                        ///< what evens out the loudness of the resonances (a narrow one passes less of the noise)
    bool live = false;                     ///< sounding or waiting
    SoundId sound = SoundId::FireplaceCrackle;  ///< which sound it belongs to
  };
  Crackle crackles_[kFireVoices];             ///< the voices (a new one takes a free slot, or else the oldest)
  double nextCrackle_ = 0;           ///< when the next crackle comes (0 = not planned)
  float hearth_ = 0, embers_ = 0, sparks_ = 0, water_ = 0, wetness_ = 0, air_ = 0;  ///< smoothed fire parameters
  float hearthLow_[kMaxChannels][2] = {};  ///< two low-pass stages of the flames' roar, per chain
  float fireHissLow_[kMaxChannels] = {}, fireHissTop_[kMaxChannels][2] = {};  ///< the low-pass stage (about 1.2 kHz) that is taken off the flames' hiss and the two (about 6 kHz) that round it off, per chain
  float waterLow_[kMaxChannels][2] = {};   ///< band limits of the splash of water, per chain
  float blowLow_[kMaxChannels][2] = {};    ///< band limits of the air blown into the embers, per chain
  float fizz_[kMaxChannels][2] = {};       ///< the sizzle of the wet wood: its grains (low-passed cubed noise) and the steam's low end, per chain
  float hearthWander_ = 0, hearthFlutter_ = 0, streamSplash_ = 0;  ///< slow unevenness of the roar, quick flutter of the hiss, and splashing of the water
  float lowHearth_ = 0, lowHissCut_ = 0, lowHissTop_ = 0, lowStream_ = 0, lowStreamCut_ = 0, lowBlow_ = 0, lowBlowCut_ = 0, lowFizz_ = 0, lowFizzCut_ = 0, lowCrackleTop_ = 0;  ///< fireplace filter coefficients
  /// A thump of the fire: a log settling, or the broken half landing.
  struct Thump {
    double start = -10;   ///< when it started
    float gain = 0, hz = 90;  ///< how loud it is and where its tone starts
  };
  Thump thumps_[2];                  ///< [0] a log settling, [1] the landing
  double nextThump_ = 0;             ///< when a log settles next (0 = not planned)
  double tickUntil_ = -10;           ///< until when the crackling is raced up by a break (seconds)
  float tickGain_ = 0;               ///< how hard: 1 for a log, about 0.5 for a twig
  Source popAt_, collapseAt_, landAt_;  ///< where the latest crack, break and landing happened
  bool popFresh_ = false, collapseFresh_ = false, landFresh_ = false;  ///< an event came in that no sound has used yet
  unsigned seenPops_ = 0, seenCollapses_ = 0, seenLands_ = 0;  ///< counters as the synth last saw them
  bool fireSynced_ = false;          ///< the first counter values seen are the starting point
};

}  // namespace dio
