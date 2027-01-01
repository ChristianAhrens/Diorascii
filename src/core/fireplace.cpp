/// @file core/fireplace.cpp
/// @brief The fireplace scene: the fire, the logs, the sparks, the smoke and the water.

#include "core/fireplace.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/color.h"
#include "core/shading.h"
#include "core/world.h"

namespace dio {

namespace {

/// Most sparks in the air at once.
constexpr size_t kMaxSparks = 420;
/// Seconds the flames take to grow back to full after the water.
constexpr double kRegrow = 50.0;
/// Rows per second the splash of water falls at.
constexpr double kSplashSpeed = 40.0;
/// Seconds of the burning down: the logs are left as embers for this long, fresh logs are laid one
/// after another this far apart, the air is blown for this long, and the flames then take this long to grow to full.
constexpr double kEmbersFor = 9.0, kLayEvery = 1.1, kBlowFor = 10.5, kRegrowFrom = 16.0;
/// Pi, for the sines.
constexpr double kPi = 3.141592653589793;

/// Smooth step from 0 at `a` to 1 at `b`.
double smooth(double a, double b, double v) {
  const double t = std::clamp((v - a) / (b - a), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

/// Color of a flame at heat `h` (0 to 1): dark red, red, orange, yellow, pale yellow.
Rgb flameColor(double h) {
  struct Stop {
    double at;
    Rgb c;
  };
  static const Stop stops[] = {{0.00, {90, 10, 0}},   {0.20, {196, 48, 0}},  {0.42, {240, 100, 6}},
                               {0.66, {255, 156, 24}}, {0.86, {255, 210, 88}}, {1.00, {255, 246, 200}}};
  h = std::clamp(h, 0.0, 1.0);
  for (size_t i = 1; i < std::size(stops); ++i) {
    if (h <= stops[i].at) return lerp(stops[i - 1].c, stops[i].c, (h - stops[i - 1].at) / (stops[i].at - stops[i - 1].at));
  }
  return stops[std::size(stops) - 1].c;
}

/// Color of a spark at `f` (0 just thrown, 1 gone): yellow, orange, dark red.
Rgb sparkColor(double f) {
  return f < 0.3 ? lerp({255, 240, 160}, {255, 170, 50}, f / 0.3) : lerp({255, 170, 50}, {150, 36, 10}, (f - 0.3) / 0.7);
}

/// Color of a wall lit by the fire: the red of the brick stays, green and blue go first.
/// @param base the brick's color in white light
/// @param level how much light it gets, 0 to about 1.2
Rgb lit(Rgb base, double level) {
  auto ch = [level](uint8_t v, double k) { return static_cast<uint8_t>(std::min(255.0, v * level * k)); };
  return {ch(base.r, 1.15), ch(base.g, 0.78), ch(base.b, 0.46)};
}

}  // namespace

// ----------------------------------------------------------------- building ---

Fireplace::Fireplace(int width, int height, uint64_t seed)
    : w_(std::max(width, 1)), h_(std::max(height, 1)), rng_(seed ^ 0xF17E91ACEull) {
  tiny_ = w_ < 24 || h_ < 10;
  const int hearth = std::clamp(h_ / 9, 2, 6);
  floorY_ = std::max(h_ - hearth, 1);
  boxL_ = w_ * 12 / 100;
  boxR_ = w_ - boxL_;
  bedL_ = boxL_ + w_ / 16;
  bedR_ = std::max(boxR_ - w_ / 16, bedL_ + 1);
  const size_t cells = static_cast<size_t>(w_) * static_cast<size_t>(h_);
  heat_.assign(cells, 0.0f);
  next_.assign(cells, 0.0f);
  smoke_.assign(cells, 0.0f);
  steam_.assign(cells, 0.0f);
  nextFlicker_ = 3;
  nextPop_ = 1;
  if (tiny_) return;

  // Two layers of logs on the hearth and a big one across them, each a little off.
  const int thick = std::clamp(h_ / 14, 2, 4);
  const double bw = bedR_ - bedL_;
  auto lay = [&](double x, double y, double len, int th) {
    Log l;
    l.x = std::floor(x);
    l.y = y;
    l.len = std::max(static_cast<int>(len), 6);
    l.thick = th;
    l.seed = static_cast<int>(rng_.next() & 0x7FFF);
    logs_.push_back(l);
  };
  const int j0 = rng_.rangeInt(-2, 2), j1 = rng_.rangeInt(-2, 2), j2 = rng_.rangeInt(-2, 2), j3 = rng_.rangeInt(-2, 2),
            j4 = rng_.rangeInt(-3, 3);
  const double y0 = floorY_ - thick, y1 = y0 - thick;
  lay(bedL_ + j0, y0, bw * 0.48, thick);
  lay(bedL_ + bw * 0.5 + j1, y0, bw * 0.48, thick);
  lay(bedL_ + bw * 0.07 + j2, y1, bw * 0.5, thick);
  lay(bedL_ + bw * 0.52 + j3, y1, bw * 0.42, thick);
  lay(bedL_ + bw * 0.2 + j4, y1 - (thick + 1), bw * 0.58, thick + 1);
  plan_ = logs_;
}

// ------------------------------------------------------------------ stepping ---

void Fireplace::step(double dt, double day) {
  dayIn_ = std::clamp(day, 0.0, 1.0);
  if (tiny_) {
    time_ += std::max(dt, 0.0);
    return;
  }
  if (!primed_) {  // the first look is of a fire that has been burning for a while
    primed_ = true;
    day_ = dayIn_;
    const double t = smooth(0.0, 1.0, day_);
    flame_ = t;
    glow_ = 0.55 + 0.45 * t;
    for (int i = 0; i < 90; ++i) {
      feedFire();
      riseHeat();
      time_ += kTick;
    }
  }
  acc_ += std::max(dt, 0.0);
  for (int n = 0; acc_ >= kTick && n < 8; ++n) {  // never more than 8 ticks in one step
    acc_ -= kTick;
    tick();
  }
  if (acc_ >= kTick) acc_ = 0;  // a huge step: the rest is dropped, not caught up
}

void Fireplace::tick() {
  time_ += kTick;
  day_ += std::clamp(dayIn_ - day_, -0.5 * kTick, 0.5 * kTick);
  settle();
  fallLogs();
  runPour();
  runCrumble();
  crackle();
  feedFire();
  riseHeat();
  riseSmoke();
  moveSparks();
  if (refuel_ > 0) {
    refuel_ -= kTick;
    if (refuel_ <= 0) {
      layLog();
      refuel_ = -1;
    }
  }
}

void Fireplace::settle() {
  // What the time of day asks for: full flames and a bright glow by day, a glow of embers and no flame at night.
  double flameT = smooth(0.0, 1.0, day_);
  double glowT = 0.55 + 0.45 * flameT;
  const double wetF = std::clamp(wet_, 0.0, 1.0);
  flameT *= 1.0 - 0.93 * wetF;  // the water leaves a little flame and takes a good part of the glow
  glowT *= 1.0 - 0.7 * wetF;
  flameT *= fuel_;  // without wood there is nothing to burn, and few embers glow
  glowT = std::min(1.0, glowT * (0.32 + 0.68 * fuel_) + 0.45 * air_);
  flame_ += std::clamp(flameT - flame_, -0.9 * kTick, 0.3 * kTick);
  glow_ += std::clamp(glowT - glow_, -0.9 * kTick, 0.3 * kTick);
  flare_ = std::max(0.0, flare_ - 0.32 * kTick);
  burst_ = std::max(0.0, burst_ - 0.35 * kTick);
  if (!splashOn_ && wet_ > 0) wet_ = std::max(0.0, wet_ - kTick / kRegrow);  // the flames grow back
}

void Fireplace::crackle() {
  // The wood cracks now and then and throws a few sparks; less often and weaker when only the embers glow.
  nextPop_ -= kTick;
  if (nextPop_ <= 0) {
    const double gap = rng_.range(0.6, 2.2);
    nextPop_ = gap / (0.25 + 0.75 * glow_);
    const double cx = rng_.range(bedL_ + 2, std::max(bedR_ - 2, bedL_ + 3));
    const int n = rng_.rangeInt(2, 6);
    const double top = supportTop(cx - 3, cx + 3, -1);
    throwSparks(cx, top, flame_ > 0.3 ? n : std::max(1, n / 2), 3, 7 + 7 * flame_);
    popX_ = cx;
    popY_ = top;
    ++pops_;
    ++cracks_;
  }
  // Small flames flare up on the embers every now and then, and at full strength there is no need.
  if (flame_ < 0.35) {
    nextFlicker_ -= kTick;
    if (nextFlicker_ <= 0) {
      Flicker f;
      f.x = rng_.range(bedL_ + 3, std::max(bedR_ - 3, bedL_ + 4));
      f.dur = rng_.range(1.2, 2.8);
      f.amp = rng_.range(0.3, 0.5);
      flickers_.push_back(f);
      nextFlicker_ = rng_.range(3.0, 11.0);
    }
  }
  for (Flicker& f : flickers_) f.age += kTick;
  std::erase_if(flickers_, [](const Flicker& f) { return f.age >= f.dur; });
}

// --------------------------------------------------------------------- fire ---

float Fireplace::heatAt(int x, int y) const {
  return x < 0 || y < 0 || x >= w_ || y >= h_ ? 0.0f : heat_[idx(x, y)];
}

double Fireplace::supportTop(double x0, double x1, int skip) const {
  double top = floorY_;
  for (size_t i = 0; i < logs_.size(); ++i) {
    const Log& l = logs_[i];
    if (static_cast<int>(i) == skip || l.fall > 0) continue;
    if (l.x < x1 && l.x + l.len > x0) top = std::min(top, l.y);
  }
  return top;
}

double Fireplace::plume(int x, double shift) const {
  // Where the fire is strong and where weak changes from column to column and moves, which is what
  // separates the flames into tongues.
  const double n = std::sin(x * 0.43 + time_ * 2.1 + shift) + std::sin(x * 1.07 - time_ * 3.3 + 1.7 + shift * 0.7) +
                   0.6 * std::sin(x * 0.19 + time_ * 0.9 - shift);
  return smooth(-0.7, 1.3, n);
}

void Fireplace::feedFire() {
  // A collapse makes the fire leap up: taller flames by day, and even the embers throw up a flame for a moment.
  const double strength = flame_ * (1.0 + 0.3 * flare_) + 0.6 * flare_;
  const int bedRow = std::max(floorY_ - 1, 0);
  const double bw = std::max(bedR_ - bedL_, 1);
  for (int x = bedL_; x < bedR_ && x < w_; ++x) {
    const double u = (x - bedL_ + 0.5) / bw;
    const double edge = smooth(0.0, 0.14, u) * smooth(0.0, 0.14, 1.0 - u);
    const double hump = 0.6 + 0.4 * std::sin(kPi * u);  // the tallest flames are in the middle
    const float src = static_cast<float>(strength * edge * hump * (0.3 + 0.9 * plume(x, 0.0)));
    float& bed = heat_[idx(x, bedRow)];
    bed = 0.5f * bed + 0.5f * src;
  }
  // Flames also lick up from the top of every log.
  for (const Log& l : logs_) {
    if (l.fall > 0) continue;
    const int row = static_cast<int>(std::lround(l.y)) - 1;
    if (row < 0 || row >= floorY_ - 1) continue;
    for (int c = 1; c < l.len - 1; ++c) {
      const int x = static_cast<int>(std::lround(l.x)) + c;
      if (x < 0 || x >= w_) continue;
      float& cell = heat_[idx(x, row)];
      cell = std::max(cell, static_cast<float>(0.5 * strength * plume(x, l.seed) * plume(x, l.seed + 40)));
    }
  }
  // The small flames of the embers start from the top of the stack.
  for (const Flicker& f : flickers_) {
    const double bump = std::sin(kPi * f.age / f.dur);
    const int row = std::clamp(static_cast<int>(std::lround(supportTop(f.x - 2, f.x + 2, -1))) - 1, 0, floorY_ - 1);
    for (int dx = -2; dx <= 2; ++dx) {
      const int x = static_cast<int>(std::lround(f.x)) + dx;
      if (x < 0 || x >= w_) continue;
      float& cell = heat_[idx(x, row)];
      cell = std::max(cell, static_cast<float>(f.amp * bump * bump * (1.0 - 0.25 * std::abs(dx))));
    }
  }
}

void Fireplace::riseHeat() {
  const double cool = 0.85 / std::max(floorY_, 4);  // one row of rising loses this much heat on average
  const int last = floorY_ - 1;                      // the bed row is fed by feedFire()
  for (int y = 0; y < last; ++y) {
    for (int x = 0; x < w_; ++x) {
      const double u = rng_.uniform();
      const int third = u < 0.2 ? 0 : u > 0.8 ? 2 : 1;  // mostly straight up, so the flames are tall
      const double v = u * 9 - std::floor(u * 9);       // a second, independent-looking number from the same draw
      const double sway = std::sin(y * 0.21 - time_ * 2.6 + x * 0.045);
      const int lean = sway > 0.55 ? 1 : sway < -0.55 ? -1 : 0;
      const int sx = std::clamp(x + third - 1 + lean, 0, w_ - 1);
      const float here = heat_[idx(x, y + 1)];
      const float picked = heat_[idx(sx, y + 1)];
      const float around = 0.25f * (heatAt(x - 1, y + 1) + heatAt(x + 1, y + 1)) + 0.5f * here;
      const double value = 0.8 * picked + 0.2 * around - cool * (0.1 + 1.8 * v);
      heat_[idx(x, y)] = static_cast<float>(std::max(value, 0.0));
    }
  }
  if (hiss_ > 0.05) {  // the water knocks the flames down wherever it lands
    for (int x = std::max(static_cast<int>(splashX0_), 0); x < std::min(static_cast<int>(splashX1_), w_); ++x) {
      const int top = std::max(static_cast<int>(splashEnd_[static_cast<size_t>(x)]) - 12, 0);
      for (int y = top; y < floorY_; ++y) heat_[idx(x, y)] *= static_cast<float>(1.0 - 0.6 * hiss_);
    }
  }
}

// -------------------------------------------------------------------- smoke ---

void Fireplace::riseSmoke() {
  const int row = std::clamp(static_cast<int>(supportTop(bedL_, bedR_, -1)), 0, h_ - 1);
  if (hiss_ > 0.02) {  // the water meets the fire: a burst of white steam and a first grey smoke, all along the splash
    const int x0 = static_cast<int>(splashX0_), x1 = static_cast<int>(splashX1_);
    for (int x = std::max(x0, 0); x < std::min(x1, w_); ++x) {
      const int hit = std::clamp(static_cast<int>(splashEnd_[static_cast<size_t>(x)]), 0, h_ - 1);
      const double edge = smooth(0.0, 4.0, std::min(x - x0, x1 - 1 - x));
      for (int dy = 0; dy < 4; ++dy) {
        const int y = std::clamp(hit - dy, 0, h_ - 1);
        steam_[idx(x, y)] = std::min(1.0f, steam_[idx(x, y)] + static_cast<float>(0.3 * hiss_ * edge));
        smoke_[idx(x, y)] = std::min(1.0f, smoke_[idx(x, y)] + static_cast<float>(0.05 * hiss_ * edge));
      }
    }
  }
  if (wet_ > 0.02) {
    // The soaked wood hisses and smoulders until it has dried and the flames are back: first a white steam
    // that billows up in clouds, then, as the wet falls, a grey smoke, and both thin out and stop with the wet.
    const double steam = 0.16 * wet_ * wet_ * wet_, smoke = 0.13 * std::sqrt(wet_) * (1.0 - 0.85 * wet_ * wet_ * wet_);
    for (int x = bedL_; x < bedR_ && x < w_; ++x) {
      const double billow = 0.5 + 0.5 * std::sin(x * 0.37 + time_ * 1.3) * std::sin(x * 0.11 - time_ * 0.7 + 1.0);
      steam_[idx(x, row)] = std::min(1.0f, steam_[idx(x, row)] + static_cast<float>(steam * (0.3 + 0.7 * billow)));
      smoke_[idx(x, row)] = std::min(1.0f, smoke_[idx(x, row)] + static_cast<float>(smoke * (0.2 + 0.8 * billow)));
    }
  }
  // Both rise, drift and spread sideways in billows and thin out; the steam is quicker and gone sooner. At the top
  // they leave through the chimney. With no water about (and no ash of a burning down) they clear up quickly.
  const bool fresh = wet_ > 0.02 || crumbling();
  auto rise = [&](std::vector<float>& f, double r, double keep) {
    for (int y = 0; y < h_; ++y) {
      const int lean = std::sin(y * 0.3 + time_ * 0.8) > 0 ? 1 : -1;
      const double chimney = y < 3 ? 0.72 + 0.09 * y : 1.0;
      for (int x = 0; x < w_; ++x) {
        float below = 0;
        if (y + 1 < h_) {
          const int sx = std::clamp(x + lean, 0, w_ - 1);
          below = 0.5f * f[idx(x, y + 1)] + 0.25f * f[idx(sx, y + 1)] + 0.25f * f[idx(std::clamp(x - lean, 0, w_ - 1), y + 1)];
        }
        f[idx(x, y)] = static_cast<float>((f[idx(x, y)] * (1 - r) + below * r) * keep * chimney);
      }
    }
    for (int y = 0; y < h_; ++y) {  // spreads sideways as it goes
      float prev = f[idx(0, y)];
      for (int x = 1; x + 1 < w_; ++x) {
        const float here = f[idx(x, y)];
        f[idx(x, y)] = 0.6f * here + 0.2f * prev + 0.2f * f[idx(x + 1, y)];
        prev = here;
      }
    }
  };
  rise(smoke_, 0.2, fresh ? 0.9975 : 0.975);
  rise(steam_, 0.3, fresh ? 0.985 : 0.95);
  double total = 0;
  for (float v : smoke_) total += v;
  smokeLevel_ = 100.0 * total / static_cast<double>(smoke_.size());
}

// ------------------------------------------------------------------- sparks ---

void Fireplace::throwSparks(double cx, double cy, int n, double spread, double speed) {
  for (int i = 0; i < n && sparks_.size() < kMaxSparks; ++i) {
    const double ox = rng_.range(-spread, spread);
    const double vx = rng_.range(-speed * 0.35, speed * 0.35);
    const double vy = rng_.range(speed * 0.3, speed);
    const double life = rng_.range(0.9, 2.6);
    Spark s;
    s.x = static_cast<float>(cx + ox);
    s.y = static_cast<float>(cy);
    s.vx = static_cast<float>(vx);
    s.vy = static_cast<float>(-vy);
    s.life = static_cast<float>(life);
    sparks_.push_back(s);
  }
}

void Fireplace::moveSparks() {
  if (sparkStream_ > 0) {  // the collapse keeps throwing sparks for a while, fewer and fewer
    const double want = 70.0 * (sparkStream_ / 2.2) * kTick;
    int n = static_cast<int>(want);
    const double rest = rng_.uniform();
    if (rest < want - n) ++n;
    throwSparks(burstX_, burstY_, n, 4, 22);
    sparkStream_ = std::max(0.0, sparkStream_ - kTick);
  }
  for (Spark& s : sparks_) {
    const double wobble = rng_.uniform() - 0.5;
    s.age += static_cast<float>(kTick);
    s.x += s.vx * static_cast<float>(kTick);
    s.y += s.vy * static_cast<float>(kTick);
    if (s.water) {
      s.vy += static_cast<float>(40.0 * kTick);
    } else {
      s.vy += static_cast<float>(4.0 * kTick);  // rising air slows it, and it cools
      s.vx += static_cast<float>(wobble * 7.0 * kTick);
    }
  }
  std::erase_if(sparks_, [&](const Spark& s) {
    return s.age >= s.life || s.y < -1 || s.x < 0 || s.x >= w_ || (s.water && s.y >= floorY_);
  });
}

// --------------------------------------------------------------------- wood ---

bool Fireplace::collapse() {
  if (tiny_ || breaking_ >= 0 || logs_.empty() || crumbling()) return false;
  int pick = -1;  // the uppermost log that is long enough to break in two
  for (size_t i = 0; i < logs_.size(); ++i) {
    const Log& l = logs_[i];
    if (l.len < 8 || l.fall > 0) continue;
    if (pick < 0 || l.y < logs_[static_cast<size_t>(pick)].y) pick = static_cast<int>(i);
  }
  if (pick < 0) return false;
  const bool right = rng_.chance(0.5);
  const int seed = static_cast<int>(rng_.next() & 0x7FFF);
  Log& old = logs_[static_cast<size_t>(pick)];
  Log piece = old;
  piece.len = old.len / 2;
  piece.seed = seed;
  if (right) {
    piece.x = old.x + old.len - piece.len;
    old.len -= piece.len;
  } else {
    old.x += piece.len;
    old.len -= piece.len;
  }
  const double rest = supportTop(piece.x, piece.x + piece.len, -1) - piece.thick;
  piece.fall = std::max(rest - piece.y, 1.0);
  piece.y = rest;
  piece.fallV = 0;
  piece.burst = 46;
  const double sx = piece.x + piece.len / 2.0, sy = old.y;
  logs_.push_back(piece);
  breaking_ = 1;
  ++collapses_;
  burst_ = 1;
  throwSparks(sx, sy, 8, 2, 12);  // the crack as it breaks
  popX_ = sx;
  popY_ = sy;
  ++pops_;
  if (refuel_ < 0) refuel_ = rng_.range(35.0, 70.0);
  retireSmallest();
  return true;
}

void Fireplace::retireSmallest() {
  size_t standing = 0;
  Log* smallest = nullptr;
  for (Log& l : logs_) {
    if (l.burning) continue;
    ++standing;
    if (l.fall == 0 && (!smallest || l.len < smallest->len)) smallest = &l;
  }
  if (standing > 7 && smallest) smallest->burning = true;
}

void Fireplace::fallLogs() {
  bool any = false;
  for (Log& l : logs_) {
    if (l.burning && !(l.stub && l.len <= 3)) {  // it burns away from its ends, a column now and then
      l.shrink += l.rate * kTick;
      while (l.shrink >= 1.0 && !(l.stub && l.len <= 3)) {
        l.shrink -= 1.0;
        --l.len;
        if (l.len % 2) l.x += 1;
      }
    }
    if (l.fall <= 0) continue;
    l.fallV += 55.0 * kTick;
    l.fall -= l.fallV * kTick;
    if (l.fall > 0) {
      any = true;
      continue;
    }
    l.fall = 0;  // it lands: sparks, a flare of the flames and a shower that goes on for a while
    burstX_ = l.x + l.len / 2.0;
    burstY_ = l.y;
    throwSparks(burstX_, burstY_, l.burst, l.len / 2.0, 26);
    flare_ = std::max(flare_, l.burst > 30 ? 1.0 : l.burst >= 10 ? 0.4 : 0.0);
    if (l.burst > 30) {
      sparkStream_ = 2.2;
      burst_ = 1;
    }
    popX_ = burstX_;
    popY_ = burstY_;
    ++pops_;
    ++lands_;
  }
  if (!any) breaking_ = -1;
  std::erase_if(logs_, [](const Log& l) { return l.burning && !l.stub && l.len < 3; });
}

void Fireplace::layLog() {
  if (tiny_) return;
  retireSmallest();
  const double bw = bedR_ - bedL_;
  const int thick = std::clamp(h_ / 14, 2, 4) + 1;
  Log l;
  l.len = std::max(static_cast<int>(bw * 0.5), 6);
  l.thick = thick;
  l.x = std::floor(bedL_ + rng_.range(bw * 0.1, bw * 0.4));
  l.seed = static_cast<int>(rng_.next() & 0x7FFF);
  l.y = supportTop(l.x, l.x + l.len, -1) - thick;
  l.fall = l.y + thick;  // it comes in from above the screen
  l.burst = 18;
  logs_.push_back(l);
  breaking_ = 1;
}

// --------------------------------------------------------------------- water ---

void Fireplace::startPour(double seconds) {
  if (tiny_ || pouring() || crumbling()) return;
  // A curtain of water two thirds as wide as the fire, a little off its middle.
  const double bw = bedR_ - bedL_;
  const double span = std::max(bw * 2.0 / 3.0, 4.0);
  const double mid = (bedL_ + bedR_) / 2.0 + rng_.range(-bw * 0.08, bw * 0.08);
  splashX0_ = std::clamp(std::floor(mid - span / 2.0), 1.0, std::max(w_ - span - 1.0, 1.0));
  splashX1_ = std::min(splashX0_ + std::floor(span), static_cast<double>(w_ - 1));
  splashDur_ = std::max(seconds, 1.0);
  splashT_ = 0;
  splashEnd_.assign(static_cast<size_t>(w_), 0.0f);
  splashLate_.assign(static_cast<size_t>(w_), 0.0f);
  for (int x = static_cast<int>(splashX0_); x < static_cast<int>(splashX1_); ++x) {
    splashEnd_[static_cast<size_t>(x)] = static_cast<float>(std::clamp(supportTop(x - 1, x + 2, -1), 2.0, h_ - 1.0));
    splashLate_[static_cast<size_t>(x)] = static_cast<float>(rng_.uniform());
  }
  splashOn_ = true;
}

double Fireplace::splashFront(int x) const {
  return std::max(0.0, (splashT_ - 0.3 * splashLate_[static_cast<size_t>(x)]) * kSplashSpeed);
}

double Fireplace::splashBack(int x) const {
  return std::max(0.0, (splashT_ - splashDur_ - 0.3 * splashLate_[static_cast<size_t>(x)]) * kSplashSpeed);
}

void Fireplace::runPour() {
  if (!splashOn_) {
    hiss_ *= 0.9;
    if (hiss_ < 0.01) hiss_ = 0;
    return;
  }
  splashT_ += kTick;
  // Columns the water is hitting this moment: its front has come down and its back has not.
  const int x0 = static_cast<int>(splashX0_), x1 = static_cast<int>(splashX1_);
  int hitting = 0, over = 0;
  for (int x = x0; x < x1; ++x) {
    const double end = splashEnd_[static_cast<size_t>(x)];
    if (splashBack(x) >= end) ++over;
    else if (splashFront(x) >= end) ++hitting;
  }
  const double share = static_cast<double>(hitting) / std::max(x1 - x0, 1);
  hiss_ += (share - hiss_) * 0.4;
  if (share > 0.2) wet_ = std::min(1.0, wet_ + 0.9 * kTick);
  for (int i = 0; i < 10 && hitting > 0 && sparks_.size() < kMaxSparks; ++i) {  // drops splash off, up and to the sides
    const int x = x0 + rng_.rangeInt(0, std::max(x1 - x0 - 1, 0));
    if (splashBack(x) >= splashEnd_[static_cast<size_t>(x)] || splashFront(x) < splashEnd_[static_cast<size_t>(x)]) continue;
    const double side = (x - (x0 + x1) / 2.0) / std::max((x1 - x0) / 2.0, 1.0);
    const double vx = rng_.range(-6.0, 6.0) + 8.0 * side;
    const double vy = rng_.range(6.0, 20.0);
    const double life = rng_.range(0.5, 1.1);
    Spark d;
    d.water = true;
    d.x = static_cast<float>(x);
    d.y = splashEnd_[static_cast<size_t>(x)] - 1.0f;
    d.vx = static_cast<float>(vx);
    d.vy = static_cast<float>(-vy);
    d.life = static_cast<float>(life);
    sparks_.push_back(d);
  }
  if (over >= x1 - x0) splashOn_ = false;  // the last of the water has come down
}

// ------------------------------------------------------------- burning down ---

bool Fireplace::startCrumble() {
  if (tiny_ || crumbling() || pouring() || breaking_ >= 0 || logs_.empty()) return false;
  phase_ = Phase::Crumble;
  phaseT_ = 0;
  nextBreak_ = 0.2;
  refuel_ = -1;
  relayed_ = 0;
  return true;
}

void Fireplace::runCrumble() {
  if (phase_ == Phase::None) return;
  phaseT_ += kTick;
  air_ = 0;
  switch (phase_) {
    case Phase::Crumble: {
      // The logs break apart one after another, the upper ones first, and every piece burns away. Up to four
      // of the lowest pieces stay as glowing stumps.
      nextBreak_ -= kTick;
      if (nextBreak_ <= 0) {
        int pick = -1;
        for (size_t i = 0; i < logs_.size(); ++i) {
          const Log& l = logs_[i];
          if (l.burning || l.stub || l.fall > 0) continue;
          if (pick < 0 || l.y < logs_[static_cast<size_t>(pick)].y) pick = static_cast<int>(i);
        }
        if (pick >= 0) {
          size_t stubs = 0;
          for (const Log& l : logs_) stubs += l.stub ? 1 : 0;
          const bool keep = stubs < 4 && logs_[static_cast<size_t>(pick)].y > floorY_ - 2.5 * (plan_.empty() ? 3 : plan_[0].thick) - 1;
          const int seedRight = static_cast<int>(rng_.next() & 0x7FFF);
          Log& whole = logs_[static_cast<size_t>(pick)];
          Log right = whole;
          right.len = whole.len / 2;
          right.x = whole.x + whole.len - right.len + 1;
          right.seed = seedRight;
          whole.len -= right.len;
          whole.burning = right.burning = true;
          whole.rate = rng_.range(3.5, 5.5);
          right.rate = rng_.range(3.5, 5.5);
          whole.stub = keep;
          right.stub = keep && rng_.chance(0.5);
          const double cx = whole.x + whole.len + 0.5, cy = whole.y;
          popX_ = cx;  // where it broke: the sound of the break comes from there
          popY_ = cy;
          logs_.push_back(right);
          throwSparks(cx, cy, 16, 3, 14);
          for (int dx = -3; dx <= 3; ++dx) {  // a puff of ash
            const int x = static_cast<int>(cx) + dx, y = static_cast<int>(cy);
            if (x >= 0 && x < w_ && y >= 0 && y < h_) smoke_[idx(x, y)] = std::min(1.0f, smoke_[idx(x, y)] + 0.35f);
          }
          flare_ = std::max(flare_, 0.3);
          ++collapses_;
          ++pops_;
        }
        nextBreak_ = 1.3;
        if (pick < 0) {  // nothing whole is left: wait for the last pieces to burn away
          bool pieces = false;
          for (const Log& l : logs_) pieces = pieces || (l.burning && !l.stub);
          if (!pieces) {
            phase_ = Phase::Embers;
            phaseT_ = 0;
          }
        }
      }
      double left = 0, all = 0;
      for (const Log& l : plan_) all += l.len;
      for (const Log& l : logs_) left += (!l.burning && !l.stub) ? l.len : 0;
      fuel_ = std::clamp(left / std::max(all, 1.0), 0.0, 1.0);
      break;
    }
    case Phase::Embers:
      fuel_ = 0;
      if (phaseT_ >= kEmbersFor) {
        std::erase_if(logs_, [](const Log& l) { return l.stub; });  // the stumps are under the new logs
        phase_ = Phase::Relay;
        phaseT_ = 0;
        nextBreak_ = 0.3;
      }
      break;
    case Phase::Relay:
      fuel_ = 0;
      nextBreak_ -= kTick;
      if (nextBreak_ <= 0 && relayed_ < static_cast<int>(plan_.size())) {
        Log l = plan_[static_cast<size_t>(relayed_++)];  // bottom logs first: the plan is in that order
        l.y = supportTop(l.x, l.x + l.len, -1) - l.thick;
        l.fall = l.y + l.thick;  // they come in from above the screen
        l.burst = 6;
        logs_.push_back(l);
        breaking_ = 1;
        nextBreak_ = kLayEvery;
      }
      if (relayed_ >= static_cast<int>(plan_.size()) && breaking_ < 0) {
        phase_ = Phase::Blow;
        phaseT_ = 0;
        blowT_ = 0;
      }
      break;
    case Phase::Blow: {
      // Puffs of air into the embers: each one swells and fades within a second and a half. The embers glow
      // brighter and throw sparks, and from the second puff on the logs begin to burn.
      blowT_ += kTick;
      static constexpr double kPuffAt[] = {0.0, 2.6, 5.0, 7.3};
      for (double at : kPuffAt) {
        const double u = (blowT_ - at) / 1.6;
        if (u > 0 && u < 1) air_ = std::max(air_, std::sin(kPi * u));
      }
      fuel_ = 0.55 * smooth(2.0, kBlowFor, blowT_);
      if (air_ > 0.1) {
        const int n = static_cast<int>(3 * air_ + rng_.uniform());
        throwSparks(rng_.range(bedL_, bedR_), floorY_ - 1.5, n, 2, 10);
        if (blowT_ > 2.4) flare_ = std::max(flare_, 0.45 * air_);  // a flame leaps up with the air
      }
      if (blowT_ >= kBlowFor) {
        phase_ = Phase::Regrow;
        phaseT_ = 0;
      }
      break;
    }
    case Phase::Regrow:
      fuel_ = 0.55 + 0.45 * smooth(0.0, kRegrowFrom, phaseT_);
      if (phaseT_ >= kRegrowFrom) {
        phase_ = Phase::None;
        fuel_ = 1;
      }
      break;
    case Phase::None: break;
  }
  if (phase_ != Phase::None && phase_ != Phase::Crumble) {  // the embers smoulder: a little smoke
    for (int x = bedL_; x < bedR_; x += 3) {
      if (rng_.uniform() < 0.3) {
        const int y = std::clamp(static_cast<int>(supportTop(bedL_, bedR_, -1)), 0, h_ - 1);
        smoke_[idx(x, y)] = std::min(1.0f, smoke_[idx(x, y)] + 0.06f);
      }
    }
  }
}

// ------------------------------------------------------------------ drawing ---

void Fireplace::render(Frame& out, Style style) const {
  out.resize(w_, h_);
  renderRoom(out, style);
  if (tiny_) return;
  std::vector<uint8_t> covered(static_cast<size_t>(w_) * static_cast<size_t>(h_), 0);
  renderLogs(out, style, covered);
  renderFlames(out, style, covered);
  renderSmoke(out, style);
  renderAir(out, style);
}

void Fireplace::renderRoom(Frame& out, Style style) const {
  const bool full = style == Style::Full;
  // The light of the fire on the walls: bright near the fire, falling off with distance, and it flickers.
  const double level = 0.06 + 0.94 * (0.4 * glow_ + 0.6 * std::max(flame_, 0.7 * flare_));
  const double cx = (bedL_ + bedR_) / 2.0, cy = floorY_ - 0.3 * h_;
  const double flicker = 1.0 + 0.05 * std::sin(time_ * 7.3) + 0.03 * std::sin(time_ * 11.9 + 1.3);
  const int brickW = std::clamp(w_ / 18, 5, 11), brickH = 3;
  const Rgb back{172, 104, 66}, jamb{124, 80, 58}, stone{74, 66, 62};
  for (int y = 0; y < h_; ++y) {
    for (int x = 0; x < w_; ++x) {
      Cell c;
      const double dx = (x - cx) / (0.62 * w_), dy = (y - cy) / (0.85 * h_);
      const double fall = std::exp(-(dx * dx + dy * dy));
      double light = 0.05 + level * fall * 0.92 * flicker;
      const bool side = x < boxL_ || x >= boxR_;
      const double fromFloor = std::max(floorY_ - y, 0) / static_cast<double>(std::max(floorY_, 1));
      light *= 1.0 - 0.5 * smooth(0.55, 1.0, fromFloor);  // soot towards the top
      if (side) light *= 0.62;
      if (x == boxL_ || x == boxL_ - 1 || x == boxR_ || x == boxR_ - 1) light *= 0.55;  // the corner's shadow
      if (y < floorY_) {
        const int row = y / brickH;
        const int off = (row % 2) * (brickW / 2) + (side ? 3 : 0);
        const int col = (x + off) / brickW;
        const uint32_t h = hash2(col, row + (side ? 91 : 0));
        const double tone = 0.85 + 0.25 * static_cast<double>(h % 100) / 100.0;
        const Rgb base = side ? jamb : back;
        c.bg = lit(base, light * tone);
        c.fg = scale(c.bg, 0.55);
        if (y % brickH == brickH - 1) {  // the mortar course
          c.ch = U'_';
          c.bg = lit(base, light * tone * 0.8);
        } else if ((x + off) % brickW == 0) {  // a joint between two bricks
          c.ch = U'|';
        } else if (h % 23 == static_cast<uint32_t>((x + off) % 23) && fall > 0.2) {
          c.ch = U'.';  // a pit in the brick
        }
      } else {  // the hearth: stone slabs, a lip at its front edge
        const uint32_t h = hash2(x, y);
        c.bg = lit(stone, light * 1.2 * (0.9 + 0.2 * static_cast<double>(h % 10) / 10.0));
        c.fg = scale(c.bg, 1.4);
        c.ch = y == floorY_ ? U'=' : (h % 9 == 0 ? U'.' : U' ');
        if (y == floorY_) c.fg = scale(c.bg, 1.7);
      }
      // A bed of coals under the logs, glowing with the embers.
      if (y >= floorY_ - 1 && y <= floorY_ + 1 && x >= bedL_ - 3 && x < bedR_ + 3) {
        const uint32_t h = hash2(x, y * 3 + 1);
        const double pulse = 0.55 + 0.45 * std::sin(time_ * (1.3 + (h % 7) * 0.31) + (h >> 8));
        // After a burning down only a few coals glow (the others are ash); the air brings the rest back.
        const double share = std::min(1.0, 0.3 + 0.7 * fuel_ + 0.8 * air_);
        const double few = static_cast<double>(h % 100) / 100.0 < share ? 1.0 : 0.12;
        const double e = std::clamp((1.5 * glow_ - 0.1) * pulse * (0.3 + 0.9 * static_cast<double>(h % 100) / 100.0) * few, 0.0, 1.0);
        const Rgb ash{38, 32, 30};
        c.bg = lerp(ash, {236, 84, 14}, e);
        c.fg = lerp(ash, {255, 190, 60}, e);
        c.ch = h % 5 == 0 ? U'o' : h % 3 == 0 ? U':' : U'.';
      }
      if (!full) {
        c.defaultBg = true;
        if (style == Style::Mono) c.defaultFg = true;
      }
      out.at(x, y) = c;
    }
  }
}

void Fireplace::renderLogs(Frame& out, Style style, std::vector<uint8_t>& covered) const {
  const bool full = style == Style::Full;
  for (const Log& l : logs_) {
    const int x0 = static_cast<int>(std::lround(l.x)), y0 = static_cast<int>(std::lround(l.y - l.fall));
    for (int r = 0; r < l.thick; ++r) {
      for (int c = 0; c < l.len; ++c) {
        const int x = x0 + c, y = y0 + r;
        if (!out.inBounds(x, y)) continue;
        const bool endCol = c == 0 || c == l.len - 1;
        if (endCol && l.thick >= 3 && (r == 0 || r == l.thick - 1)) continue;  // rounded corners
        const float here = heatAt(x, y);
        covered[idx(x, y)] = 1;
        const uint32_t h = hash2(c + l.seed * 7, r * 13 + l.seed);
        Cell cell;
        const double tone = 0.7 + 0.6 * static_cast<double>(h % 100) / 100.0;
        Rgb bark = scale(Rgb{34, 24, 19}, tone * (0.4 + 0.6 * std::min(1.0, 0.5 * glow_ + 0.7 * flame_)));  // lit by the fire
        if (r == 0) bark = scale(bark, 1.45);  // the top catches the light
        if (r == l.thick - 1) bark = scale(bark, 0.6);  // and the underside is in shadow, which sets a log off from the next
        const double near = std::min(1.0, 2.2 * (here + heatAt(x, y - 1) + 0.5 * heatAt(x, y + 1)));
        const bool crack = h % 9 == 0;
        const double pulse = 0.6 + 0.4 * std::sin(time_ * 1.9 + static_cast<double>(h >> 6));
        const double under = y >= floorY_ - 2 ? 0.22 * pulse : 0.0;  // the bed of coals lights the lowest logs from below
        double hot = std::clamp(glow_ * (0.25 + 0.75 * near) * (crack ? 1.2 * pulse : 0.16) + glow_ * under, 0.0, 1.0);
        if (l.burning) hot = std::max(hot, (0.55 + 0.3 * pulse) * std::max(glow_, 0.5));  // it is being consumed: all aglow
        cell.bg = lerp(bark, Rgb{232, 82, 14}, hot);
        cell.fg = lerp(scale(bark, 1.35), Rgb{255, 180, 60}, hot);
        static const char32_t kBark[] = U"  /  |  \\ = ";
        cell.ch = kBark[h % 12];
        if (r == 0 && h % 3 == 0) cell.ch = U'~';
        if (c == 0) cell.ch = U'(';
        if (c == l.len - 1) cell.ch = U')';
        if (endCol) {
          cell.bg = lerp(Rgb{70, 50, 36}, Rgb{232, 82, 14}, hot * 0.6);
          cell.fg = scale(cell.bg, 1.6);
        }
        if (!full) {
          cell.defaultBg = true;
          cell.defaultFg = style == Style::Mono;
        }
        out.at(x, y) = cell;
      }
    }
  }
}

void Fireplace::renderFlames(Frame& out, Style style, const std::vector<uint8_t>& covered) const {
  const bool full = style == Style::Full;
  for (int y = 0; y < floorY_; ++y) {
    for (int x = 0; x < w_; ++x) {
      const double hv = heat_[idx(x, y)];
      if (hv < 0.05) continue;
      Cell& c = out.at(x, y);
      const double tone = std::pow(std::min(hv, 1.0), 0.66);  // a small flame is orange, not dark red
      const bool wood = covered[idx(x, y)] != 0;
      if (wood && hv < 0.7) continue;  // the wood shows; only the hottest flames reach over it
      if (full) {
        double alpha = smooth(0.04, 0.24, hv);
        if (wood) alpha *= 0.75 * smooth(0.7, 1.3, hv);  // flames lick over the wood, the wood shows through
        c.bg = lerp(c.bg, flameColor(tone), alpha * 0.96);
        const uint32_t g = hash2(x, y + static_cast<int>(time_ * 9));
        if (alpha < 0.93 && g % 3 != 0) {  // the ragged edge of a flame
          static const char32_t kLick[] = U"^'\"`()/\\*";
          c.ch = kLick[g % 9];
          c.fg = flameColor(std::min(1.0, tone + 0.24));
        } else if (alpha >= 0.93) {
          c.ch = U' ';
          if (hv > 0.85 && g % 11 == 0) {
            c.ch = U'*';
            c.fg = flameColor(1.0);
          }
        }
      } else {
        static const char32_t kHeat[] = U".:*%#@";
        c.ch = kHeat[std::min(static_cast<int>(tone * 6), 5)];
        c.fg = flameColor(std::min(1.0, tone + 0.2));
        c.defaultBg = true;
        c.defaultFg = style == Style::Mono;
      }
    }
  }
}

void Fireplace::renderSmoke(Frame& out, Style style) const {
  const bool full = style == Style::Full;
  // Clouds: white steam and grey smoke, lit from below by what is left of the fire, and sooty higher up.
  const double lightGrey = 0.55 + 0.45 * glow_;
  for (int y = 0; y < h_; ++y) {
    const double soot = 1.0 - 0.3 * smooth(0.0, 1.0, 1.0 - static_cast<double>(y) / std::max(floorY_, 1));
    for (int x = 0; x < w_; ++x) {
      const double sm = smoke_[idx(x, y)], st = steam_[idx(x, y)];
      if (sm < 0.04 && st < 0.04) continue;
      Cell& c = out.at(x, y);
      const uint32_t h = hash2(x, y + static_cast<int>(time_ * 2));
      // The cloud is not smooth: billows that drift, and a fine grain.
      const double billow = 0.7 + 0.3 * std::sin(x * 0.21 + y * 0.33 - time_ * 0.6) * std::sin(x * 0.13 - y * 0.27 + time_ * 0.4 + 1.0) + 0.1 * std::sin(x * 0.5 + y * 0.7 - time_);
      const double texture = billow * (0.9 + 0.2 * static_cast<double>(h % 64) / 64.0);
      const double amount = std::min(1.0, (sm * 1.4 + st * 1.5) * texture);
      // Steam is white, smoke grey; a cell with both is a light grey.
      const double whiteShare = 1.5 * st / (1.5 * st + sm + 1e-6);
      // (lighter on the billows' tops, darker in their folds)
      const double fold = 0.78 + 0.3 * (0.5 + 0.5 * std::sin(x * 0.29 - y * 0.41 + time_ * 0.5)) * (0.6 + 0.4 * std::sin(x * 0.09 + y * 0.23 - time_ * 0.3));
      const Rgb color = scale(lerp(scale(Rgb{156, 154, 156}, lightGrey * soot), scale(Rgb{246, 248, 252}, 0.62 + 0.38 * lightGrey), whiteShare), fold);
      const double a = smooth(0.06, 0.8, amount) * 0.9;
      if (full) {
        c.bg = lerp(c.bg, color, a);
        c.fg = lerp(c.fg, scale(color, 1.12), a);
      } else {
        c.fg = color;
        c.defaultFg = style == Style::Mono;
      }
      // Thick parts are solid; the thin edges of a cloud are ragged, and show the bricks through.
      if (a > 0.55) {
        c.ch = U' ';
        if (h % 11 == 0) c.ch = whiteShare > 0.5 ? U'o' : U'%';
      } else if (a > 0.25) {
        c.ch = h % 3 == 0 ? U'~' : h % 3 == 1 ? U':' : U'.';
      } else if (c.ch == U' ') {
        c.ch = h % 2 ? U'.' : U' ';
      }
    }
  }
}

void Fireplace::renderAir(Frame& out, Style style) const {
  const bool full = style == Style::Full;
  for (const Spark& s : sparks_) {
    const int x = static_cast<int>(std::lround(s.x)), y = static_cast<int>(std::lround(s.y));
    if (!out.inBounds(x, y)) continue;
    Cell& c = out.at(x, y);
    const double f = s.age / s.life;
    if (s.water) {
      c.fg = Rgb{176, 216, 255};
      c.ch = f < 0.6 ? U'.' : U',';
    } else {
      c.fg = sparkColor(f);
      c.ch = f < 0.25 ? U'*' : f < 0.55 ? U'+' : f < 0.8 ? U'.' : U'`';
      if (full && f < 0.5) c.bg = lerp(c.bg, Rgb{255, 150, 40}, 0.25 * (1 - f * 2));
    }
    c.bold = !s.water && f < 0.4;
    if (!full) {
      c.defaultBg = true;
      c.defaultFg = style == Style::Mono;
    }
  }
  // The splash of water: a curtain of drops that falls from the top of the screen over two thirds of the fire, with a
  // ragged edge, and whitens where it hits.
  if (splashOn_) {
    for (int x = std::max(static_cast<int>(splashX0_), 0); x < std::min(static_cast<int>(splashX1_), w_); ++x) {
      const double end = splashEnd_[static_cast<size_t>(x)];
      const double front = std::min(splashFront(x), end), back = splashBack(x);
      for (int y = static_cast<int>(back); y <= static_cast<int>(front) && y < h_; ++y) {
        const uint32_t g = hash2(x, y + static_cast<int>(time_ * 16));
        if (g % 4 == 0) continue;  // gaps: it is drops, not a sheet
        Cell& c = out.at(x, y);
        const bool leading = front - y < 2.5 || y >= end - 1.5;
        c.ch = leading ? (g % 3 == 0 ? U'*' : U'"') : (g % 3 == 0 ? U'!' : g % 3 == 1 ? U'|' : U':');
        c.fg = leading || g % 5 == 0 ? Rgb{240, 250, 255} : Rgb{150, 205, 250};
        c.bold = true;
        if (full) c.bg = lerp(c.bg, Rgb{64, 112, 176}, leading ? 0.55 : 0.35);
        else {
          c.defaultBg = true;
          c.defaultFg = style == Style::Mono;
        }
      }
    }
  }
  // Air blown into the embers: pale streaks that sweep from the left across the bed, a puff at a time.
  if (air_ > 0.05) {
    static constexpr double kPuffAt[] = {0.0, 2.6, 5.0, 7.3};
    for (double at : kPuffAt) {
      const double u = (blowT_ - at) / 1.6;
      if (u <= 0 || u >= 1) continue;
      const double head = boxL_ + 1 + u * (bedR_ - boxL_ + 6);
      for (int row = 0; row < 3; ++row) {
        const int y = floorY_ - 3 + row;
        for (int k = 0; k < 14; ++k) {
          const int x = static_cast<int>(head) - k - row;
          if (!out.inBounds(x, y) || x < boxL_) continue;
          const uint32_t g = hash2(x, y + static_cast<int>(time_ * 12));
          if (g % 3 == 0) continue;
          Cell& c = out.at(x, y);
          c.ch = k < 2 ? U'>' : g % 2 ? U'-' : U'~';
          c.fg = lerp(Rgb{250, 252, 255}, Rgb{160, 190, 225}, k / 14.0);
          c.bold = k < 4;
          if (!full) {
            c.defaultBg = true;
            c.defaultFg = style == Style::Mono;
          }
        }
      }
    }
  }
}

// ------------------------------------------------------------ the catastrophe ---

void World::pourStep(Entity& e, double /*dt*/) {
  if (!fireplace_ || fireplace_->tiny()) {  // nothing to put out
    e.dead = true;
    return;
  }
  if (!e.struck) {  // the first step: the water comes down
    e.struck = true;
    const double seconds = rng_.range(1.6, 2.4);
    fireplace_->startPour(seconds);
    return;
  }
  // It is over once the water has come down and the flames are back.
  if (!fireplace_->pouring() && fireplace_->wet() <= 0.02) e.dead = true;
}

void World::crumbleStep(Entity& e, double /*dt*/) {
  if (!fireplace_ || fireplace_->tiny()) {  // nothing to burn down
    e.dead = true;
    return;
  }
  if (!e.struck) {  // the first step: the logs start to break
    e.struck = true;
    if (!fireplace_->startCrumble()) e.dead = true;
    return;
  }
  // It is over once the new logs burn in full again.
  if (!fireplace_->crumbling()) e.dead = true;
}

}  // namespace dio
