/// @file core/fireplace.h
/// @brief The fireplace scene: a burning log fire in a brick firebox, simulated and drawn cell by cell.

#pragma once
#include <cstdint>
#include <vector>

#include "core/frame.h"
#include "core/rng.h"

namespace dio {

/// A fire in a brick fireplace that fills the whole screen. Unlike the other scenes it has no
/// sprites: the flames are a field of heat that rises, cools and is drawn as colored cells, and
/// the logs, the sparks, the smoke and the splash of water are small pieces of state beside it.
///
/// The fire follows the time of day: by day it burns in full, at night it is reduced to glowing
/// embers with a small flame now and then. The user can make part of the wood collapse (a shower
/// of sparks). There are two catastrophes: a splash of water over two thirds of the fire, which
/// nearly puts it out and leaves clouds of steam and smoke that thin out as the flames slowly grow
/// back; and the burning down, in which the logs break apart and leave only a few embers, after
/// which fresh logs are laid on and air is blown into the embers until the logs catch fire again.
///
/// It is headless and deterministic: it draws its randomness from its own `Rng`, reads no clock
/// and advances in fixed ticks, so equal seeds and equal steps give equal pictures.
class Fireplace {
 public:
  /// Builds the firebox and stacks the logs.
  /// @param width columns of the screen (at least 1)
  /// @param height rows of the screen (at least 1)
  /// @param seed seeds the log stack and every random flicker
  Fireplace(int width, int height, uint64_t seed);

  /// Advances the fire by `dt` seconds (internally in ticks of `kTick`).
  /// @param dt length of the step in seconds
  /// @param day how bright the day is, 0 at night to 1 at noon; the fire burns in full by day
  ///        and is reduced to embers at night
  void step(double dt, double day);

  /// Draws the fireplace into `out`, which must have the size the fireplace was built for.
  /// @param style Full draws the bricks, the glow and the flames as colored cells; the other
  ///        styles leave the terminal's own background and draw glyphs only
  void render(Frame& out, Style style) const;

  /// Makes part of the burning wood collapse: the upper log breaks and one half falls down, which
  /// throws up a shower of sparks and makes the fire flare up. One collapse runs at a time.
  /// @return true if a collapse started, false if one is under way or nothing is left to fall
  bool collapse();

  /// Throws a splash of water onto the flames: a curtain of water, two thirds as wide as the fire,
  /// that falls from the top of the screen. Does nothing while a splash or a burning down is under way.
  /// @param seconds how long the water keeps coming down (at least 1)
  void startPour(double seconds);

  /// True while the splash of water is falling (or its tail is still coming down).
  bool pouring() const { return splashOn_; }

  /// First column of the splash of water, and one past its last (meaningful once a splash has started).
  double splashX0() const { return splashX0_; }
  /// @copydoc splashX0
  double splashX1() const { return splashX1_; }
  /// Width of the bed of logs in columns: what the splash is two thirds of.
  double bedWidth() const { return bedR_ - bedL_; }

  /// Starts the burning down: the logs break apart one after another and burn away to a few embers;
  /// after a while fresh logs are laid on, air is blown into the embers and the logs catch fire again.
  /// @return false if the screen is too small or a splash, a collapse or a burning down is under way
  bool startCrumble();
  /// True from the start of the burning down until the fire burns in full again.
  bool crumbling() const { return phase_ != Phase::None; }
  /// How hard air is blown into the embers right now, 0 to 1.
  double air() const { return air_; }
  /// How much wood there is to burn, 0 (only embers) to 1 (a full stack): the flames are scaled by it.
  double fuel() const { return fuel_; }
  /// 0 when the fire is undisturbed, up to 1 right after the water: how far the fire is put out.
  /// It falls back to 0 while the flames grow back.
  double wet() const { return wet_; }
  /// Height of the flames as a share of what the time of day allows (0 out, 1 in full).
  double flame() const { return flame_; }
  /// How bright the embers and the light on the walls are, 0 to 1.
  double glow() const { return glow_; }
  /// Total smoke in the firebox, as the average density of its cells times 100 (for the sound).
  double smokeLevel() const { return smokeLevel_; }
  /// How hard the water hits the flames right now, 0 to 1 (the hiss of steam).
  double hiss() const { return hiss_; }
  /// 1 while a collapse is under way (falling or throwing sparks) and fading out after it.
  double collapseLevel() const { return burst_; }
  /// Number of collapses so far.
  unsigned collapseCount() const { return collapses_; }
  /// Number of cracks and pops of the wood so far (each throws a few sparks).
  unsigned popCount() const { return pops_; }
  /// The extra flare after a collapse, 0 to 1 (the flames leap by this much, and the sound's roar swells with it).
  double flare() const { return flare_; }
  /// Number of broken halves that have landed on the logs below so far.
  unsigned landCount() const { return lands_; }
  /// Where the latest crack or pop of the wood happened and where the latest broken piece broke, in cells (for the sound).
  double popX() const { return popX_; }
  /// @copydoc popX
  double popY() const { return popY_; }
  /// Where the latest broken half landed, in cells.
  double landX() const { return burstX_; }
  /// @copydoc landX
  double landY() const { return burstY_; }
  /// Column where the splash of water hits the logs (the middle of the splash), in cells (meaningful while the water falls).
  double streamX() const { return (splashX0_ + splashX1_) / 2.0; }
  /// Column of the middle of the bed of coals, in cells.
  double bedX() const { return (bedL_ + bedR_) / 2.0; }
  /// Number of cracks of the wood by itself so far (pops without the breaking and landing of a collapse: those are collapseCount() and landCount()).
  unsigned crackCount() const { return cracks_; }
  /// Number of logs in the stack, fallen halves included.
  size_t logCount() const { return logs_.size(); }
  /// Number of sparks in the air.
  size_t sparkCount() const { return sparks_.size(); }
  /// True when the screen is too small for a fireplace; it is then left empty.
  bool tiny() const { return tiny_; }
  /// Seconds the fire has burnt.
  double time() const { return time_; }

  /// Length of one simulation tick in seconds.
  static constexpr double kTick = 0.05;

 private:
  /// A log of the stack: a rounded block of bark with a cut face at each end.
  struct Log {
    double x = 0;    ///< left column
    double y = 0;    ///< top row
    int len = 10;    ///< length in columns
    int thick = 3;   ///< thickness in rows
    int seed = 0;    ///< decides its bark and where it glows
    double fall = 0; ///< rows it still has to fall (a piece that just broke off), drawn above its place
    double fallV = 0;///< speed of the fall in rows per second
    int burst = 0;   ///< sparks it throws up when it lands
    bool burning = false;  ///< it is burning away: it glows and gets shorter until it is gone
    double shrink = 0;     ///< how far it has burnt away towards losing its next column
    double rate = 3.0;     ///< columns per second it burns away at
    bool stub = false;     ///< a piece that stays as a glowing stump of three columns instead of burning away
  };
  /// The stages of the burning down.
  enum class Phase {
    None,     ///< not under way
    Crumble,  ///< the logs break apart one after another and burn away
    Embers,   ///< only a few embers glow
    Relay,    ///< fresh logs are laid on, one by one
    Blow,     ///< air is blown into the embers in puffs and the logs catch fire
    Regrow    ///< the flames grow to their full size
  };
  /// A glowing spark thrown up by the fire.
  struct Spark {
    float x = 0, y = 0;    ///< position in cells
    float vx = 0, vy = 0;  ///< velocity in cells per second (negative vy is up)
    float age = 0;         ///< seconds since it was thrown
    float life = 2;        ///< seconds it glows
    bool water = false;    ///< a drop of water splashing off the flames, not a spark
  };
  /// A small flame that flares up now and then on a bed of embers.
  struct Flicker {
    double x = 0;     ///< column
    double age = 0;   ///< seconds so far
    double dur = 1.5; ///< seconds it lasts
    double amp = 0.4; ///< heat it adds at its peak
  };

  /// Runs one tick of the simulation.
  void tick();
  /// Sets the row of heat that burns at the logs and in the bed.
  void feedFire();
  /// Moves the heat up, cooling it, and sways it.
  void riseHeat();
  /// Lets the smoke and the steam rise, spread and thin out, and adds what the water makes.
  void riseSmoke();
  /// Moves the sparks and throws new ones.
  void moveSparks();
  /// Moves a falling piece of wood and lets it land.
  void fallLogs();
  /// Lays a fresh log on top of the stack; it drops in from above.
  void layLog();
  /// Lets the smallest log start burning away if the stack has grown beyond seven logs.
  void retireSmallest();
  /// Works out the flame and glow the time of day and the water allow, and moves the fire to them.
  void settle();
  /// Lets the splash of water fall and work on the fire.
  void runPour();
  /// Moves the burning down on: breaks the logs, lays the new ones, blows the air, and sets the fuel.
  void runCrumble();
  /// Where the front (lowest row) of the water in column `x` is now, counted from the top of the screen.
  double splashFront(int x) const;
  /// Where the back (highest row) of the water in column `x` is now.
  double splashBack(int x) const;
  /// Sets the timers of the cracking wood and of the small flames of the embers.
  void crackle();
  /// Throws `n` sparks upwards from around a point.
  /// @param cx column
  /// @param cy row
  /// @param n number of sparks
  /// @param spread how far apart they start, in columns
  /// @param speed how fast the fastest goes up, in rows per second
  void throwSparks(double cx, double cy, int n, double spread, double speed);
  /// Lowest row (top of the support) a block of `thick` rows between two columns comes to rest at.
  /// @param x0 first column
  /// @param x1 last column
  /// @param skip index of a log to ignore (the one that falls), or -1
  /// @return the row a block standing there has for its top edge minus its thickness
  double supportTop(double x0, double x1, int skip) const;
  /// How strongly the fire feeds a column right now, 0 to 1; it moves with the time, so the flames
  /// part into tongues that come and go.
  /// @param x column
  /// @param shift moves the pattern, so that different sources do not flame in step
  double plume(int x, double shift) const;
  /// Heat of the field at a cell, 0 outside it.
  float heatAt(int x, int y) const;
  /// Index of a cell in the fields.
  size_t idx(int x, int y) const { return static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x); }

  /// Draws the wall, the hearth and the coals.
  void renderRoom(Frame& out, Style style) const;
  /// Draws the logs that the flames do not hide.
  /// @param covered set to 1 for every cell a log is drawn in, so that the flames can let the wood show
  void renderLogs(Frame& out, Style style, std::vector<uint8_t>& covered) const;
  /// Draws the flames; over the wood only the hottest of them show.
  /// @param covered the cells the logs are in, see renderLogs()
  void renderFlames(Frame& out, Style style, const std::vector<uint8_t>& covered) const;
  /// Draws the smoke and the steam over everything.
  void renderSmoke(Frame& out, Style style) const;
  /// Draws the sparks, the splash of water and the puffs of air.
  void renderAir(Frame& out, Style style) const;

  /// Size of the screen, row of the hearth's front edge, and the columns of the opening's sides.
  int w_ = 1, h_ = 1, floorY_ = 1, boxL_ = 0, boxR_ = 1;
  /// Columns between which the logs lie.
  int bedL_ = 0, bedR_ = 1;
  /// Too small for a fireplace.
  bool tiny_ = false;
  /// Its own random numbers.
  Rng rng_;
  /// Seconds the fire has burnt, and the part of a tick that has not run yet.
  double time_ = 0, acc_ = 0;
  /// The time of day as last given (0 night, 1 day), and the same smoothed, which is what counts.
  double dayIn_ = 1, day_ = 1;
  /// False until the first step, which puts the fire in the state the time of day asks for.
  bool primed_ = false;
  /// Flame height and glow as they are now (smoothed towards their targets), and how much of
  /// the fire the water has put out (1 = as far as it goes).
  double flame_ = 1, glow_ = 1, wet_ = 0;
  /// Extra flare after a collapse, 0 to 1, and the sound's level of it.
  double flare_ = 0, burst_ = 0;
  /// Heat of every cell, 0 to 1, row by row from the top (rows at or below the hearth stay 0).
  std::vector<float> heat_;
  /// Scratch copy of the heat while it is moved.
  std::vector<float> next_;
  /// Smoke and steam of every cell, 0 to 1.
  std::vector<float> smoke_, steam_;
  /// The logs, the sparks and the small night flames.
  std::vector<Log> logs_;
  std::vector<Spark> sparks_;
  std::vector<Flicker> flickers_;
  /// Seconds until the next small night flame, and until the next crack of the wood.
  double nextFlicker_ = 3, nextPop_ = 1;
  /// Seconds until a fresh log is laid on the stack (after a collapse), or -1.
  double refuel_ = -1;
  /// A collapse under way: which log broke, and seconds of sparks still to come.
  int breaking_ = -1;
  double sparkStream_ = 0;
  /// Where the fallen piece landed, in cells.
  double burstX_ = 0, burstY_ = 0;
  /// The splash of water: it is falling, the columns it covers (first and one past the last), seconds
  /// since it started and seconds it keeps coming down.
  bool splashOn_ = false;
  double splashX0_ = 0, splashX1_ = 0, splashT_ = 0, splashDur_ = 0;
  /// For every column the row the water hits the logs or the coals at, and how much later than the
  /// others (0 to 1) it arrives, which makes the curtain ragged.
  std::vector<float> splashEnd_, splashLate_;
  /// How hard the water hits the flames, 0 to 1.
  double hiss_ = 0;
  /// The burning down: its stage, seconds in that stage, seconds until the next log breaks, how many
  /// logs of the plan are laid again, and seconds since the first puff of air.
  Phase phase_ = Phase::None;
  double phaseT_ = 0, nextBreak_ = 0, blowT_ = 0;
  int relayed_ = 0;
  /// How much wood is left to burn (0 to 1), how hard the air blows (0 to 1).
  double fuel_ = 1, air_ = 0;
  /// The first stack of logs, laid again after a burning down.
  std::vector<Log> plan_;
  /// Average smoke density times 100.
  double smokeLevel_ = 0;
  /// Counters for the sound and the tests.
  unsigned collapses_ = 0, pops_ = 0, lands_ = 0, cracks_ = 0;
  /// Where the latest pop or break happened, in cells.
  double popX_ = 0, popY_ = 0;
};

}  // namespace dio
