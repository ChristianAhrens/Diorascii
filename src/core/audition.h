/// @file core/audition.h
/// @brief Sets a synth up to play a chosen set of its sounds once, for sound-design tuning.

#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ambience.h"

namespace dio {

/// What to play.
struct AuditionRequest {
  std::vector<SoundId> sounds;  ///< the composition; all of one scene
  float level = 1.0f;           ///< strength of the level-driven sounds (and of the rain), above 0 up to 1
  float x = 0.0f;               ///< stage position of the sounds that follow the world (see Emitter::x)
  float y = 0.5f;               ///< their height (see Emitter::y)
  bool night = false;           ///< play at night (some sounds ask for it anyway)
  bool storm = false;           ///< play in rain, snowstorm or sandstorm (some sounds ask for it anyway)
  bool fadeIn = false;          ///< no warm-up: the sounds swell in as they do in the app
  double seconds = 0;           ///< how long to play; 0 takes the longest default of the selection
  double warmUpSeconds = 60;    ///< how long the synth runs unheard first, so that every level has arrived
};

/// Splits a comma-separated list of sound names. Returns false and says why in `error` on an empty
/// list or an unknown name, and leaves `out` empty then.
bool parseSoundList(std::string_view list, std::vector<SoundId>& out, std::string& error);

/// A checked request: the parameters to play it with, and the preparation of the synth.
///
/// Use: make() it, prepare() a synth that has its final layout and has not rendered yet, then render
/// with params() for seconds().
class Audition {
 public:
  /// Checks a request. Returns nothing and says why in `error` if the sounds are not of one scene,
  /// need conditions that exclude each other, or a number is out of range.
  static std::optional<Audition> make(const AuditionRequest& request, std::string& error);

  /// What the synth is to be rendered with after prepare(). The counters of the selected one-off
  /// sounds are already one step up, which starts them in the first render call.
  const AmbientParams& params() const { return params_; }
  /// How long to play.
  double seconds() const { return seconds_; }
  /// Silences all other sounds, runs the warm-up (or, fading in, a single frame), hands the synth the
  /// places of the one-off sounds and starts the sounds that otherwise wait for a random timer.
  /// With fadeIn a sound that needs its level to arrive first (whale, bellow, roars, far thunder) starts
  /// as late as it does in the app.
  void prepare(Ambience& synth) const;

 private:
  Audition() = default;

  AuditionRequest request_;       ///< what was asked for
  AmbientParams params_;          ///< the parameters with the counters stepped up
  AmbientParams before_;          ///< the same with the counters at zero, for the warm-up
  std::vector<SoundEvent> events_;  ///< where the one-off sounds happen
  double seconds_ = 0;            ///< how long to play
};

}  // namespace dio
