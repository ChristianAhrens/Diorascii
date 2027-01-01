/// @file core/ambience_kind.h
/// @brief What a scene sounds like (shared by the synth and the sound catalogue).

#pragma once

namespace dio {

/// What a scene sounds like.
enum class AmbientKind { Silent, Forest, Aquarium, Desert, Moon, Mountains, City, Fireplace };
/// Number of AmbientKind values.
inline constexpr int kAmbientKinds = 8;

}  // namespace dio
