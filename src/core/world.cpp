/// @file core/world.cpp
/// @brief Simulation, behaviors and scene rendering.

#include "core/world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/shading.h"
#include "core/textutil.h"

namespace dio {

namespace {


// ---------------------------------------------------------------- colors ---

/// Color pool for warm-colored creatures.
constexpr Rgb kWarm[] = {{255, 140, 40}, {255, 200, 60}, {240, 90, 70},
                         {255, 130, 170}, {250, 230, 120}};
/// Color pool for cool-colored creatures.
constexpr Rgb kCool[] = {{70, 200, 230}, {90, 140, 250}, {80, 220, 170},
                         {170, 120, 240}, {120, 230, 120}};

/// Color pool for earth-toned creatures (horses, camels): creams, tans, greys and browns.
constexpr Rgb kEarth[] = {{240, 205, 150}, {228, 231, 238}, {205, 160, 110},
                          {190, 140, 90},  {235, 220, 190}};

/// Random color from the named pool ("warm", "earth", "cool" or any other name for warm and cool).
Rgb pickFromPool(const std::string& pool, Rng& rng) {
  if (pool == "earth") return kEarth[rng.rangeInt(0, 4)];
  const bool warm = pool == "warm" || (pool != "cool" && rng.chance(0.5));
  const auto& set = warm ? kWarm : kCool;
  return set[rng.rangeInt(0, 4)];
}

/// Color a mask character stands for: digits index the entity palette, letters are
/// fixed colors (lower case is darker), anything else is the entity default.
Rgb maskColor(char32_t m, const Entity& e) {
  if (m >= U'1' && m <= U'9') return e.pal[m - U'1'];
  Rgb base;
  switch (m | 0x20) {  // fold to lower case
    case U'w': base = {240, 240, 240}; break;
    case U'k': base = {70, 70, 85}; break;
    case U'r': base = {225, 70, 70}; break;
    case U'g': base = {80, 195, 100}; break;
    case U'b': base = {80, 120, 235}; break;
    case U'c': base = {90, 215, 225}; break;
    case U'y': base = {240, 215, 80}; break;
    case U'm': base = {205, 100, 205}; break;
    case U'o': base = {245, 155, 60}; break;
    case U't': base = {240, 205, 150}; break;
    case U'n': base = {140, 92, 52}; break;
    case U'p': base = {245, 150, 175}; break;
    case U'l': base = {228, 231, 238}; break;
    case U's': base = {214, 176, 112}; break;
    default: return e.fg;
  }
  return (m >= U'a' && m <= U'z') ? scale(base, 0.6) : base;
}

/// True if the entity is shown at the given light.
bool visibleNow(const Entity& e, const Light& l, bool hasCycle) {
  if (!hasCycle) return true;
  if (e.sleepBelow > 0 && l.sun < e.sleepBelow) return false;  // asleep
  if (e.active == Entity::Active::Always) return true;
  return e.active == Entity::Active::Day ? l.sun > 0.35 : l.sun < 0.35;
}

/// Draws one entity into out, shaded for the light, skipping rows from maxRow down and, for
/// something behind a mountain, the cells inside the mountain's outline (hideBelow: first row of the
/// mountain per column).
void blit(Frame& out, const Entity& e, Style style, const Light& l, int maxRow, const std::vector<int>* hideBelow = nullptr) {
  const SpriteFrame& f = e.sprite->frame(e.mirrored, e.frame);
  const int ox = static_cast<int>(std::floor(e.x));
  const int oy = static_cast<int>(std::floor(e.y));
  auto colorOf = [&](char32_t m) {
    const Rgb c = maskColor(m, e);
    return e.glow ? c : shade(c, l);
  };
  const int sh = e.sprite->height(), sw = e.sprite->width();
  for (int r = 0; r < e.height(); ++r) {
    for (int c = 0; c < e.width(); ++c) {
      const int px = ox + c, py = oy + r;
      if (!out.inBounds(px, py) || py >= maxRow) continue;
      if (hideBelow && py >= (*hideBelow)[static_cast<size_t>(px)]) continue;  // behind the mountain
      // A grown entity shows its art enlarged: every cell is taken from the one of the sprite it lies over.
      const int sr = e.growth == 1.0 ? r : std::min(sh - 1, r * sh / e.height()), sc = e.growth == 1.0 ? c : std::min(sw - 1, c * sw / e.width());
      const char32_t ch = f.art[sr][sc], m = f.mask[sr][sc];
      Cell& cell = out.at(px, py);
      if (ch == U' ') {
        if (m == U' ') continue;
        cell.ch = U' ';
        if (m != U'_') {  // solid block: keeps its color unless the style is monochrome
          cell.bg = colorOf(m);
          cell.defaultBg = style == Style::Mono;
        }
      } else {
        cell.ch = ch;
        cell.fg = colorOf(m);
        cell.defaultFg = style == Style::Mono;
        if (e.backing > 0 && style == Style::Full) cell.bg = scale(cell.bg, 1 - e.backing);
        if (e.contrast && style == Style::Full) {  // dark strokes on light backgrounds
          const double lum = (0.2126 * cell.bg.r + 0.7152 * cell.bg.g + 0.0722 * cell.bg.b) / 255.0;
          if (lum > 0.5) cell.fg = scale(cell.fg, 0.32);
        }
      }
    }
  }
}

/// True for the zones that are flying bands.
bool isAirZone(Zone z) { return z == Zone::Sky || z == Zone::Air || z == Zone::LowAir; }

/// Zone named in a sprite's `zone:` header.
Zone parseZone(const std::string& name) {
  static const std::map<std::string, Zone> table = {
      {"meadow", Zone::Meadow}, {"forest", Zone::Forest}, {"woods", Zone::Woods}, {"rock", Zone::Rock},
      {"snow", Zone::Snow},     {"alpine", Zone::Alpine}, {"sky", Zone::Sky},     {"air", Zone::Air},
      {"low-air", Zone::LowAir}};
  auto it = table.find(name);
  return it == table.end() ? Zone::None : it->second;
}

/// True if a place of the zone `actual` belongs to the zone `want`.
bool zoneHolds(Zone want, Zone actual) {
  switch (want) {
    case Zone::Woods: return actual == Zone::Forest || actual == Zone::Meadow;
    case Zone::Alpine: return actual == Zone::Rock || actual == Zone::Snow;
    default: return actual == want;
  }
}

/// A cell of the stream: ripples that drift with the flow, from the bank (t = 0) to the deepest row (t = 1).
Cell riverCell(int x, int y, double t, double time, double flow, Rgb top, Rgb deep) {
  Cell c;
  c.bg = lerp(top, deep, t);
  const double f = time * flow;
  const double v = std::sin(x * 0.6 - f + y * 1.7) + 0.5 * std::sin(x * 0.23 - f * 0.6);
  c.ch = v > 0.8 ? U'~' : v > 0.2 ? U'-' : (hash2(x, y) % 9 == 0 ? U'.' : U' ');
  c.fg = scale(c.bg, 1.9);
  return c;
}

// -------------------------------------------------------------- behaviors ---
// Named in a sprite's `behaviors:` header. Order matters (seek_food before swim).

/// Horizontal travel; leaves the world when fully past the edge it is heading for.
void swim(Entity& e, World& w, double dt) {
  e.x += e.vx * dt;
  if ((e.vx > 0 && e.x > w.width()) || (e.vx < 0 && e.x + e.width() < 0)) e.dead = true;
}

/// Free flight in both axes (meteors, birds).
void fly(Entity& e, World& w, double dt) {
  e.x += e.vx * dt;
  e.y += e.vy * dt;
  if ((e.vx > 0 && e.x > w.width()) || (e.vx < 0 && e.x + e.width() < 0) ||
      (e.vy > 0 && e.y > w.height()) || (e.vy < 0 && e.y + e.height() < 0))
    e.dead = true;
}

/// Gentle vertical bobbing around the starting row.
void bob(Entity& e, World&, double) {
  e.y = e.anchorY + e.bobAmp * std::sin(e.age * e.bobFreq + e.phase);
}

/// Rises and disappears at the surface (bubbles).
void rise(Entity& e, World& w, double dt) {
  e.y += e.vy * dt;
  if (e.y <= w.surfaceY() + 1) e.dead = true;
}

/// Falls, drifts a little, then lies on the ground for a while before vanishing.
void sink(Entity& e, World& w, double dt) {
  e.x += 0.7 * std::sin(e.age * 1.6 + e.phase) * dt;
  e.y += e.vy * dt;
  if (e.y >= w.seabedY() - 1) {
    e.y = w.seabedY() - 1;
    e.vy = 0;
    if (e.ttl < 0) e.ttl = e.age + 10;
  }
}

/// Like swim, but the feet follow the ground: walkers dip into craters.
void walk(Entity& e, World& w, double dt) {
  swim(e, w, dt);
  e.y = e.anchorY + w.craterRows(static_cast<int>(std::floor(e.x + e.width() / 2.0)));
}

/// Thrown debris and dust: falls under the scene's gravity, gone once it lands.
void ballistic(Entity& e, World& w, double dt) {
  e.vy += w.gravity() * dt;
  e.x += e.vx * dt;
  e.y += e.vy * dt;
  if (e.vy > 0 && e.y >= w.seabedY() - 1) e.dead = true;
}

/// Streaks down and strikes the ground at the column of its head.
void meteorite(Entity& e, World& w, double dt) {
  e.x += e.vx * dt;
  e.y += e.vy * dt;
  if (e.y + e.height() >= w.seabedY()) {
    w.impactAt(e.movingRight() ? e.x + e.width() - 1 : e.x);
    e.dead = true;
  }
}

/// Drifts like swim, with an organic wobble on top (butterflies, fireflies, birds).
void wander(Entity& e, World& w, double dt) {
  e.x += 2.0 * std::sin(e.age * 1.7 + e.phase) * dt;
  swim(e, w, dt);
  e.y = e.anchorY + e.bobAmp * std::sin(e.age * e.bobFreq + e.phase) + 0.6 * std::sin(e.age * 2.9 + e.phase * 2);
}

/// Moves in hops: it rests, then jumps forward in an arc, and repeats.
void hop(Entity& e, World& w, double dt) {
  constexpr double kAirborne = 0.4;  // share of the cycle spent in the air
  const double cycle = std::fmod(e.age + e.phase, e.hopPeriod) / e.hopPeriod;
  double lift = 0;
  if (cycle < kAirborne) {
    e.x += e.vx * dt / kAirborne;  // all the travel happens in the air, so the average speed is vx
    lift = e.hopHeight * std::sin(3.14159265358979 * cycle / kAirborne);
  }
  if ((e.vx > 0 && e.x > w.width()) || (e.vx < 0 && e.x + e.width() < 0)) e.dead = true;
  e.y = e.anchorY + w.craterRows(static_cast<int>(std::floor(e.x + e.width() / 2.0))) - lift;
}

/// A raindrop: falls to the row chosen for it, makes a splash there and is gone.
void rain(Entity& e, World& w, double dt) {
  e.x += e.vx * dt;
  e.y += e.vy * dt;
  if (e.y >= e.anchorY) {
    e.dead = true;
    w.spawnEffect("splash", e.x, e.anchorY, 1, 0, 0);
  } else if (e.x < -3 || e.x > w.width() + 3) {
    e.dead = true;
  }
}

/// Now and then releases a bubble from the mouth.
void emitBubbles(Entity& e, World& w, double dt) {
  if (!w.rng().chance(e.bubbleRate * dt)) return;
  const double bx = e.movingRight() ? e.x + e.width() : e.x - 1;
  w.spawnEffect("bubble", bx, e.y + e.height() / 2, e.z - 1, 0, -3.5);
}

/// Turn towards the closest food flake, swim to it and eat it.
void seekFood(Entity& e, World& w, double dt) {
  const bool right = e.movingRight();
  Entity* f = w.nearest("food", e.x + e.width() / 2.0, e.y + e.height() / 2.0, 45);
  if (!f) return;
  const double mouthX = right ? e.x + e.width() - 1 : e.x;
  const double mouthY = e.y + e.mouthRow;
  const double dx = f->x - mouthX, dy = f->y - mouthY;
  if (std::fabs(dx) <= 1.5 && std::fabs(dy) <= 1.0) {
    f->dead = true;
    w.noteFoodEaten(mouthX, mouthY, e.z);
    return;
  }
  if (std::fabs(dx) > 1.5 && (dx > 0) != right && e.vx != 0) {
    e.vx = -e.vx;
    e.mirrored = !e.mirrored;
  }
  const double step = std::min(std::fabs(dy), 4.0 * dt);
  e.y += dy > 0 ? step : -step;
}

/// Eats any "prey" whose bounding box the mouth touches.
void hunt(Entity& e, World& w, double) {
  const double mx = e.movingRight() ? e.x + e.width() - 1 : e.x;
  const double my = e.y + e.mouthRow;
  for (auto& other : w.entities()) {
    if (other->dead || other->tag != "prey" || w.isAsleep(*other)) continue;
    const bool inside = mx >= other->x - 1 && mx <= other->x + other->width() &&
                        my >= other->y - 0.5 && my <= other->y + other->height();
    if (!inside) continue;
    other->dead = true;
    w.noteEaten();
    w.spawnEffect(e.huntEffect, mx - 1, my - 1, e.z - 1, 0, 0);
    ++e.kills;
    e.pauseLeft = e.feastTime;  // stays put for a while to eat
  }
}

/// Kicks up a puff of dust behind its feet now and then (galloping horses).
void emitDust(Entity& e, World& w, double dt) {
  if (!w.rng().chance(e.dustRate * dt)) return;
  const double behind = e.movingRight() ? e.x - 1 : e.x + e.width();
  w.spawnEffect("sandpuff", behind, e.y + e.height() - 1, e.z + 1, -e.vx * 0.15, -w.rng().range(0.5, 1.5));
}

/// A catastrophe: crosses the scene and, when it is the given way across, strikes once: it wipes
/// out what its header names (`wipes:`), may light up the screen, bring rain and drop a bolt.
void catastrophe(Entity& e, World& w, double dt) {
  // Where it strikes: the middle (sweep), or the front, the side it moves towards (devour).
  auto point = [&] { return e.strikeMode == Entity::StrikeMode::Devour ? (e.vx > 0 ? e.x + e.width() : e.x) : e.x + e.width() / 2.0; };
  if (e.strikeMode != Entity::StrikeMode::Centre && !e.hasLastPoint) {
    e.lastPoint = point();
    e.hasLastPoint = true;
  }
  e.x += e.vx * dt;
  if ((e.vx > 0 && e.x > w.width()) || (e.vx < 0 && e.x + e.width() < 0)) e.dead = true;
  if (e.strikeMode != Entity::StrikeMode::Centre) {  // takes each victim as it passes it
    const double now = point();
    const bool devour = e.strikeMode == Entity::StrikeMode::Devour;  // it only takes what is in its way
    if (devour && e.strikeReach > 0) w.lash(e);
    if (e.strikeAround) return;  // it takes only what its tentacles reach
    // A cell of leeway each way, so that a victim walking towards it is not stepped over.
    const size_t taken = w.wipeOut(e.wipes, e.strikeEffect, &e, std::min(e.lastPoint, now) - 1, std::max(e.lastPoint, now) + 1,
                                   devour);
    if (devour) w.noteCrushed(taken, now, e.y + e.height() / 2.0, e.z);
    e.lastPoint = now;
    if (taken > 0) {
      if (e.flashTime > 0) w.flash(e.flashTime, now);
      e.struck = true;
    }
    return;
  }
  if (e.struck) return;
  const double middle = e.x + e.width() / 2.0;
  const double progress = e.vx > 0 ? middle / w.width() : 1.0 - middle / w.width();
  if (progress < e.strikeAt) return;
  e.struck = true;
  if (e.stormTime > 0) w.startRain(e.stormTime);
  if (!e.strikeSprite.empty()) {  // a bolt from the sky to the ground right below it
    if (Entity* bolt = w.spawnEffect(e.strikeSprite, middle, 0, e.z - 1, 0, 0)) {
      bolt->x = middle - bolt->width() / 2.0;
      bolt->y = w.seabedY() - bolt->height();
    }
  }
  w.wipeOut(e.wipes, e.strikeEffect, &e);
  if (e.flashTime > 0) w.flash(e.flashTime, middle);
}

/// Hunts the closest prey in sight: turns towards it, changes lane to line up with it and closes
/// in. It gives up chasing after its first kill (see hunt).
void chase(Entity& e, World& w, double dt) {
  if (e.kills > 0) return;
  Entity* prey = w.nearest("prey", e.x + e.width() / 2.0, e.y + e.height() / 2.0, 70);
  if (!prey) return;
  const double dx = (prey->x + prey->width() / 2.0) - (e.x + e.width() / 2.0);
  if (std::fabs(dx) > 2 && (dx > 0) != e.movingRight() && e.vx != 0) {  // turn round
    e.vx = -e.vx;
    e.mirrored = !e.mirrored;
  }
  const double lane = prey->anchorY + prey->height() - e.height();  // feet on the prey's row
  e.anchorY += std::clamp(lane - e.anchorY, -3.0 * dt, 3.0 * dt);
}

/// A tornado: crosses the scene weaving a little, whirls sand up from its foot and throws every
/// animal it meets into the air. Scenery that does not move and sleeping animals are left alone.
/// A creature that swallows tornadoes (the sandworm) is not thrown: it swallows the funnel instead,
/// which is gone, and grows by it.
void twister(Entity& e, World& w, double dt) {
  e.x += (e.vx + 1.8 * std::sin(e.age * 1.3 + e.phase)) * dt;
  if ((e.vx > 0 && e.x > w.width()) || (e.vx < 0 && e.x + e.width() < 0)) e.dead = true;
  for (auto& other : w.entities()) {
    Entity& o = *other;
    if (&o == &e || o.dead || o.flung || !o.grounded || o.vx == 0 || o.tag == "tornado") continue;
    const bool eater = !o.swallows.empty() && o.swallows == e.tag;
    if (!eater && w.isAsleep(o)) continue;
    const double overlap = std::min(o.x + o.width(), e.x + e.width() - 1.0) - std::max(o.x, e.x + 1.0);
    if (overlap <= 0 || o.y + o.height() <= e.y) continue;  // not in the funnel's path
    if (eater) {  // swallowed whole: the funnel is gone in a burst of sand and the eater is bigger for it
      o.grow(o.swallowGrowth);
      w.noteSwallowed();
      for (int i = 0; i < 8; ++i) {
        const double x = e.x + w.rng().range(0, e.width());
        const double vx = w.rng().range(-6, 6);
        const double vy = -w.rng().range(2, 8);
        w.spawnEffect("sandspray", x, e.y + e.height() - 1, o.z - 1, vx, vy);
      }
      e.dead = true;
      return;
    }
    // Up and away: the rise is a random height up to most of the sky, the sideways kick spins it out.
    const double rise = w.rng().range(5.0, std::max(6.0, std::min(16.0, w.height() * 0.6)));
    o.flungVx = o.vx;
    o.vx = w.rng().range(-9, 9);
    o.vy = -std::sqrt(2 * w.gravity() * rise);
    o.flung = true;
    for (int i = 0; i < 4; ++i) {
      const double x = o.x + w.rng().range(0, o.width());
      const double vx = w.rng().range(-5, 5);
      const double vy = -w.rng().range(2, 6);
      w.spawnEffect("sandspray", x, o.y + o.height() - 1, o.z - 1, vx, vy);
    }
  }
  if (w.rng().chance(16 * dt)) {
    const double foot = e.x + e.width() / 2.0 + w.rng().range(-2, 2);
    const double vx = w.rng().range(-7, 7);
    const double vy = -w.rng().range(3, 9);
    w.spawnEffect("sandspray", foot, e.y + e.height() - 1, e.z - 1, vx, vy);
  }
}

/// A pond shaped for this occasion, of the same kind as `base` (an oasis sprite: rows of solid water-colored blocks whose
/// ripples run across the frames). Its width is the authored one give or take a few cells, and its outline is not a
/// rectangle: a rounded one, each side a little different, leaning one way (like a kidney) and now and then with a bay in
/// one bank. The ripples are the authored stripes, cut to the outline.
std::shared_ptr<const Sprite> pondOfShape(const Sprite& base, Rng& rng) {
  const int rows = base.height();
  const int authored = base.width();
  const int shrink = rng.rangeInt(-3, 2);
  const int grow = rng.rangeInt(0, 3);
  const int width = std::max(authored + shrink + grow, 10);
  const double lean = rng.range(-0.14, 0.14) * width;   // how far the top bank lies to one side of the bottom one
  const bool bay = rng.chance(0.5);
  const int bayRow = rng.rangeInt(0, std::max(rows - 1, 0));
  const bool bayLeft = rng.chance(0.5);
  const int bayDepth = rng.rangeInt(2, std::max(3, width / 5));
  std::vector<int> left(static_cast<size_t>(rows)), right(static_cast<size_t>(rows));
  const double mid = (rows - 1) / 2.0;
  for (int r = 0; r < rows; ++r) {
    const double t = std::fabs(r - mid) / (mid + 0.8);
    const double round = 0.5 * width * (1.0 - std::sqrt(std::max(0.0, 1.0 - t * t)));  // an ellipse's inset
    const double wobbleL = rng.range(0.0, 0.08 * width + 1.0);
    const double wobbleR = rng.range(0.0, 0.08 * width + 1.0);
    const double tilt = mid > 0 ? lean * (mid - r) / mid * 0.5 : 0.0;
    int l = static_cast<int>(std::lround(round + wobbleL + std::max(tilt, 0.0)));
    int rt = static_cast<int>(std::lround(round + wobbleR + std::max(-tilt, 0.0)));
    if (bay && r == bayRow) (bayLeft ? l : rt) += bayDepth;
    left[static_cast<size_t>(r)] = l;
    right[static_cast<size_t>(r)] = rt;
  }
  // Never thinner than a third of the width (two thirds in the middle row), so it stays a pond.
  for (int r = 0; r < rows; ++r) {
    const int most = width - std::max(4, (std::fabs(r - mid) < 0.6 ? 2 * width / 3 : width / 3));
    const int sum = left[static_cast<size_t>(r)] + right[static_cast<size_t>(r)];
    if (sum > most) {
      const double k = static_cast<double>(most) / sum;
      left[static_cast<size_t>(r)] = static_cast<int>(left[static_cast<size_t>(r)] * k);
      right[static_cast<size_t>(r)] = static_cast<int>(right[static_cast<size_t>(r)] * k);
    }
  }
  std::vector<SpriteFrame> frames;
  for (size_t k = 0; k < base.frameCount(); ++k) {
    const SpriteFrame& src = base.frame(false, k);
    SpriteFrame f;
    for (int r = 0; r < rows; ++r) {
      std::u32string art(static_cast<size_t>(width), U' '), mask(static_cast<size_t>(width), U' ');
      const std::u32string& stripes = src.mask[static_cast<size_t>(r)];
      for (int c = left[static_cast<size_t>(r)]; c < width - right[static_cast<size_t>(r)]; ++c) {
        mask[static_cast<size_t>(c)] = stripes.empty() ? U'c' : stripes[static_cast<size_t>(c) % stripes.size()];
      }
      f.art.push_back(std::move(art));
      f.mask.push_back(std::move(mask));
    }
    frames.push_back(std::move(f));
  }
  return Sprite::fromFrames(base.name(), std::move(frames), base.props());
}

/// A tornado of the same kind as `base` (its header: speed, color, behavior...) but `rows` tall, for a scene of any height.
/// The shape is the authored one scaled up: a funnel that is 13 cells wide at the top for 9 rows and 0.6 cells wider for
/// every row more, narrowing to a two-cell stem in the bottom row, with a `\` and a `/` for its edges and the
/// diagonal stripes of `~=-:.,` inside, which the frames shift along so that it seems to spin.
std::shared_ptr<const Sprite> tornadoOfHeight(const Sprite& base, int rows) {
  static const std::u32string kStripes = U"~=-:.,";
  rows = std::max(rows, 3);
  const int top = std::max(static_cast<int>(std::lround(13.0 + 0.6 * (rows - 9))), 6);  // 13 cells for the authored 9 rows, then ever less wide for its height
  std::vector<SpriteFrame> frames;
  const int kFrames = 3;
  for (int k = 0; k < kFrames; ++k) {
    SpriteFrame f;
    for (int i = 0; i < rows; ++i) {
      std::u32string row(static_cast<size_t>(top), U' ');
      if (i == rows - 1) {  // the stem
        row[static_cast<size_t>(top / 2 - 1)] = U'|';
        row[static_cast<size_t>(top / 2)] = U'|';
      } else {
        const double u = rows > 2 ? static_cast<double>(i) / (rows - 1) : 0.0;
        const int width = std::max(3, static_cast<int>(std::lround(top - (top - 3) * std::pow(u, 1.1))));
        const int left = (top - width) / 2;
        for (int c = 0; c < width; ++c) row[static_cast<size_t>(left + c)] = kStripes[static_cast<size_t>((c + i + 2 * k) % 6)];
        row[static_cast<size_t>(left)] = U'\\';
        row[static_cast<size_t>(left + width - 1)] = U'/';
      }
      f.art.push_back(std::move(row));
      f.mask.push_back(std::u32string(static_cast<size_t>(top), U' '));
    }
    frames.push_back(std::move(f));
  }
  return Sprite::fromFrames(base.name(), std::move(frames), base.props());
}

/// Walks along a ledge of its mountain zone, in hops if the sprite has a `hop-period`. It turns
/// round where the zone ends (or the mountain: it never walks into the sky), and now and then
/// climbs or drops to another ledge.
void ledge(Entity& e, World& w, double dt) {
  constexpr double kAirborne = 0.4;  // share of a hop cycle spent in the air
  const double before = e.x;
  double lift = 0;
  if (e.hops) {
    const double cycle = std::fmod(e.age + e.phase, e.hopPeriod) / e.hopPeriod;
    if (cycle < kAirborne) {
      e.x += e.vx * dt / kAirborne;  // all the travel happens in the air, so the average speed is vx
      lift = e.hopHeight * std::sin(3.14159265358979 * cycle / kAirborne);
    }
  } else {
    e.x += e.vx * dt;
  }
  if (e.laneTarget >= 0) {
    const double d = e.laneTarget - e.anchorY, step = 1.6 * dt;
    if (std::fabs(d) <= step) { e.anchorY = e.laneTarget; e.laneTarget = -1; }
    else e.anchorY += d > 0 ? step : -step;
  } else if (w.rng().chance(0.06 * dt)) {
    w.pickLane(e);
  }
  if (!w.fits(e, e.x, e.anchorY)) {  // the end of its ground: turn round and look for another ledge
    e.x = before;
    e.vx = -e.vx;
    e.mirrored = !e.mirrored;
    e.laneTarget = -1;
    if (!w.fits(e, e.x, e.anchorY)) w.placeInZone(e, true, false, e.movingRight());
  }
  if ((e.vx > 0 && e.x > w.width()) || (e.vx < 0 && e.x + e.width() < 0)) e.dead = true;
  e.y = e.anchorY - lift;
  e.z = w.depthFor(e.anchorY + e.height());
}

/// Flies on across the scene while it soars up and down within its band, now and then diving
/// deep (eagles). The frames are: wings up, wings down, gliding, diving.
void soar(Entity& e, World& w, double dt) {
  swim(e, w, dt);
  const double span = std::max(e.rowHi - e.rowLo, 0.0);
  const double a = std::sin(e.age * 0.31 + e.phase), b = std::sin(e.age * 0.12 + 2 * e.phase);
  const double y = e.rowLo + span * std::pow(0.5 + 0.5 * (0.6 * a + 0.4 * b), 1.7);
  const bool diving = e.age > 3 * dt && (y - e.y) / dt > 2.0;
  e.y = e.anchorY = y;
  e.frame = diving ? 3 : std::sin(e.age * 2.2) > 0.4 ? 2 : std::fmod(e.age * 2.0, 1.0) < 0.5 ? 0 : 1;
}

/// A fire engine: drives to the burning building, parks and sprays (see World::engineStep).
void engine(Entity& e, World& w, double dt) { w.engineStep(e, dt); }

/// A vehicle of the city: drives along the main road, may turn into a side street (see World::driveStep).
void drive(Entity& e, World& w, double dt) { w.driveStep(e, dt); }

/// A train: runs along the railway and stops at the station (see World::trainStep).
void train(Entity& e, World& w, double dt) { w.trainStep(e, dt); }

/// A passenger who has got off a train: walks to the station and leaves it by the stairs (see World::commuteStep).
void commute(Entity& e, World& w, double dt) { w.commuteStep(e, dt); }

/// A fire in the city: the skyscraper burns, then is renovated (see World::blazeStep).
void blaze(Entity& e, World& w, double dt) { w.blazeStep(e, dt); }

/// Water splashed onto the fire of a fireplace (see World::pourStep).
void pour(Entity& e, World& w, double dt) { w.pourStep(e, dt); }
/// The burning down of the fireplace's logs and the new fire (see World::crumbleStep).
void crumble(Entity& e, World& w, double dt) { w.crumbleStep(e, dt); }

/// The leaking submarine (see World::leakStep).
void leak(Entity& e, World& w, double dt) { w.leakStep(e, dt); }

/// The big meteor (see World::asteroidStep).
void asteroid(Entity& e, World& w, double dt) { w.asteroidStep(e, dt); }

/// The monster fight (see World::clashStep).
void clash(Entity& e, World& w, double dt) { w.clashStep(e, dt); }

/// The yeti (see World::maulStep).
void maul(Entity& e, World& w, double dt) { w.maulStep(e, dt); }

/// The poachers' helicopter (see World::poachStep).
void poach(Entity& e, World& w, double dt) { w.poachStep(e, dt); }

/// The flood (see World::floodStep).
void flood(Entity& e, World& w, double dt) { w.floodStep(e, dt); }

/// The avalanche: the powder cloud at the head of the slide (see World::slideStep).
void avalanche(Entity& e, World& w, double dt) { w.slideStep(e, dt); }

/// Behavior function for a name used in a sprite header, or nullptr.
BehaviorFn findBehavior(const std::string& name) {
  static const std::map<std::string, BehaviorFn> table = {
      {"swim", swim},   {"fly", fly},           {"bob", bob},       {"rise", rise},
      {"sink", sink},   {"emit_bubbles", emitBubbles}, {"seek_food", seekFood}, {"hunt", hunt},
      {"walk", walk},   {"ballistic", ballistic},      {"meteorite", meteorite},
      {"wander", wander}, {"hop", hop},                {"rain", rain},
      {"chase", chase},   {"twister", twister},        {"emit_dust", emitDust},
      {"catastrophe", catastrophe}, {"ledge", ledge},      {"soar", soar},
      {"avalanche", avalanche}, {"blaze", blaze}, {"pour", pour}, {"crumble", crumble}, {"drive", drive}, {"engine", engine}, {"train", train}, {"commute", commute},
      {"leak", leak}, {"flood", flood}, {"poach", poach}, {"maul", maul}, {"clash", clash}, {"asteroid", asteroid}};
  auto it = table.find(name);
  return it == table.end() ? nullptr : it->second;
}

/// Advances the animation clock and picks the current frame.
void animate(Entity& e, double dt) {
  const size_t n = e.sprite->frameCount();
  if (e.fps <= 0 || n < 2) return;
  const double period = 1.0 / e.fps;
  e.clock += dt;
  while (e.clock >= period) {
    e.clock -= period;
    if (!e.loop && e.frame + 1 >= n) {
      if (e.dieAfterAnim) e.dead = true;
      continue;
    }
    ++e.frame;
  }
  e.frame = e.loop ? e.frame % n : std::min(e.frame, n - 1);
}

/// Everything a sprite's header can configure on an entity.
void applyProps(Entity& e, const Props& p, Rng& rng) {
  e.tag = p.str("tag");
  e.facesRight = p.str("facing", "right") == "right";
  e.fps = p.num("fps", 0);
  e.loop = p.str("loop", "yes") != "no";
  e.dieAfterAnim = p.str("die-after-animation", "no") == "yes";
  e.fg = p.color("color", {200, 210, 220});
  e.bubbleRate = p.num("bubble-rate", 0.15);
  e.bobAmp = p.num("bob-amplitude", 1.5);
  e.bobFreq = p.num("bob-frequency", 1.0);
  e.mouthRow = static_cast<int>(p.num("mouth-row", e.height() / 2));
  e.glow = p.str("glow", "no") == "yes";
  const std::string active = p.str("active", "always");
  e.active = active == "day" ? Entity::Active::Day : active == "night" ? Entity::Active::Night : Entity::Active::Always;
  e.huntEffect = p.str("hunt-effect", "splat");
  e.feastTime = p.num("feast-time", 0);
  e.dustRate = p.num("dust-rate", 3.0);
  e.contrast = p.str("contrast", "no") == "yes";
  e.life = p.str("life", "no") == "yes";
  e.strikeAt = std::clamp(p.num("strike-at", 0.5), 0.0, 1.0);
  e.strikeReach = std::max(p.num("strike-reach", 0), 0.0);
  e.turnChance = std::clamp(p.num("turns", 0), 0.0, 1.0);
  e.strikeAround = p.str("strike-aim", "ahead") == "around";
  e.strikeLashes = std::clamp(static_cast<int>(p.num("strike-lashes", 1)), 1, 8);
  e.lashColor = p.color("lash-color", e.lashColor);
  e.lashShot = p.str("lash-shot", "no") == "yes";
  e.wipes = p.str("wipes", "life");
  e.swallows = p.str("swallows");
  e.swallowGrowth = std::max(p.num("swallow-growth", 0.25), 0.0);
  e.maxGrowth = std::max(p.num("max-growth", 2.0), 1.0);
  const std::string mode = p.str("strike-mode", "centre");
  e.strikeMode = mode == "sweep" ? Entity::StrikeMode::Sweep : mode == "devour" ? Entity::StrikeMode::Devour : Entity::StrikeMode::Centre;
  e.strikeEffect = p.str("strike-effect", "flash");
  e.strikeSprite = p.str("strike-sprite");
  e.flashTime = p.num("screen-flash", 0);
  e.stormTime = p.num("storm-rain", 0);
  e.hopPeriod = std::max(p.num("hop-period", 1.2), 0.1);
  e.hopHeight = p.num("hop-height", 1.5);
  e.phase = rng.range(0, 6.28);
  e.zone = parseZone(p.str("zone"));
  e.hops = p.has("hop-period");
  e.grounded = p.str("habitat", "medium") == "ground";
  e.destructible = p.str("destructible", "yes") != "no";
  e.backing = std::clamp(p.num("backing", 0.0), 0.0, 1.0);
  if (p.has("ttl")) {
    const auto r = p.range("ttl", {0, 0});
    e.ttl = rng.range(r.first, r.second);
  }
  if (p.str("random-frame") == "yes" && e.sprite->frameCount() > 1) {
    e.frame = rng.rangeInt(0, static_cast<int>(e.sprite->frameCount()) - 1);
  }
  const std::string pool = p.str("pool", "any");
  for (auto& c : e.pal) c = pickFromPool(pool, rng);
  for (const auto& b : p.list("behaviors")) {
    if (BehaviorFn fn = findBehavior(b)) e.behaviors.push_back(fn);
  }
}

}  // namespace

// ------------------------------------------------------------------ World ---

World::World(const AssetPack& pack, std::shared_ptr<const SceneDef> scene, int width, int height,
             uint64_t seed)
    : pack_(&pack),
      scene_(std::move(scene)),
      w_(std::max(width, 1)),
      h_(std::max(height, 1)),
      seed_(seed),
      rng_(seed) {
  const SceneDef& sc = *scene_;
  const int groundRows = std::clamp(sc.groundRows, 1, std::max(h_ / 4, 1));
  seabedY_ = std::max(h_ - groundRows, 1);
  // The river takes at most half of the ground, so there is always some bank left.
  riverRows_ = std::clamp(sc.riverRows, 0, groundRows / 2);
  riverTopY_ = h_ - riverRows_;
  mud_.assign(static_cast<size_t>(std::max(w_, 0)), 0.0f);
  if (!sc.hasMedium || sc.skyFraction >= 1.0) {
    surfaceY_ = seabedY_;
  } else {
    surfaceY_ = std::clamp(static_cast<int>(h_ * sc.skyFraction), sc.skyRowsMin, sc.skyRowsMax);
    if (surfaceY_ >= seabedY_) surfaceY_ = std::max(seabedY_ - 1, 0);
  }
  hasMedium_ = sc.hasMedium && surfaceY_ < seabedY_;
  if (sc.mountains) buildTerrain();
  if (sc.city) {
    placeAvenues();  // first: the front row of buildings and the shops and trees keep clear of them
    buildCity();
  }
  eventTimer_ = rng_.range(sc.eventFirst.first, sc.eventFirst.second);
  rareTimer_ = sc.rare.empty() ? -1.0 : rng_.range(sc.rareFirst.first, sc.rareFirst.second);
  crater_.assign(static_cast<size_t>(w_), 0.0);
  phase_ = std::fmod(sc.startHour / 24.0, 1.0);
  if (sc.fireplace) {
    fireplace_ = std::make_unique<Fireplace>(w_, h_, seed);
    fireplace_->step(0, light().sun);  // the first picture is of a fire that has been burning for a while
  }
  populate();
}

double World::areaFor(const std::string& habitat) const {
  if (habitat == "sky") return static_cast<double>(w_) * surfaceY_;
  if (habitat == "ground") return static_cast<double>(w_) * std::max(riverTopY_ - seabedY_, 1);
  if (habitat == "river") return static_cast<double>(w_) * riverRows_;
  if (habitat == "rail") return railY_ >= 0 ? static_cast<double>(w_) : 0.0;
  if (habitat == "surface") return w_;
  return static_cast<double>(w_) * std::max(seabedY_ - surfaceY_ - 1, 0);  // medium
}

void World::populate() {
  for (const auto& pop : scene_->population) {
    const bool perCells = pop.kind == SceneDef::Population::Kind::PerCells;
    const bool perCols = pop.kind == SceneDef::Population::Kind::PerCols;
    double want;
    if (pop.sprite == "@seaweed") {
      if (!hasMedium_) continue;
      want = perCols ? w_ / pop.n : pop.n;
      int n = static_cast<int>(want);
      if (perCols && rng_.chance(want - n)) ++n;
      for (int i = 0; i < n; ++i) spawnSeaweed();
      continue;
    }
    auto sprite = pack_->find(pop.sprite);
    if (!sprite) continue;
    const std::string habitat = sprite->props().str("habitat", "medium");
    if ((habitat == "medium" && !hasMedium_) || (habitat == "river" && riverRows_ == 0) ||
        (habitat == "rail" && railY_ < 0)) {
      continue;
    }
    want = perCells ? areaFor(habitat) / pop.n : perCols ? w_ / pop.n : pop.n;
    int n = static_cast<int>(want);
    if (pop.kind != SceneDef::Population::Kind::Count && rng_.chance(want - n)) ++n;
    // A `herd` sprite is spawned in groups (n counts groups, not animals).
    const bool herded = sprite->props().has("herd");
    for (int i = 0; i < n; ++i) {
      if (herded) spawnHerd(sprite);
      else spawnCreature(sprite, true);
    }
  }
  decorAnchor_ = {};
  for (const auto& d : scene_->decor) spawnDecor(d);
  flushIncoming();
  if (scene_->city) placeCrossings();  // after the station: one of them lies at its foot
}

double World::habitatY(const Props& p, int spriteHeight) {
  if (p.has("row")) {  // pinned to a row; negative counts from the bottom
    const double row = p.num("row", 0);
    return row >= 0 ? row : h_ + row;
  }
  const std::string habitat = p.str("habitat", "medium");
  if (habitat == "ground") return seabedY_ - spriteHeight;
  if (habitat == "rail") return railY_ - spriteHeight;  // on the elevated railway
  if (habitat == "river") return rng_.rangeInt(riverTopY_, std::max(h_ - spriteHeight, riverTopY_));
  if (habitat == "surface") return surfaceY_ - p.num("anchor-row", spriteHeight - 1);
  if (habitat == "sky") {
    if (p.has("altitude")) {  // hovering within a few rows above the ground
      return std::max(surfaceY_ - spriteHeight - rng_.rangeInt(0, static_cast<int>(p.num("altitude", 0))), 0);
    }
    return rng_.rangeInt(0, std::max(surfaceY_ - spriteHeight, 0));
  }
  const int lo = surfaceY_ + 2;
  return rng_.rangeInt(lo, std::max(seabedY_ - spriteHeight, lo));
}

void World::spawnHerd(const std::shared_ptr<const Sprite>& sprite) {
  const Props& p = sprite->props();
  const auto [lo, hi] = p.range("herd", {2, 4});
  const int members = rng_.rangeInt(static_cast<int>(lo), static_cast<int>(hi));
  const double spacing = p.num("herd-spacing", 4.0);
  const double leader = rng_.range(-sprite->width(), w_);
  Placement where;
  where.dir = rng_.chance(0.5) ? 1 : -1;
  where.hasX = true;
  for (int i = 0; i < members; ++i) {
    where.x = leader - where.dir * i * spacing + rng_.range(-1.5, 1.5);  // strung out behind the leader
    where.speedMul = rng_.range(0.92, 1.08);
    spawnCreature(sprite, true, false, &where);
  }
}

void World::spawnCreature(const std::shared_ptr<const Sprite>& sprite, bool initial, bool event,
                          const Placement* where) {
  const Props& p = sprite->props();
  if (p.str("habitat", "medium") == "rail" && railY_ < 0) return;  // no railway on this screen
  // Rush-hour traffic: a vehicle only joins the street with the chance the traffic level gives, and
  // otherwise tries again a few seconds later, so the street fills and empties with the day.
  if (!event && p.str("rush", "no") == "yes" && scene_->dayNight && !rng_.chance(trafficLevel())) {
    restock_.push_back({rng_.range(2.0, 7.0), [sprite](World& w) { w.spawnCreature(sprite, false); }});
    return;
  }
  auto e = std::make_unique<Entity>();
  e->sprite = sprite;
  applyProps(*e, p, rng_);
  e->isEvent = event;

  const auto [vmin, vmax] = p.range("speed", {4, 8});
  const double speed = rng_.range(vmin, vmax) * (where ? where->speedMul : 1.0);
  const bool coin = rng_.chance(0.5);
  const bool right = (where && where->dir != 0) ? where->dir > 0 : coin;
  e->vx = right ? speed : -speed;
  e->vy = std::fabs(e->vx) * p.num("slope", 0);  // diagonal flyers move downwards
  e->mirrored = right != e->facesRight;

  const auto [zmin, zmax] = p.range("depth", {5, 15});
  e->z = rng_.rangeInt(static_cast<int>(zmin), static_cast<int>(zmax));
  e->y = e->anchorY = habitatY(p, e->height());

  // Ground sprites with `lanes: N` stand N rows deep on the bank; lanes further
  // forward are drawn in front, so crowds of trees and animals get some depth.
  const int lanes = static_cast<int>(p.num("lanes", 1));
  if (lanes > 1 && p.str("habitat", "medium") == "ground") {
    const int bank = (riverRows_ > 0 ? riverTopY_ : h_) - seabedY_;
    const int usable = std::min(lanes, std::max(bank, 1));
    const int lane = rng_.rangeInt(0, usable - 1);
    e->y += lane;
    e->anchorY = e->y;
    if (usable > 1) e->z = static_cast<int>(zmax) - lane * static_cast<int>(zmax - zmin) / (usable - 1);
  }

  // `feet-rows: a..b` puts a ground sprite's feet on those ground rows (0 = the first; negative counts
  // from the bottom, -1 is the last), and with `traffic: yes` the vehicles keep to their side of the
  // road: the lower rows of the range for what moves right, the upper rows for what moves left.
  if (p.has("feet-rows") && p.str("habitat", "medium") == "ground") {
    const int rows = std::max(h_ - seabedY_, 1);
    const auto [flo, fhi] = p.range("feet-rows", {0, 0});
    auto resolve = [&](double v) { return std::clamp(static_cast<int>(v) < 0 ? rows + static_cast<int>(v) : static_cast<int>(v), 0, rows - 1); };
    int lo = resolve(flo), hi = resolve(fhi);
    if (lo > hi) std::swap(lo, hi);
    if (p.str("traffic", "no") == "yes" && hi > lo) {
      const int mid = (lo + hi + 1) / 2;
      if (right) lo = mid;
      else hi = mid - 1;
    }
    const int feet = rng_.rangeInt(lo, hi);
    e->y = e->anchorY = seabedY_ - e->height() + feet + 1;
    e->z = static_cast<int>(zmax) - feet * static_cast<int>(zmax - zmin) / std::max(rows - 1, 1);
  }

  // Members of a herd that left come back from the same side, a little apart, still facing the same way.
  const double rejoin = (where && !initial) ? rng_.range(0, 12) : 0.0;
  e->x = (where && where->hasX) ? where->x
         : initial              ? rng_.range(-e->width(), w_)
                                : (right ? -e->width() - rejoin : w_ + rejoin);
  if (e->vy > 0 && !initial) e->y = e->anchorY = -e->height() + rng_.range(0, h_ / 3.0);
  if (sprite->frameCount() > 1 && e->fps > 0) {
    e->frame = rng_.rangeInt(0, static_cast<int>(sprite->frameCount()) - 1);
  }

  if (e->zone != Zone::None && !ridge_.empty()) placeInZone(*e, where && where->hasX, !initial, right);

  // `sleeps: 0.7` = about 70% of these animals sleep at night, each from its own sun height.
  const double sleeps = std::clamp(p.num("sleeps", 0.0), 0.0, 1.0);
  if (sleeps > 0 && rng_.chance(sleeps)) e->sleepBelow = rng_.range(0.05, 0.9);

  if (!event) {
    const bool herded = p.has("herd");
    const int dir = right ? 1 : -1;
    e->onDeath = [sprite, herded, dir](World& w) {
      Placement again;
      again.dir = dir;
      if (herded) w.spawnCreature(sprite, false, false, &again);
      else w.spawnCreature(sprite, false);
    };
  }
  spawn(std::move(e));
}

void World::spawnDecor(const SceneDef::Decor& d) {
  if (d.perCols > 0) {  // as many as the width allows, each somewhere else
    const double want = static_cast<double>(w_) / d.perCols;
    int n = static_cast<int>(want);
    if (rng_.chance(want - n)) ++n;
    for (int i = 0; i < n; ++i) placeDecor(d);
  } else {
    placeDecor(d);
  }
}

void World::placeDecor(const SceneDef::Decor& d, const DecorAnchor* fixed) {
  if (d.chance < 1.0 && !rng_.chance(d.chance)) return;
  // One of the sprites separated by `|` (trees of different sizes).
  std::vector<std::string> names;
  for (size_t from = 0; from <= d.sprite.size();) {
    const size_t bar = std::min(d.sprite.find('|', from), d.sprite.size());
    names.push_back(d.sprite.substr(from, bar - from));
    from = bar + 1;
  }
  auto sprite = pack_->find(names[static_cast<size_t>(rng_.rangeInt(0, static_cast<int>(names.size()) - 1))]);
  if (!sprite) return;
  if (sprite->props().has("pond")) sprite = pondOfShape(*sprite, rng_);  // no two ponds are alike: the shape is made now
  const Props& p = sprite->props();
  const bool onRail = p.str("habitat", "ground") == "rail";
  if (onRail && railY_ < 0) return;  // no railway on this screen
  auto e = std::make_unique<Entity>();
  e->sprite = sprite;
  applyProps(*e, p, rng_);
  e->z = static_cast<int>(p.range("depth", {20, 20}).first);
  e->decor = true;

  // Decorations in the far distance (the pyramids, z >= 30) are a backdrop: things may stand in front of them.
  constexpr int kBackdropZ = 30;
  const bool onSidewalk = !avenues_.empty() && e->grounded;
  // Whether a column is free: not in a side street (a station's foot may not be either) and, for
  // things that stand on the ground, not on top of another decoration of any size.
  auto blocked = [&](double x) {
    if (!avenues_.empty() && (onSidewalk || onRail)) {
      for (const Avenue& a : avenues_) {
        if (x + e->width() > a.cx - a.halfW - 3 && x < a.cx + a.halfW + 3) return true;
      }
    }
    if (e->grounded && e->height() > 3) {
      auto overlaps = [&](const std::unique_ptr<Entity>& o) {
        return !o->dead && o->decor && o->grounded && o->height() > 3 && (o->z < kBackdropZ || e->z >= kBackdropZ) && x + e->width() > o->x - 1 && x < o->x + o->width() + 1;
      };
      if (std::any_of(entities_.begin(), entities_.end(), overlaps) || std::any_of(incoming_.begin(), incoming_.end(), overlaps)) return true;
    }
    return false;
  };
  const DecorAnchor anchor = fixed ? *fixed : decorAnchor_;
  const int span = std::max(w_ - e->width(), 0);
  auto pick = [&]() {
    double x;
    if (d.align == "left") x = d.margin;
    else if (d.align == "right") x = w_ - e->width() - d.margin;
    else if (d.align == "center") x = (w_ - e->width()) / 2 + d.margin;
    else if (d.align == "from-left" && anchor.valid) x = anchor.x + d.margin;
    else if (d.align == "from-right" && anchor.valid) x = anchor.x + anchor.width + d.margin;
    else if (d.align == "from-center" && anchor.valid) x = anchor.x + (anchor.width - e->width()) / 2.0 + d.margin;
    else if (d.align.rfind("from-", 0) == 0) x = (w_ - e->width()) / 2 + d.margin;  // no anchor: the middle
    else x = rng_.rangeInt(0, span);
    if (d.jitter > 0) x += rng_.rangeInt(-d.jitter, d.jitter);
    return std::clamp(x, 0.0, static_cast<double>(span));
  };
  // Several tries: a thing that finds no free place is left out (the station is the exception, it
  // stays and the avenues are ignored once nothing else works).
  bool placed = false;
  for (int attempt = 0; attempt < 24 && !placed; ++attempt) {
    e->x = pick();
    placed = !blocked(e->x);
  }
  if (!placed && !onRail) return;
  if (!placed) e->x = pick();

  if (d.hasY) e->y = d.y >= 0 ? d.y : h_ + d.y;
  else if (p.str("habitat", "ground") == "sky") e->y = 1;
  else e->y = habitatY(p, e->height());
  e->anchorY = e->y;
  if (e->zone != Zone::None && d.align == "random" && !ridge_.empty()) placeInZone(*e, false, false, true);
  if (d.anchor) decorAnchor_ = {true, e->x, e->width()};
  // Planted again after a catastrophe, where the thing it is aligned to stood.
  e->restock = [d, anchor](World& w) { w.placeDecor(d, &anchor); };
  spawn(std::move(e));
}

Entity* World::spawnEffect(const std::string& spriteName, double x, double y, int z, double vx,
                           double vy) {
  return spawnEffect(pack_->find(spriteName), x, y, z, vx, vy);
}

Entity* World::spawnEffect(const std::shared_ptr<const Sprite>& sprite, double x, double y, int z, double vx,
                           double vy) {
  if (!sprite) return nullptr;
  auto e = std::make_unique<Entity>();
  e->sprite = sprite;
  applyProps(*e, sprite->props(), rng_);
  e->x = x;
  e->y = y;
  e->z = z;
  e->vx = vx;
  e->vy = vy;
  if (vx != 0) e->mirrored = (vx > 0) != e->facesRight;
  Entity* raw = e.get();
  spawn(std::move(e));
  return raw;
}

void World::spawnSeaweed() {
  const int maxH = std::max(seabedY_ - surfaceY_ - 2, 2);
  const int h = std::min(rng_.rangeInt(3, 7), maxH);
  constexpr int kFrames = 6;
  constexpr int kWidth = 5;
  const double phase0 = rng_.range(0, 6.28);

  std::vector<SpriteFrame> frames;
  for (int k = 0; k < kFrames; ++k) {
    std::vector<int> col(h);
    for (int i = 0; i < h; ++i) {  // i = 0 is the tip
      const double amp = 1.6 * (h - 1 - i) / h;
      col[i] = 2 + static_cast<int>(std::lround(amp * std::sin(phase0 + k * 1.047 + i * 0.8)));
    }
    SpriteFrame f;
    for (int i = 0; i < h; ++i) {
      std::u32string row(kWidth, U' ');
      const int below = i + 1 < h ? col[i + 1] : col[i];
      const int d = col[i] - below;
      row[col[i]] = d > 0 ? U'/' : d < 0 ? U'\\' : (i % 2 ? U'(' : U')');
      f.art.push_back(std::move(row));
    }
    frames.push_back(std::move(f));
  }

  auto e = std::make_unique<Entity>();
  e->sprite = Sprite::fromFrames("seaweed", std::move(frames));
  e->x = rng_.rangeInt(0, std::max(w_ - kWidth, 0));
  e->y = seabedY_ - h;
  e->z = 21;
  e->fps = rng_.range(2.0, 3.0);
  e->frame = rng_.rangeInt(0, kFrames - 1);
  e->fg = lerp({40, 150, 70}, {150, 170, 60}, rng_.uniform());
  e->ttl = rng_.range(8 * 60, 12 * 60);  // seaweed regrows every 8-12 minutes
  e->onDeath = [](World& w) { w.spawnSeaweed(); };
  spawn(std::move(e));
}

void World::spawnEvent() {
  double total = 0;
  for (const auto& ev : scene_->events) total += ev.weight;
  if (total <= 0) return;
  double pick = rng_.range(0, total);
  for (const auto& ev : scene_->events) {
    pick -= ev.weight;
    if (pick > 0) continue;
    if (auto sprite = pack_->find(ev.sprite)) spawnCreature(sprite, false, true);
    return;
  }
}

void World::spawnRare(RarePick pick) {
  double total = 0;
  for (const auto& ev : scene_->rare) total += ev.weight;
  if (total <= 0) return;
  double roll = rng_.range(0, total);
  if (pick != RarePick::Weighted) {  // the most or the least likely one
    const auto by = [](const auto& a, const auto& b) { return a.weight < b.weight; };
    const auto chosen = pick == RarePick::Other ? std::min_element(scene_->rare.begin(), scene_->rare.end(), by)
                                                : std::max_element(scene_->rare.begin(), scene_->rare.end(), by);
    roll = 0;
    for (auto it = scene_->rare.begin(); it != chosen; ++it) roll += it->weight;
    roll += chosen->weight / 2.0;  // lands inside its share
  }
  for (const auto& ev : scene_->rare) {
    roll -= ev.weight;
    if (roll > 0) continue;
    if (auto sprite = pack_->find(ev.sprite)) {
      spawnCreature(sprite, false, true);
      if (!incoming_.empty()) incoming_.back()->isRare = true;
      ++raresStarted_;
    }
    return;
  }
}

bool World::rareActive() const {
  const auto live = [](const auto& e) { return e->isRare && !e->dead; };
  return std::any_of(entities_.begin(), entities_.end(), live) || std::any_of(incoming_.begin(), incoming_.end(), live);
}

bool World::triggerRare(RarePick pick) {
  if (scene_->rare.empty()) return false;
  for (const auto& e : entities_) {
    if (e->isRare && !e->dead) return false;
  }
  spawnRare(pick);
  flushIncoming();
  return true;
}

void World::claim(Entity& o, const std::string& effect) {
  if (o.dead) {  // it just left the scene and would be replaced right away: make that replacement wait
    if (o.onDeath) restock_.push_back({rng_.range(8.0, 45.0), std::move(o.onDeath)});
    o.onDeath = nullptr;
    return;
  }
  if (!effect.empty() && !isAsleep(o)) {  // a sleeper is gone without a sight
    spawnEffect(effect, o.x + o.width() / 2.0 - 1, o.y + o.height() / 2.0 - 1, o.z - 1, 0, 0);
  }
  std::function<void(World&)> comeBack = o.restock ? o.restock : o.onDeath;
  if (comeBack) restock_.push_back({rng_.range(8.0, 45.0), std::move(comeBack)});
  o.onDeath = nullptr;
  o.restock = nullptr;
  o.dead = true;
  ++killed_;
}

size_t World::wipeOut(const std::string& wipes, const std::string& effect, const Entity* except, double from,
                      double to, bool groundedOnly) {
  const size_t before = killed_;
  const bool all = wipes == "life";
  const std::vector<std::string> names = all ? std::vector<std::string>{} : splitWs(wipes);
  auto take = [&](Entity& o) {
    if (&o == except || o.isRare) return;
    const double middle = o.x + o.width() / 2.0;
    if (middle < from || middle > to) return;
    if (groundedOnly && !o.grounded) return;
    const bool victim = all ? o.life : std::find(names.begin(), names.end(), o.sprite->name()) != names.end();
    if (victim) claim(o, effect);
  };
  for (auto& other : entities_) take(*other);
  // Entities spawned during this very step have not joined the world yet, but are just as dead.
  // (spawnEffect above adds to the same list, and effects are never victims.)
  for (size_t i = 0; i < incoming_.size(); ++i) take(*incoming_[i]);
  return killed_ - before;
}

Entity* World::findEntity(uint64_t id) {
  for (auto& e : entities_) {
    if (e->id == id) return e.get();
  }
  return nullptr;
}

bool World::lash(const Entity& a) {
  if (time_ < nextLash_ || a.strikeReach <= 0) return false;
  const auto out = std::count_if(tongues_.begin(), tongues_.end(), [&](const Tongue& t) { return t.attacker == a.id; });
  if (out >= a.strikeLashes) return false;
  const bool all = a.wipes == "life";
  const std::vector<std::string> names = all ? std::vector<std::string>{} : splitWs(a.wipes);
  const int dir = a.vx > 0 ? 1 : -1;
  const double front = dir > 0 ? a.x + a.width() : a.x;
  const double baseY = a.y + a.mouthRow;
  const Entity* best = nullptr;
  double bestD = 0, bestX = 0;
  for (auto& other : entities_) {
    const Entity& o = *other;
    if (&o == &a || o.dead || o.isRare || isAsleep(o)) continue;
    if (!(all ? o.life : std::find(names.begin(), names.end(), o.sprite->name()) != names.end())) continue;
    // another tongue is already after it
    if (std::any_of(tongues_.begin(), tongues_.end(), [&](const Tongue& t) { return t.victim == o.id; })) continue;
    const double cx = o.x + o.width() / 2.0, cy = o.y + o.height() / 2.0;
    double d, baseX;
    if (a.strikeAround) {  // from the underside of the body, straight above the victim if it can
      baseX = std::clamp(cx, a.x + 3.0, std::max(a.x + a.width() - 4.0, a.x + 3.0));
      d = std::sqrt((cx - baseX) * (cx - baseX) + 4.0 * (cy - baseY) * (cy - baseY));
    } else {  // from the mouth, at walking things ahead of it
      if (!o.grounded) continue;
      baseX = dir > 0 ? a.x + a.width() - 1.0 : a.x;
      d = (cx - front) * dir;
      if (d < 1.5) continue;  // what is at its very mouth is simply swallowed
    }
    if (d > a.strikeReach) continue;
    if (!best || d < bestD) { best = &o; bestD = d; bestX = baseX; }
  }
  if (!best) return false;
  Tongue t;
  t.attacker = a.id;
  t.victim = best->id;
  t.effect = a.strikeEffect;
  t.wipes = a.wipes;
  t.color = a.lashColor;
  if (a.lashShot) {  // a shot is there and gone
    t.shot = true;
    t.reach = 0.1;
    t.dur = 0.3;
    ++shots_;
    emit(EventKind::Shot, bestX, baseY, a.z);  // from the muzzle
  }
  t.ox = bestX - a.x;
  t.x0 = bestX;
  t.y0 = baseY;
  t.x1 = best->x + best->width() / 2.0;
  t.y1 = best->y + best->height() / 2.0;
  tongues_.push_back(t);
  nextLash_ = time_ + (a.lashShot ? 0.45 : a.strikeLashes > 1 ? 0.2 : 0.0);  // tentacles lash one after another
  return true;
}

double World::flameLevel() const {
  double level = 0;
  for (const Tongue& t : tongues_) {
    if (!t.fire) continue;
    const double reach = std::max(t.reach, 0.01);
    level = std::max(level, t.age < reach ? t.age / reach : t.age > t.dur - 0.3 ? std::max(0.0, (t.dur - t.age) / 0.3) : 1.0);
  }
  return level;
}

void World::stepTongues(double dt) {
  for (size_t i = tongues_.size(); i-- > 0;) {
    Tongue& t = tongues_[i];
    Entity* a = findEntity(t.attacker);
    if (!a || a->dead) {  // the attacker has gone: the tongue goes with it
      tongues_.erase(tongues_.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    t.age += dt;
    t.x0 = a->x + t.ox;
    t.y0 = a->y + a->mouthRow;
    Entity* v = findEntity(t.victim);
    const bool alive = v && !v->dead;
    if (alive && !t.hit) {  // the tip follows the victim
      t.x1 = v->x + v->width() / 2.0;
      t.y1 = v->y + v->height() / 2.0;
    }
    if (!t.hit && t.age >= t.reach) {
      t.hit = true;
      if (alive && !t.harmless) {
        claim(*v, t.effect);
        if (!t.shot) noteCrushed(1, v->x + v->width() / 2.0, v->y + v->height() / 2.0, v->z);
      }
    }
    if (t.age >= t.dur) {
      if (a->strikeLashes == 1) nextLash_ = time_ + 0.25;  // a single tongue rests a moment
      tongues_.erase(tongues_.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
}

void World::renderTongues(Frame& out, Style style, const Light& light) const {
  for (const Tongue& t : tongues_) {
    if (t.fire) {  // a stream of flames: it shoots out, holds, and dies away
      const double reach = std::max(t.reach, 0.01);
      const double p = t.age < reach ? t.age / reach : t.age > t.dur - 0.3 ? std::max(0.0, (t.dur - t.age) / 0.3) : 1.0;
      const double dx = t.x1 - t.x0, dy = t.y1 - t.y0;
      const double len = std::sqrt(dx * dx + dy * dy * 4.0);
      const int samples = std::max(3, static_cast<int>(len * 2));
      static const char32_t kFlames[] = {U'*', U'#', U'%', U'&', U'@', U'*'};
      for (int s = 0; s <= samples; ++s) {
        const double u = static_cast<double>(s) / samples;
        if (u > p) break;
        const double wobble = 0.9 * std::sin(u * len * 0.7 - t.age * 30.0) * u;
        const int cx = static_cast<int>(std::floor(t.x0 + dx * u));
        const int cy = static_cast<int>(std::floor(t.y0 + dy * u + wobble));
        const int spread = 1 + static_cast<int>(u * 2.2);  // the stream widens as it goes
        for (int off = -spread; off <= spread; ++off) {
          const uint32_t h = hash2(cx * 7 + off, static_cast<int>(t.age * 24.0) + s);
          if (off != 0 && h % 5 == 0) continue;  // ragged edges
          if (!out.inBounds(cx, cy + off)) continue;
          Cell& cell = out.at(cx, cy + off);
          const double edge = static_cast<double>(std::abs(off)) / (spread + 1);
          cell.ch = kFlames[h % 6];
          cell.fg = shade(lerp(lerp(t.color, Rgb{255, 255, 255}, 0.65), t.color, edge), light);
          cell.bg = style == Style::Full ? lerp(cell.bg, scale(t.color, 0.55), 0.6 * (1.0 - edge)) : cell.bg;
          cell.bold = true;
          cell.defaultFg = style == Style::Mono;
        }
      }
      continue;
    }
    // Out to the victim in the first part, back in again once it is crushed.
    const double p = t.hit ? std::max(0.0, 1.0 - (t.age - t.reach) / (t.dur - t.reach)) : std::min(1.0, t.age / t.reach);
    const double dx = t.x1 - t.x0, dy = t.y1 - t.y0;
    const double len = std::sqrt(dx * dx + dy * dy * 4.0);  // cells are about twice as tall as wide
    const int samples = std::max(2, static_cast<int>(len * 2));
    // The glyph follows the direction of the tongue.
    const double ady = std::fabs(dy) * 2.0, adx = std::fabs(dx);
    const char32_t glyph = ady < 0.45 * adx ? U'=' : ady > 2.2 * adx ? U'|' : (dx * dy > 0 ? U'\\' : U'/');
    for (int s = 0; s <= samples; ++s) {
      const double u = static_cast<double>(s) / samples;
      if (u > p) break;
      const double wobble = t.shot ? 0.0 : 0.8 * std::sin(u * len * 0.8 - t.age * 28.0) * u * (1.0 - p * 0.5);  // it lashes about
      const int cx = static_cast<int>(std::floor(t.x0 + dx * u));
      const int cy = static_cast<int>(std::floor(t.y0 + dy * u + wobble));
      if (!out.inBounds(cx, cy)) continue;
      Cell& cell = out.at(cx, cy);
      const bool tip = u + 1.0 / samples > p;
      cell.ch = t.shot ? (tip ? U'*' : U'.') : tip ? U'@' : glyph;
      cell.fg = shade(tip ? scale(t.color, 0.8) : t.color, light);
      cell.defaultFg = style == Style::Mono;
    }
  }
}

double World::trafficLevel() const {
  if (!scene_->dayNight) return 1.0;
  const double h = phase_ * 24.0;
  auto smooth = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); };
  const double day = 0.06 + 0.20 * smooth(5, 8, h) * (1.0 - smooth(20, 23, h));
  const double morning = std::exp(-((h - 8.0) / 1.1) * ((h - 8.0) / 1.1));
  const double evening = 0.95 * std::exp(-((h - 17.5) / 1.4) * ((h - 17.5) / 1.4));
  return std::clamp(std::max({day, morning, evening}), 0.0, 1.0);
}

void World::flash(double seconds, double cx) {
  flashLen_ = seconds;
  flashElapsed_ = 0;
  ++flashCount_;
  emit(EventKind::Flash, cx < -1e8 ? w_ / 2.0 : cx, 0, 0);  // the bolt comes down from the top of the sky
}

bool World::flashing() const {
  if (flashElapsed_ >= flashLen_) return false;
  return flashElapsed_ < 0.12 || (flashElapsed_ > 0.22 && flashElapsed_ < 0.34);  // two quick flashes
}

void World::startRain(double seconds) {
  if (scene_->action.kind != SceneDef::Action::Kind::Weather || !pack_->find(scene_->action.sprite)) return;
  rainLeft_ = std::max(rainLeft_, seconds);
}

int World::interact() {
  const SceneDef::Action& a = scene_->action;
  if (a.kind == SceneDef::Action::Kind::Drop) {
    if (!hasMedium_ || !pack_->find(a.sprite)) return 0;
    const int room = 30 - static_cast<int>(countTag("food"));
    const int n = std::min(8, room);
    const int center = rng_.rangeInt(1, std::max(w_ - 2, 1));
    for (int i = 0; i < n; ++i) {
      spawnEffect(a.sprite, std::clamp(center + rng_.rangeInt(-7, 7), 1, std::max(w_ - 2, 1)), surfaceY_ + 1, 2, 0, 1.8);
    }
    flushIncoming();
    return std::max(n, 0);
  }
  if (a.kind == SceneDef::Action::Kind::Impact) {
    auto sprite = pack_->find(a.sprite);
    if (!sprite || countTag("meteorite") > 0) return 0;  // one at a time
    const int hw = craterHalfWidth();
    const double target = rng_.range(hw + 2, std::max(w_ - hw - 3, hw + 3));
    const double vy = 24, vx = (rng_.chance(0.5) ? 1 : -1) * 0.8 * vy;
    const double flight = (seabedY_ + sprite->height()) / vy;
    const bool right = vx > 0;
    const double headOffset = right ? sprite->width() - 1 : 0;  // x of the head inside the sprite
    spawnEffect(a.sprite, target - headOffset - vx * flight, -sprite->height(), 1, vx, vy);
    flushIncoming();
    return 1;
  }
  if (a.kind == SceneDef::Action::Kind::Weather) {
    if (!pack_->find(a.sprite)) return 0;
    stormDir_ = rng_.chance(0.5) ? 1 : -1;
    auto funnel = a.extra.empty() ? nullptr : pack_->find(a.extra);
    if (funnel && countTag("tornado") == 0 && rng_.chance(0.5)) {  // a tornado instead of the plain storm
      const auto [vmin, vmax] = funnel->props().range("speed", {3, 5});
      const double speed = rng_.range(vmin, vmax);
      if (funnel->props().has("fit-height")) {  // as tall as the scene: a share of its height, at most what is above the ground
        const int rows = std::clamp(static_cast<int>(std::lround(funnel->props().num("fit-height", 0.66) * h_)), 5, std::max(seabedY_ - 1, 5));
        funnel = tornadoOfHeight(*funnel, rows);
      }
      spawnEffect(funnel, stormDir_ > 0 ? -funnel->width() : w_, seabedY_ - funnel->height(), 6, stormDir_ * speed, 0);
      flushIncoming();
      return 1;
    }
    rainLeft_ = scene_->weatherDuration;  // pressing again while it lasts keeps it going
    return 1;
  }
  if (a.kind == SceneDef::Action::Kind::Collapse) {
    if (!fireplace_ || !fireplace_->collapse()) return 0;  // one collapse at a time
    return 1;  // the crack of the breaking log is sent by step(), like that of every log that breaks up in the burning down
  }
  if (a.kind == SceneDef::Action::Kind::Summon) {
    auto sprite = pack_->find(a.sprite);
    if (!sprite || countSprite(a.sprite) > 0) return 0;  // one at a time
    spawnCreature(sprite, false, true);  // a visitor: it leaves again and is not replaced
    flushIncoming();
    return 1;
  }
  return 0;
}

size_t World::countSprite(const std::string& name) const {
  return static_cast<size_t>(std::count_if(entities_.begin(), entities_.end(), [&](const auto& e) { return !e->dead && e->sprite->name() == name; }));
}

void World::setPhase(double phase) {
  phase_ = std::fmod(std::fmod(phase, 1.0) + 1.0, 1.0);
}

void World::setTimeMode(TimeMode mode) {
  if (!scene_->dayNight) return;
  timeMode_ = mode;
  switch (mode) {
    case TimeMode::Dawn: phase_ = 0.27; break;
    case TimeMode::Day: phase_ = 0.5; break;
    case TimeMode::Dusk: phase_ = 0.73; break;
    case TimeMode::Night: phase_ = 0.0; break;
    case TimeMode::Cycle: break;     // carry on from the current time
    case TimeMode::Realtime: break;  // the frontend sets the time from the host's clock
  }
}

bool World::isAsleep(const Entity& e) const {
  return e.sleepBelow > 0 && scene_->dayNight && light().sun < e.sleepBelow;
}

Light World::light() const {
  Light l;
  l.haze = scene_->overcastTintAmount * overcast_;
  l.hazeColor = scene_->overcastTint;
  if (!scene_->dayNight) return l;
  constexpr double kTwoPi = 6.283185307179586;
  const double height = -std::cos(kTwoPi * phase_);  // sun height: -1 at midnight, +1 at noon
  const double t = std::clamp((height + 0.12) / 0.47, 0.0, 1.0);
  l.sun = t * t * (3 - 2 * t);
  l.day = l.sun * (1 - 0.5 * overcast_);
  l.glow = std::exp(-(height / 0.22) * (height / 0.22)) * (1 - 0.6 * overcast_);
  l.stars = (1 - l.sun) * (1 - 0.9 * overcast_);  // clouds and dust hide the stars
  l.hazeColor = scale(scene_->overcastTint, 0.15 + 0.85 * l.sun);  // a night storm stays dark
  if (scene_->airless) {  // no atmosphere: black sky and stars all day, only the ground changes a little
    l.day = 0.72 + 0.28 * l.sun;
    l.glow = 0;
    l.stars = 1;
  }
  return l;
}

std::string World::clockText() const {
  const int minutes = static_cast<int>(std::lround(phase_ * 1440.0)) % 1440;  // rounds away float noise
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02d:%02d", minutes / 60, minutes % 60);
  return buf;
}

void World::spawnWeather(double dt) {
  const std::string& particle = scene_->action.sprite;
  auto sprite = pack_->find(particle);
  if (!sprite) return;
  const bool wind = sprite->props().str("wind", "no") == "yes";  // sand blown across, not falling
  const double want = (wind ? 0.012 * sprite->props().num("density", 1.0) * w_ * h_ : 0.45 * w_) * dt;
  int n = static_cast<int>(want);
  if (rng_.chance(want - n)) ++n;
  for (int i = 0; i < n; ++i) {
    if (wind) {  // grains enter at the upwind edge and sweep across the whole scene
      const auto [vmin, vmax] = sprite->props().range("speed", {22, 38});
      const auto [fmin, fmax] = sprite->props().range("fall", {-1.5, 1.5});  // snow also settles
      const double y = rng_.range(0, h_);
      const double vx = stormDir_ * rng_.range(vmin, vmax);
      const double vy = rng_.range(fmin, fmax);
      spawnEffect(particle, stormDir_ > 0 ? -1 : w_, y, 1, vx, vy);
      continue;
    }
    const double dropX = rng_.range(-4, w_);
    const double dropVy = 14 + rng_.range(-2, 3);
    Entity* e = spawnEffect(particle, dropX, -1, 1, 3.0, dropVy);
    // Drops land at random depths on the ground, so the rain reaches the bank and the river.
    if (e) e->anchorY = rng_.rangeInt(std::min(seabedY_, h_ - 1), h_ - 1);
  }
}

int World::craterHalfWidth() const { return std::clamp(w_ / 6, 2, 7); }

int World::craterRows(int x) const {
  if (x < 0 || x >= w_) return 0;
  return static_cast<int>(std::floor(crater_[static_cast<size_t>(x)] + 0.5));
}

double World::deepestCrater() const {
  double d = 0;
  for (double c : crater_) d = std::max(d, c);
  return d;
}

void World::impactAt(double cx) {
  ++impacts_;
  emit(EventKind::Impact, cx, seabedY_, 8);
  const int c = static_cast<int>(std::lround(cx));
  const int hw = craterHalfWidth();
  const int bank = (riverRows_ > 0 ? riverTopY_ : h_) - seabedY_;
  const int maxDepth = std::clamp(bank - 1, 1, 3);  // always leave some ground

  for (int dx = -hw; dx <= hw; ++dx) {
    const int x = c + dx;
    if (x < 0 || x >= w_) continue;
    const double t = static_cast<double>(dx) / (hw + 1);
    crater_[static_cast<size_t>(x)] = std::max(crater_[static_cast<size_t>(x)], maxDepth * (1 - t * t));
  }

  // Wreck whatever stands in the blast, leaving debris behind.
  for (auto& e : entities_) {
    if (e->dead || !e->grounded || !e->destructible) continue;
    if (e->x + e->width() < c - hw || e->x > c + hw) continue;
    e->dead = true;
    ++destroyed_;
    const int pieces = std::clamp(e->width() * e->height() / 5, 4, 14);
    for (int i = 0; i < pieces; ++i) {
      const double x = e->x + rng_.range(0, e->width());
      const double y = e->y + rng_.range(0, e->height());
      const double vx = rng_.range(-5, 5);
      const double vy = -rng_.range(1.5, 5);
      spawnEffect("debris", x, y, 1, vx, vy);
    }
  }

  // The strike itself: a flash, thrown rock and a cloud of dust that drifts back down.
  if (auto flash = pack_->find("flash")) {
    spawnEffect("flash", c - flash->width() / 2.0, seabedY_ - flash->height(), 1, 0, 0);
  }
  for (int i = 0; i < 14; ++i) {
    const double x = c + rng_.range(-1, 1);
    const double vx = rng_.range(-6, 6);
    const double vy = -rng_.range(2, 5.5);
    spawnEffect("debris", x, seabedY_ - 1, 1, vx, vy);
  }
  for (int i = 0; i < 18; ++i) {
    const double x = c + rng_.range(-hw, hw);
    const double vx = rng_.range(-3, 3);
    const double vy = -rng_.range(0.5, 2.5);
    spawnEffect("dust", x, seabedY_ - 1, 1, vx, vy);
  }
}

size_t World::countTag(const std::string& tag) const {
  size_t n = 0;
  for (const auto& e : entities_) n += (!e->dead && e->tag == tag);
  return n;
}

double World::nearness(const std::string& key) const {
  double best = 0;
  for (const auto& e : entities_) {
    if (e->dead || (e->tag != key && e->sprite->name() != key)) continue;
    const double cx = e->x + e->width() / 2.0;
    const double reach = w_ / 2.0 + e->width() / 2.0 + w_ * 0.25;  // starts before it is in view
    best = std::max(best, std::clamp(1.0 - std::fabs(cx - w_ / 2.0) / reach, 0.0, 1.0));
  }
  return best;
}

double World::stormProximity() const { return nearness("gloom"); }

void World::stagePoint(double cx, double cy, int z, float& x, float& y, float& depth) const {
  const double half = std::max(w_ / 2.0, 1.0);
  x = static_cast<float>(std::clamp((cx - w_ / 2.0) / half, -static_cast<double>(kStageReach), static_cast<double>(kStageReach)));
  const double ground = std::max(seabedY_, 1);  // the first ground row: the horizon of the stage
  y = static_cast<float>(std::clamp((ground - cy) / ground, 0.0, 1.0));
  depth = static_cast<float>(std::clamp(static_cast<double>(z) / kStageDepthLayers, 0.0, 1.0));
}

Emitter World::emitter(EmitterKey key) const {
  if (key == EmitterKey::Avalanche) {  // the head of the avalanche, which moves down the slope
    Emitter out;
    out.level = static_cast<float>(slideLevel_);
    if (slideLevel_ > 0) stagePoint(slideX_, slideY_, 12, out.x, out.y, out.depth);
    return out;
  }
  if (key == EmitterKey::Flood) {  // the front of the wall of water, which runs in from one side
    Emitter out;
    out.level = static_cast<float>(floodLevel_);
    if (floodLevel_ > 0) {  // (the level lingers for the last step after the water is gone)
      stagePoint(floodFront(), std::max(seabedY_, 1), 8, out.x, out.y, out.depth);  // on the ground
    }
    return out;
  }
  if (key == EmitterKey::Meteor) {  // the big meteor: its level is how far it has fallen, its place the asteroid's sprite
    Emitter out;
    out.level = static_cast<float>(asteroidLevel_);
    if (asteroidLevel_ > 0) {
      for (const auto& e : entities_) {
        if (e->dead || e->sprite->name() != "asteroid") continue;
        stagePoint(e->x + e->width() / 2.0, e->y + e->height() / 2.0, e->z, out.x, out.y, out.depth);
        break;
      }
    }
    return out;
  }
  if (key == EmitterKey::Fire) {  // the building that burns hardest
    Emitter out;
    out.level = static_cast<float>(fireLevel_);
    if (fireLevel_ > 0) stagePoint(fireX_, fireY_, fireZ_, out.x, out.y, out.depth);
    return out;
  }
  if (key == EmitterKey::Flames) {  // the middle of the streams of fire, held by the monsters
    Emitter out;
    out.level = static_cast<float>(flameLevel());
    double sx = 0, sy = 0;
    int n = 0;
    for (const Tongue& t : tongues_) {
      if (!t.fire) continue;
      sx += (t.x0 + t.x1) / 2.0;
      sy += (t.y0 + t.y1) / 2.0;
      ++n;
    }
    if (n > 0) stagePoint(sx / n, sy / n, 8, out.x, out.y, out.depth);  // the monsters fight in the middle layers
    return out;
  }
  if (key == EmitterKey::Hearth) {  // the bed of coals, the middle of the fire
    Emitter out;
    if (fireplace_ && !fireplace_->tiny()) {
      out.level = 1.0f;
      stagePoint(fireplace_->bedX(), std::max(h_ - 5, 0), 8, out.x, out.y, out.depth);
    }
    return out;
  }
  if (key == EmitterKey::Stream) {  // the water where it hits the logs
    Emitter out;
    if (fireplace_ && !fireplace_->tiny()) {
      out.level = static_cast<float>(fireplace_->hiss());
      stagePoint(fireplace_->streamX(), std::max(h_ - 8, 0), 8, out.x, out.y, out.depth);
    }
    return out;
  }
  return emitter(std::string(emitterTag(key)));
}

Emitter World::emitter(const std::string& key) const {
  Emitter out;
  const Entity* best = nullptr;
  double bestLevel = 0;
  for (const auto& e : entities_) {
    if (e->dead || (e->tag != key && e->sprite->name() != key)) continue;
    const double cx = e->x + e->width() / 2.0;
    const double reach = w_ / 2.0 + e->width() / 2.0 + w_ * 0.25;  // starts before it is in view
    const double level = std::clamp(1.0 - std::fabs(cx - w_ / 2.0) / reach, 0.0, 1.0);
    if (level > bestLevel) { bestLevel = level; best = e.get(); }
  }
  out.level = static_cast<float>(bestLevel);
  if (best) stagePoint(best->x + best->width() / 2.0, best->y + best->height() / 2.0, best->z, out.x, out.y, out.depth);
  return out;
}

void World::emit(EventKind kind, double cx, double cy, int z, float strength) {
  SoundEvent e;
  e.kind = kind;
  e.strength = strength;
  stagePoint(cx, cy, z, e.x, e.y, e.depth);
  if (events_.size() >= kMaxPendingEvents) events_.erase(events_.begin());
  events_.push_back(e);
}

void World::takeEvents(std::vector<SoundEvent>& out) {
  out.insert(out.end(), events_.begin(), events_.end());
  events_.clear();
}

Entity* World::nearest(const std::string& tag, double x, double y, double maxDist) {
  Entity* best = nullptr;
  double bestD = maxDist * maxDist;
  const double sun = scene_->dayNight ? light().sun : 1.0;
  for (auto& e : entities_) {
    if (e->dead || e->tag != tag) continue;
    if (e->sleepBelow > 0 && sun < e->sleepBelow) continue;  // a sleeping animal is out of sight
    const double cx = e->x + e->width() / 2.0 - x, cy = (e->y + e->height() / 2.0 - y) * 2.0;
    const double d = cx * cx + cy * cy;
    if (d < bestD) { bestD = d; best = e.get(); }
  }
  return best;
}

void World::flushIncoming() {
  for (auto& e : incoming_) {
    e->id = ++nextId_;
    entities_.push_back(std::move(e));
  }
  incoming_.clear();
}

void World::step(double dt) {
  time_ += dt;
  for (double& c : crater_) c = std::max(0.0, c - dt / scene_->dustSettle);  // dust fills craters
  for (float& c : scar_) c = std::max(0.0f, c - static_cast<float>(dt / 40.0));  // the swath of an avalanche fades
  if (rainLeft_ > 0) {
    rainLeft_ = std::max(0.0, rainLeft_ - dt);
    spawnWeather(dt);
  }
  if (scene_->dayNight && timeMode_ == TimeMode::Cycle) {
    phase_ = std::fmod(phase_ + dt / scene_->dayLength, 1.0);
    daysElapsed_ += dt / scene_->dayLength;
  }
  const double cloudTarget =
      (rainLeft_ > 0 || countTag("tornado") > 0 || countTag("gloom") > 0) ? 1.0 : 0.0;
  flashElapsed_ += dt;
  overcast_ += std::clamp(cloudTarget - overcast_, -0.25 * dt, 0.4 * dt);
  const double sun = scene_->dayNight ? light().sun : 1.0;
  bool eventAlive = false, rareAlive = false;
  for (auto& e : entities_) {
    if (e->dead) continue;
    eventAlive |= e->isEvent;
    rareAlive |= e->isRare;
    if (e->sleepBelow > 0 && sun < e->sleepBelow) continue;  // asleep: frozen where it is
    if (e->flung) {  // thrown by a tornado: flies on an arc, lands dazed and walks on afterwards
      e->age += dt;
      e->vy += scene_->gravity * dt;
      e->x += e->vx * dt;
      e->y += e->vy * dt;
      if (e->vy > 0 && e->y >= e->anchorY) {
        e->y = e->anchorY;
        e->vy = 0;
        e->vx = e->flungVx;
        e->flung = false;
        e->pauseLeft = 1.5;
      }
      continue;
    }
    e->age += dt;
    if (e->fleeing) {  // in a panic: straight off the screen, and back (as a replacement) a while later
      e->pauseLeft = 0;
      e->x += e->vx * dt;
      animate(*e, dt);
      if ((e->vx > 0 && e->x > w_) || (e->vx < 0 && e->x + e->width() < 0)) {
        e->dead = true;
        if (e->onDeath) restock_.push_back({rng_.range(10.0, 40.0), std::move(e->onDeath)});
        e->onDeath = nullptr;
      }
      continue;
    }
    if (e->pauseLeft > 0) {  // busy (eating): stays frozen where it is
      e->pauseLeft = std::max(0.0, e->pauseLeft - dt);
      continue;
    }
    // A cordoned-off fire: traffic and people stop short of the site (those already in it clear off).
    if (cordon_ && e->grounded && e->vx != 0 && e->driveState == 0 && e->sprite->name() != "firetruck") {
      // Stops short of the barrier with its whole body: it may not reach into the site.
      const double lo = cordonX_ - cordonHalf_, hi = cordonX_ + cordonHalf_;
      const double next = e->x + e->vx * dt;
      const bool inNow = e->x < hi && e->x + e->width() > lo, inNext = next < hi && next + e->width() > lo;
      if (!inNow && inNext) {
        e->pauseLeft = std::max(e->pauseLeft, 2 * dt);  // waits at the edge until it is lifted
        continue;
      }
    }
    animate(*e, dt);
    for (BehaviorFn b : e->behaviors) b(*e, *this, dt);
    if (e->ttl > 0 && e->age > e->ttl) e->dead = true;
  }

  if (fireplace_) {
    fireplace_->step(dt, light().sun);
    if (fireplace_->crackCount() != seenCracks_) {  // the wood cracked by itself, where its sparks fly up
      seenCracks_ = fireplace_->crackCount();
      emit(EventKind::Pop, fireplace_->popX(), fireplace_->popY(), 8);
    }
    if (fireplace_->collapseCount() != seenCollapses_) {  // a log broke (the action or the burning down)
      seenCollapses_ = fireplace_->collapseCount();
      emit(EventKind::Collapse, fireplace_->popX(), fireplace_->popY(), 8);
    }
    if (fireplace_->landCount() != seenLands_) {  // the broken half came down on the logs
      seenLands_ = fireplace_->landCount();
      emit(EventKind::Land, fireplace_->landX(), fireplace_->landY(), 8);
    }
  }
  stepTongues(dt);
  stepToxin(dt);
  stepFlood(dt);
  if (!avenues_.empty()) stepCity(dt);

  if (!scene_->events.empty() && !eventAlive) {
    if (eventTimer_ < 0) eventTimer_ = rng_.range(scene_->eventInterval.first, scene_->eventInterval.second);
    eventTimer_ -= dt;
    if (eventTimer_ <= 0) {
      spawnEvent();
      eventTimer_ = -1;
    }
  }

  if (!scene_->rare.empty() && !rareAlive) {
    if (rareTimer_ < 0) rareTimer_ = rng_.range(scene_->rareInterval.first, scene_->rareInterval.second);
    rareTimer_ -= dt;
    if (rareTimer_ <= 0) {
      spawnRare();
      rareTimer_ = -1;
    }
  }

  std::vector<std::function<void(World&)>> callbacks;
  for (auto& r : restock_) r.left -= dt;  // what a catastrophe wiped out comes back, one by one
  for (size_t i = restock_.size(); i-- > 0;) {
    if (restock_[i].left > 0) continue;
    callbacks.push_back(std::move(restock_[i].fn));
    restock_.erase(restock_.begin() + static_cast<std::ptrdiff_t>(i));
  }
  for (auto& e : entities_) {
    if (e->dead && e->onDeath) callbacks.push_back(std::move(e->onDeath));
  }
  std::erase_if(entities_, [](const auto& e) { return e->dead; });
  for (auto& cb : callbacks) cb(*this);
  flushIncoming();
}

// --------------------------------------------------------------- mountains ---

void World::buildTerrain() {
  const SceneDef& sc = *scene_;
  const double H = h_;
  auto rowAt = [&](double climb) { return static_cast<int>(std::lround(H - 1 - climb * H)); };
  const int floorRow = std::max(seabedY_ - 1, 0);  // lowest row the skyline may have
  const int minRow = std::clamp(rowAt(sc.peakHeight), 0, floorRow);
  const int baseRow = std::clamp(rowAt(sc.treeline + 0.05), minRow, floorRow);

  // Peaks of different heights with their own slopes on either side; the skyline follows the
  // highest of them and falls to the foothills between them.
  struct Peak { double x, row, left, right; };
  const int n = std::clamp(w_ / 30, 1, 7);
  const int tallest = rng_.rangeInt(0, n - 1);
  std::vector<Peak> peaks;
  for (int i = 0; i < n; ++i) {
    const double span = static_cast<double>(w_) / n;
    peaks.push_back({(i + 0.5) * span + rng_.range(-0.3, 0.3) * span,
                     i == tallest ? minRow : minRow + (baseRow - minRow) * rng_.range(0.0, 0.65),
                     rng_.range(0.32, 0.62), rng_.range(0.32, 0.62)});
  }
  const double ph[4] = {rng_.range(0, 6.28), rng_.range(0, 6.28), rng_.range(0, 6.28), rng_.range(0, 6.28)};
  const double amp = std::max(0.8, H * 0.03);

  const size_t cols = static_cast<size_t>(w_);
  ridge_.assign(cols, baseRow);
  treeRow_.assign(cols, 0);
  snowRow_.assign(cols, 0);
  side_.assign(cols, 1);
  horizonY_ = 0;
  for (int x = 0; x < w_; ++x) {
    double v = baseRow + 1.2 * std::sin(x * 0.07 + ph[0]);
    const Peak* nearest = &peaks[0];
    for (const Peak& p : peaks) {
      const double dx = x - p.x;
      v = std::min(v, p.row + std::fabs(dx) * (dx < 0 ? p.left : p.right));
      if (std::fabs(dx) < std::fabs(x - nearest->x)) nearest = &p;
    }
    int r = static_cast<int>(std::lround(v));
    if (r < baseRow - 1) r += static_cast<int>(hash2(x / 2, 91) % 3) - 1;  // ragged rock
    ridge_[x] = std::clamp(r, minRow, floorRow);
    side_[x] = x < nearest->x ? -1 : 1;
    horizonY_ = std::max(horizonY_, ridge_[x]);
    const int tree = static_cast<int>(std::lround(rowAt(sc.treeline) + amp * (std::sin(x * 0.11 + ph[2]) + 0.6 * std::sin(x * 0.31 + ph[3]))));
    const int snow = static_cast<int>(std::lround(rowAt(sc.snowline) + amp * (std::sin(x * 0.09 + ph[3]) + 0.6 * std::sin(x * 0.27 + ph[2]))));
    treeRow_[x] = std::clamp(tree, 0, h_);
    snowRow_[x] = std::clamp(std::min(snow, treeRow_[x] - 2), 0, h_);
  }
  const int treeMin = *std::min_element(treeRow_.begin(), treeRow_.end());
  const int treeMax = *std::max_element(treeRow_.begin(), treeRow_.end());
  const int snowMin = *std::min_element(snowRow_.begin(), snowRow_.end());
  const int snowMax = *std::max_element(snowRow_.begin(), snowRow_.end());

  // The rows each zone spans (feet rows; for the air zones the lowest row of the sprite).
  auto band = [&](Zone z, int lo, int hi) {
    lo = std::clamp(lo, 0, std::max(h_ - 1, 0));
    zoneLo_[static_cast<int>(z)] = lo;
    zoneHi_[static_cast<int>(z)] = std::clamp(hi, lo, std::max(h_ - 1, 0));
  };
  const int streamBank = std::max(riverTopY_ - 1, seabedY_);
  band(Zone::Meadow, seabedY_, streamBank);
  band(Zone::Forest, treeMin, seabedY_ - 1);
  band(Zone::Woods, treeMin, streamBank);
  band(Zone::Rock, snowMin, treeMax);
  band(Zone::Snow, minRow, snowMax);
  band(Zone::Alpine, minRow, treeMax);
  band(Zone::Sky, 0, snowMax);
  band(Zone::Air, 0, treeMax);
  band(Zone::LowAir, treeMin, streamBank);
  surfaceY_ = std::clamp((treeMin + treeMax) / 2, 0, h_);  // the air above the tree line
  scar_.assign(cols * static_cast<size_t>(h_), 0.0f);
}

int World::ridgeRow(int x) const {
  if (ridge_.empty()) return seabedY_;
  return ridge_[static_cast<size_t>(std::clamp(x, 0, w_ - 1))];
}

Zone World::zoneAt(int x, int y) const {
  if (ridge_.empty() || x < 0 || x >= w_ || y < 0 || y >= h_) return Zone::None;
  const size_t i = static_cast<size_t>(x);
  if (y < ridge_[i]) return Zone::None;
  if (y >= seabedY_) return Zone::Meadow;
  return y < snowRow_[i] ? Zone::Snow : y < treeRow_[i] ? Zone::Rock : Zone::Forest;
}

bool World::fits(const Entity& e, double x, double top) const {
  if (ridge_.empty()) return true;
  const int col = std::clamp(static_cast<int>(std::floor(x + e.width() / 2.0)), 0, w_ - 1);
  const int row = static_cast<int>(std::lround(top));
  return ridge_[static_cast<size_t>(col)] <= row &&
         zoneHolds(e.zone, zoneAt(col, row + e.height() - 1));
}

int World::depthFor(double feetRow) const {
  return 3 + static_cast<int>(std::clamp((h_ - 1 - feetRow) * 20.0 / std::max(h_, 1), 0.0, 20.0));
}

void World::pickLane(Entity& e) {
  const int zi = static_cast<int>(e.zone);
  for (int tries = 0; tries < 10; ++tries) {
    const double top = rng_.rangeInt(zoneLo_[zi], zoneHi_[zi]) - e.height() + 1;
    if (fits(e, e.x, top)) { e.laneTarget = top; return; }
  }
}

void World::placeInZone(Entity& e, bool keepX, bool enter, bool right) {
  const int zi = static_cast<int>(e.zone);
  if (isAirZone(e.zone)) {  // flyers: anywhere in their band
    e.rowLo = zoneLo_[zi];
    e.rowHi = std::max<double>(zoneHi_[zi] - e.height() + 1, e.rowLo);
    e.y = e.anchorY = rng_.rangeInt(static_cast<int>(e.rowLo), static_cast<int>(e.rowHi));
    return;
  }
  const bool walks = e.vx != 0;
  for (int tries = 0; tries < 80; ++tries) {
    double x = keepX ? e.x : rng_.range(0, std::max(w_ - e.width(), 0));
    if (!keepX && enter && walks && tries == 0) x = right ? -e.width() : w_;  // walks in from its side
    const int feet = rng_.rangeInt(zoneLo_[zi], zoneHi_[zi]);
    const double top = feet - e.height() + 1;
    if (!fits(e, x, top)) continue;
    e.x = x;
    e.y = e.anchorY = top;
    e.z = depthFor(feet);
    return;
  }
  // Nothing fitted by luck: take the first row that fits at its column, or the foot of the zone.
  for (int feet = zoneHi_[zi]; feet >= zoneLo_[zi]; --feet) {
    if (!fits(e, e.x, feet - e.height() + 1)) continue;
    e.y = e.anchorY = feet - e.height() + 1;
    e.z = depthFor(feet);
    return;
  }
  e.y = e.anchorY = zoneHi_[zi] - e.height() + 1;
  e.z = depthFor(zoneHi_[zi]);
}

double World::scarAt(int x, int y) const {
  if (scar_.empty() || x < 0 || x >= w_ || y < 0 || y >= h_) return 0;
  return scar_[static_cast<size_t>(y) * w_ + x];
}

void World::slideStep(Entity& e, double dt) {
  constexpr double kWarn = 3.0;     // seconds of cracking and creaking before the slab goes
  constexpr double kSettle = 5.0;   // seconds the cloud lingers once the slide has come to rest
  const double bottom = h_ - 1;
  if (!slide_.active) {  // starts high on a snowy flank and heads downhill
    slide_ = Slide{};
    slide_.active = true;
    std::vector<int> snowy;
    for (int x = 2; x < w_ - 2; ++x) {
      if (ridge_[static_cast<size_t>(x)] < snowRow_[static_cast<size_t>(x)] - 1) snowy.push_back(x);
    }
    int x0 = w_ / 2;
    if (!snowy.empty()) {
      x0 = snowy[static_cast<size_t>(rng_.rangeInt(0, static_cast<int>(snowy.size()) - 1))];
    } else {
      for (int x = 0; x < w_; ++x) if (ridge_[static_cast<size_t>(x)] < ridge_[static_cast<size_t>(x0)]) x0 = x;
    }
    const int left = ridgeRow(x0 - 6), right = ridgeRow(x0 + 6);  // the lower side is downhill
    slide_.dir = left > right ? -1 : right > left ? 1 : (rng_.chance(0.5) ? 1 : -1);
    slide_.x0 = x0;
    slide_.y0 = ridgeRow(x0) + 1;
    slide_.gradient = rng_.range(0.4, 0.9);
    const double rows = std::max(bottom - slide_.y0, 1.0);
    const double room = slide_.dir > 0 ? w_ - 4 - x0 : x0 - 3;  // keep the swath on the screen
    slide_.gradient = std::clamp(room / rows, 0.0, slide_.gradient);
    slide_.wobble = rng_.range(0, 6.28);
    slide_.head = slide_.lastHead = slide_.y0;
  }
  const double rows = std::max(bottom - slide_.y0, 1.0);
  // The middle of the swath at a row, and its half width, which grows downhill as the snow fans out.
  auto middle = [&](double row) {
    const double prog = std::clamp((row - slide_.y0) / rows, 0.0, 1.0);
    return slide_.x0 + slide_.dir * slide_.gradient * (row - slide_.y0) +
           1.8 * std::sin((row - slide_.y0) * 0.33 + slide_.wobble) * (0.4 + prog);
  };
  auto halfWidth = [&](double row) { return 1.5 + 5.0 * std::clamp((row - slide_.y0) / rows, 0.0, 1.0); };

  if (e.age < kWarn) {  // the slab cracks: snow trickles and puffs up where it is about to let go
    slideLevel_ = 0.15 + 0.35 * e.age / kWarn;
    e.x = slide_.x0 - e.width() / 2.0;
    e.y = slide_.y0 - e.height() / 2.0;
    slideX_ = slide_.x0;
    slideY_ = slide_.y0;
    slide_.puffs += 6 * dt;
    for (; slide_.puffs >= 1; slide_.puffs -= 1) {
      const double x = slide_.x0 + rng_.range(-3, 3);
      const double y = slide_.y0 + rng_.range(0, 2);
      const double vx = rng_.range(-1.5, 1.5);
      const double vy = -rng_.range(0.5, 1.5);
      spawnEffect("snowpuff", x, y, 1, vx, vy);
    }
    return;
  }
  if (slide_.endedAt < 0) {
    const double speed = std::min(3.5 + 2.5 * (e.age - kWarn), 11.0);
    slide_.head = std::min(bottom, slide_.head + speed * dt);
    const double cx = middle(slide_.head), hw = halfWidth(slide_.head);
    slideX_ = cx;
    slideY_ = slide_.head;
    // The swath: every row the head has passed is covered with snow and rubble.
    for (int row = static_cast<int>(std::floor(slide_.lastHead)); row <= static_cast<int>(std::floor(slide_.head)); ++row) {
      if (row < 0 || row >= h_) continue;
      const double c = middle(row), half = halfWidth(row);
      for (int x = static_cast<int>(std::lround(c - half)); x <= static_cast<int>(std::lround(c + half)); ++x) {
        if (x >= 0 && x < w_ && row >= ridge_[static_cast<size_t>(x)]) scar_[static_cast<size_t>(row) * w_ + x] = 1.0f;
      }
    }
    // It buries what stands in its way: animals, trees and bushes. Flyers get out of the way.
    const double top = slide_.lastHead - 1, bot = slide_.head + 1;
    const double x0 = cx - hw - 1, x1 = cx + hw + 1;
    for (auto& other : entities_) {
      Entity& o = *other;
      if (o.dead || o.isRare || !o.destructible || isAirZone(o.zone)) continue;
      if (!o.life && o.zone == Zone::None && !o.grounded) continue;  // effects
      if (o.x + o.width() <= x0 || o.x >= x1 || o.y + o.height() <= top || o.y >= bot) continue;
      if (o.life && !isAsleep(o)) {  // an animal under the snow cries out
        ++squeals_;
        emit(EventKind::Squeal, o.x + o.width() / 2.0, o.y + o.height() / 2.0, o.z);
      }
      claim(o, "snowpuff");
    }
    // Powder billows up around the head, and rock and uprooted trees tumble out of the forest.
    slide_.puffs += 36 * dt;
    for (; slide_.puffs >= 1; slide_.puffs -= 1) {
      const double x = cx + rng_.range(-hw, hw);
      const double y = slide_.head - rng_.range(0, 3);
      const double vx = rng_.range(-3, 3);
      const double vy = -rng_.range(0.5, 3);
      spawnEffect("snowpuff", x, y, 1, vx, vy);
    }
    const Zone here = zoneAt(static_cast<int>(std::lround(cx)), static_cast<int>(slide_.head));
    if (here != Zone::Snow && rng_.chance(14 * dt)) {
      const double x = cx + rng_.range(-hw, hw);
      const double vx = rng_.range(-5, 5);
      const double vy = -rng_.range(1.5, 4);
      spawnEffect("debris", x, slide_.head - 1, 1, vx, vy);
    }
    slide_.lastHead = slide_.head;
    slideLevel_ = 1.0;
    e.x = cx - e.width() / 2.0;
    e.y = slide_.head - e.height() * 0.65;
    if (slide_.head >= bottom) slide_.endedAt = e.age;
    return;
  }
  // The slide has reached the stream and comes to rest in a billowing cloud that slowly thins.
  const double since = e.age - slide_.endedAt;
  slideLevel_ = std::max(0.0, 1.0 - since / kSettle);
  slide_.puffs += 14 * (1 - since / kSettle) * dt;
  for (; slide_.puffs >= 1; slide_.puffs -= 1) {
    const double x = e.x + rng_.range(0, e.width());
    const double y = bottom - rng_.range(0, 4);
    const double vx = rng_.range(-3, 3);
    const double vy = -rng_.range(0.5, 2.5);
    spawnEffect("snowpuff", x, y, 1, vx, vy);
  }
  if (since > kSettle) {
    slide_.active = false;
    slideLevel_ = 0;
    e.dead = true;
  }
}

// ---------------------------------------------------------------- render ---

void World::renderBackground(Frame& out, Style style, const Light& light) const {
  const SceneDef& sc = *scene_;
  // The scene's colors are its daytime look; the light turns them into the current look.
  const Light skyLight = sc.airless ? Light{} : light;  // an airless sky does not change with the day
  const Rgb skyTop = lerp(backdrop(sc.skyTop, skyLight), Rgb{110, 70, 130}, light.glow * 0.3);
  const Rgb skyLow = lerp(backdrop(sc.skyLow, skyLight), Rgb{255, 150, 80}, light.glow * 0.55);
  const Rgb mediumTop = backdrop(sc.mediumTop, light), mediumDeep = backdrop(sc.mediumDeep, light);
  const Rgb groundA = backdrop(sc.groundA, light), groundB = backdrop(sc.groundB, light);
  const Rgb surfaceFg = backdrop(sc.surfaceFg, light);
  const Rgb riverTop = backdrop(sc.riverTop, light), riverDeep = backdrop(sc.riverDeep, light);

  // In a mountain scene the sky reaches down to the lowest foothill; the terrain is drawn over it
  // afterwards, so the sun can set behind the peaks.
  const int skyEnd = sc.mountains ? horizonY_ : surfaceY_;
  for (int y = 0; y < h_; ++y) {
    for (int x = 0; x < w_; ++x) {
      Cell c;
      const uint32_t h = hash2(x, y);
      if (sc.mountains && y >= skyEnd) {
        c.bg = skyLow;
      } else if (y < skyEnd) {
        c.bg = lerp(skyTop, skyLow, skyEnd > 1 ? double(y) / (skyEnd - 1) : 1.0);
        if (sc.starDensity > 0 && light.stars > 0.2 && h % static_cast<uint32_t>(sc.starDensity) == 0) {
          const bool bright = std::sin(time_ * 2.0 + (h >> 8)) > 0;  // twinkling stars
          c.ch = bright ? U'*' : U'.';
          c.fg = lerp(c.bg, bright ? Rgb{250, 250, 220} : Rgb{150, 150, 170}, light.stars);
        }
      } else if (riverRows_ > 0 && y >= riverTopY_) {  // river: flowing ripples
        c = riverCell(x, y, riverRows_ > 1 ? double(y - riverTopY_) / (riverRows_ - 1) : 0.0, time_,
                      sc.riverFlow, riverTop, riverDeep);
      } else if (y >= seabedY_) {
        const int row = y - seabedY_;
        const int dug = craterRows(x);
        c.bg = (y == seabedY_) ? groundA : groundB;
        const auto& g = sc.groundGlyphs;
        c.ch = g.empty() ? U' ' : g[h % g.size()];
        c.fg = scale(c.bg, 1.35);
        if (row < dug) {  // dug out: open sky with the crater walls drawn as slopes
          c.bg = skyLow;
          c.ch = craterRows(x - 1) <= row ? U'\\' : craterRows(x + 1) <= row ? U'/' : U' ';
          c.fg = scale(groundA, 0.9);
        } else if (row == dug && dug > 0) {
          c.bg = groundB;  // freshly exposed, darker floor
        }
      } else {
        const double t = double(y - surfaceY_) / std::max(seabedY_ - surfaceY_, 1);
        c.bg = lerp(mediumTop, mediumDeep, std::min(t * 1.2, 1.0));
        if (y == surfaceY_ + 1 && hash2(x + static_cast<int>(time_ * 3), y) % 5 == 0) {
          c.ch = U'.';
          c.fg = scale(surfaceFg, 0.7);
        }
      }
      if (const double m = mudAt(x); m > 0.01 && y >= seabedY_) {  // the flood has been here
        const Rgb mud = backdrop({112, 84, 52}, light);
        c.bg = lerp(c.bg, mud, (riverRows_ > 0 && y >= riverTopY_ ? 0.55 : 0.85) * m);
        c.fg = scale(c.bg, 1.25);
        if (y < riverTopY_ || riverRows_ == 0) c.ch = h % 4 == 0 ? U'.' : h % 7 == 0 ? U',' : U' ';
      }
      if (hasMedium_ && y == surfaceY_ && sc.surfaceGlyphs.size() == 3) {  // animated waterline
        const double v = std::sin(x * 0.45 + time_ * 1.6) + 0.5 * std::sin(x * 0.17 - time_ * 0.7);
        c.ch = v > 0.5 ? sc.surfaceGlyphs[0] : v > -0.5 ? sc.surfaceGlyphs[1] : sc.surfaceGlyphs[2];
        c.fg = surfaceFg;
        c.bg = mediumTop;
      }
      if (style != Style::Full) c.defaultBg = true;  // no backdrop in the terminal styles
      if (style == Style::Mono) c.defaultFg = true;
      out.at(x, y) = c;
    }
  }
}

void World::renderCelestial(Frame& out, Style style, const Light& light) const {
  const int skyEnd = scene_->mountains ? horizonY_ : surfaceY_;
  if (!scene_->dayNight || skyEnd <= 0 || overcast_ > 0.6) return;
  constexpr double kPi = 3.14159265358979;
  const bool byDay = phase_ >= 0.25 && phase_ <= 0.75;
  // How far along its arc the body is: 0 as it rises, 1 as it sets.
  const double u = byDay ? (phase_ - 0.25) / 0.5 : std::fmod(phase_ + 0.25, 1.0) / 0.5;
  auto sprite = pack_->find(byDay ? scene_->sunSprite : scene_->moonSprite);
  if (!sprite) return;
  Entity body;
  body.sprite = sprite;
  body.glow = true;
  body.fg = sprite->props().color("color", {255, 240, 180});
  body.x = u * (w_ - 1) - sprite->width() / 2.0;
  // At the horizon the whole body is just below it; it climbs to the top of the sky at mid-arc.
  // In a sky lower than the body it stops with its feet on the sky's last row and its top cut off.
  const double peak = std::min(0.0, static_cast<double>(skyEnd - sprite->height()));
  body.y = skyEnd - (skyEnd - peak) * std::sin(kPi * u);
  blit(out, body, style, light, skyEnd);  // rows below the horizon stay hidden
}

void World::renderTerrain(Frame& out, Style style, const Light& light) const {
  const SceneDef& sc = *scene_;
  const Rgb groundA = backdrop(sc.groundA, light), groundB = backdrop(sc.groundB, light);
  const Rgb forestA = backdrop(sc.forestA, light), forestB = backdrop(sc.forestB, light);
  const Rgb rockA = backdrop(sc.rockA, light), rockB = backdrop(sc.rockB, light);
  const Rgb snowA = backdrop(sc.snowA, light), snowB = backdrop(sc.snowB, light);
  const Rgb riverTop = backdrop(sc.riverTop, light), riverDeep = backdrop(sc.riverDeep, light);
  const Rgb slideSnow = backdrop({244, 248, 252}, light), rubble = backdrop({120, 98, 78}, light);
  auto glyph = [](const std::u32string& set, uint32_t h) { return set.empty() ? U' ' : set[h % set.size()]; };

  for (int x = 0; x < w_; ++x) {
    const size_t xi = static_cast<size_t>(x);
    const int top = ridge_[xi];
    for (int y = top; y < h_; ++y) {
      const uint32_t h = hash2(x, y);
      const Zone z = zoneAt(x, y);
      Cell c;
      if (riverRows_ > 0 && y >= riverTopY_) {
        c = riverCell(x, y, riverRows_ > 1 ? double(y - riverTopY_) / (riverRows_ - 1) : 0.0, time_,
                      sc.riverFlow, riverTop, riverDeep);
      } else {
        if (z == Zone::Meadow) {
          c.bg = y == seabedY_ ? groundA : groundB;
          c.ch = glyph(sc.groundGlyphs, h);
        } else if (z == Zone::Forest) {
          c.bg = lerp(forestA, forestB, double(y - treeRow_[xi]) / std::max(seabedY_ - treeRow_[xi], 1));
          c.ch = glyph(sc.forestGlyphs, h);
        } else if (z == Zone::Rock) {
          c.bg = lerp(rockA, rockB, double(y - snowRow_[xi]) / std::max(treeRow_[xi] - snowRow_[xi], 1));
          c.ch = glyph(sc.rockGlyphs, h);
        } else {
          c.bg = lerp(snowA, snowB, double(y - top) / std::max(snowRow_[xi] - top, 1));
          c.ch = glyph(sc.snowGlyphs, h);
        }
        if (side_[xi] > 0 && z != Zone::Meadow) c.bg = scale(c.bg, 0.86);  // the far flank is in shadow
        c.fg = (z == Zone::Rock || z == Zone::Snow) ? scale(c.bg, 0.74) : scale(c.bg, 1.4);
        if (z == Zone::Rock || z == Zone::Snow) {  // gullies run down the flank from the peak
          const int diag = side_[xi] < 0 ? x + y : x - y;
          if (((diag % 8) + 8) % 8 == 0 && h % 3 != 0) c.ch = side_[xi] < 0 ? U'/' : U'\\';
        }
        if (y == top && z != Zone::Meadow) {  // the skyline
          const int l = ridge_[static_cast<size_t>(std::max(x - 1, 0))], r = ridge_[static_cast<size_t>(std::min(x + 1, w_ - 1))];
          c.ch = (l > top && r > top) ? U'^' : l > r ? U'/' : r > l ? U'\\' : U'-';
          c.fg = scale(c.bg, z == Zone::Snow ? 0.62 : 0.55);
        }
      }
      if (const double s = scarAt(x, y); s > 0.01) {  // an avalanche has been through
        const double t = std::min(1.0, s * 1.3);
        const uint32_t q = hash2(x * 3, y * 7);
        c.bg = lerp(c.bg, slideSnow, t);
        c.fg = lerp(c.fg, q % 5 == 0 ? rubble : scale(slideSnow, 0.72), t);
        c.ch = q % 5 == 0 ? U'o' : q % 3 == 0 ? U'*' : q % 2 == 0 ? U':' : U'.';
      }
      if (style != Style::Full) c.defaultBg = true;
      if (style == Style::Mono) c.defaultFg = true;
      out.at(x, y) = c;
    }
  }
}

void World::render(Frame& out, Style style) const {
  if (fireplace_) {  // an interior lit by its own fire: no sky, no sprites
    fireplace_->render(out, style);
    return;
  }
  out.resize(w_, h_);
  const Light l = light();
  renderBackground(out, style, l);
  renderCelestial(out, style, l);
  if (scene_->mountains) renderTerrain(out, style, l);

  std::vector<const Entity*> order;
  order.reserve(entities_.size());
  for (const auto& e : entities_) {
    if (visibleNow(*e, l, scene_->dayNight)) order.push_back(e.get());
  }
  std::stable_sort(order.begin(), order.end(),
                   [](const Entity* a, const Entity* b) { return a->z > b->z; });
  // In a city the skyline, the railway and the street come between the far things (sky, clouds,
  // planes) and the near ones (people, cars, shops).
  // Vehicles on the side streets (z 24) are drawn between the side streets and the viaduct, so that
  // they pass under it.
  constexpr int kCityZ = 25, kStreetZ = 23;
  bool backDrawn = !scene_->city, streetDrawn = !scene_->city;
  for (const Entity* e : order) {
    if (!backDrawn && e->z < kCityZ) {
      renderCityBack(out, style, l);
      backDrawn = true;
    }
    if (!streetDrawn && e->z < kStreetZ) {
      renderStreet(out, style, l);
      streetDrawn = true;
    }
    blit(out, *e, style, l, h_, e->behindRidge && !ridge_.empty() ? &ridge_ : nullptr);
  }
  if (!backDrawn) renderCityBack(out, style, l);
  if (!streetDrawn) renderStreet(out, style, l);
  renderToxin(out, style, l);
  renderFlood(out, style, l);
  renderTongues(out, style, l);
  if (flashing()) {  // lightning: everything lights up, or flips its colors in the terminal styles
    for (int y = 0; y < h_; ++y) {
      for (int x = 0; x < w_; ++x) {
        Cell& c = out.at(x, y);
        if (style == Style::Full) {
          c.fg = lerp(c.fg, Rgb{255, 255, 255}, 0.75);
          c.bg = lerp(c.bg, Rgb{255, 255, 255}, 0.75);
        } else {
          c.reverse = !c.reverse;
        }
      }
    }
  }
}

}  // namespace dio
