/// @file core/input.h
/// @brief Abstract input actions every frontend translates its devices into.

#pragma once

namespace dio {

/// Frontends translate platform input (keyboard, Siri Remote, gamepad...) into
/// these abstract actions; the core never sees raw key codes.
enum class Action {
  /// No input.
  None,
  /// Leave the program.
  Quit,
  /// Toggle pausing the simulation.
  Pause,
  Interact,  ///< the scene's primary action: feed the fish, strike the moon, ...
  /// Toggle the info line.
  Info,
  /// Rebuild the scene from a new seed.
  Redraw,
  /// Move up (menu selection).
  Up,
  /// Move down (menu selection).
  Down,
  /// Move left (menu value, or previous scene).
  Left,
  /// Move right (menu value, or next scene).
  Right,
  /// Confirm (opens the menu, activates an entry).
  Select,
  /// Cancel (opens the menu, or closes it).
  Back,
  Menu,   ///< open / close the menu
  Style,  ///< cycle full -> terminal -> mono colors
  Time,   ///< cycle the time of day: cycle -> dawn -> day -> dusk -> night -> real time
  Rare,   ///< summon the scene's first, common catastrophe right now (always that one, see RarePick::Common)
  RareOther,  ///< summon the scene's second, less likely catastrophe right now
  Audio,  ///< toggle the ambient sound
  Mode,   ///< switch the overarching mode: user (everything by hand) <-> cycle (the scenes run themselves)
};

}  // namespace dio
