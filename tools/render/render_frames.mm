/// @file render_frames.mm
/// @brief Development tool (macOS only): runs a scene headless and writes PNG pictures of its frames.
///
/// It is what makes the stills and the videos of the README, the manual and the project page
/// (see scripts/render-stills.sh, which builds and calls it, and "Pictures" in docs/ai/conventions.md).
/// It is not part of the product and not built by CMake: it needs CoreGraphics and CoreText, and only
/// reads what the core's public interface gives (`World::render`), so it can never change a scene.
///
/// usage: render_frames SCENE SEED WxH TIME STYLE EVENT...
///   SCENE  a scene name (aquarium, forest, desert, mountains, city, moon, fireplace)
///   SEED   the world's seed (the same seed gives the same picture on every machine)
///   WxH    size of the scene in cells, e.g. 100x40
///   TIME   day | night | an hour from 0 to 24
///   STYLE  full | terminal | mono (the render styles of the app)
///   EVENT  f@T            the scene's action at T seconds
///          x@T            the first catastrophe at T seconds
///          X@T            the second catastrophe at T seconds
///          shot@T=FILE    write the frame at T seconds to FILE (PNG); events may come in any order
/// Every cell is 12 by 24 pixels, drawn in Menlo, so a 100x40 scene is a 1200x960 picture.

#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/assets.h"
#include "core/world.h"

using namespace dio;

namespace {

/// Width and height of one cell in pixels (the font is a little larger than the cell is high: Menlo's height is 1.2 times its size
/// plus a line gap, and the cell is the classic terminal 1:2).
constexpr int kCellW = 12, kCellH = 24;

/// Draws `f` with one cell per `kCellW` x `kCellH` pixels (background first, then the glyph, bold where the cell is bold) and writes it as
/// a PNG. Returns false if the file cannot be written.
bool writePng(const Frame& f, const std::string& path) {
  const int width = f.width() * kCellW, height = f.height() * kCellH;
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef ctx = CGBitmapContextCreate(nullptr, static_cast<size_t>(width), static_cast<size_t>(height), 8, 0, space,
                                           static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little);
  CTFontRef regular = CTFontCreateWithName(CFSTR("Menlo"), 20, nullptr);
  CTFontRef bold = CTFontCreateWithName(CFSTR("Menlo-Bold"), 20, nullptr);
  CGContextSetRGBFillColor(ctx, 0, 0, 0, 1);
  CGContextFillRect(ctx, CGRectMake(0, 0, width, height));
  for (int y = 0; y < f.height(); ++y) {
    for (int x = 0; x < f.width(); ++x) {
      const Cell& c = f.at(x, y);
      Rgb fg = c.defaultFg ? Rgb{200, 200, 200} : c.fg;  // (the terminal's own colors: light grey on black)
      Rgb bg = c.defaultBg ? Rgb{0, 0, 0} : c.bg;
      if (c.reverse) std::swap(fg, bg);
      const CGFloat top = height - (y + 1) * kCellH;
      CGContextSetRGBFillColor(ctx, bg.r / 255.0, bg.g / 255.0, bg.b / 255.0, 1);
      CGContextFillRect(ctx, CGRectMake(x * kCellW, top, kCellW, kCellH));
      if (c.ch == U' ' || c.ch == 0) continue;
      const UniChar unit = static_cast<UniChar>(c.ch);
      CGGlyph glyph = 0;
      CTFontRef font = c.bold ? bold : regular;
      if (!CTFontGetGlyphsForCharacters(font, &unit, &glyph, 1)) continue;  // a glyph the font lacks stays empty
      CGContextSetRGBFillColor(ctx, fg.r / 255.0, fg.g / 255.0, fg.b / 255.0, 1);
      CGPoint at = CGPointMake(x * kCellW, top + 6);
      CTFontDrawGlyphs(font, &glyph, &at, 1, ctx);
    }
  }
  CGImageRef image = CGBitmapContextCreateImage(ctx);
  NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
  CGImageDestinationRef dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
  bool ok = dest != nullptr;
  if (ok) {
    CGImageDestinationAddImage(dest, image, nullptr);
    ok = CGImageDestinationFinalize(dest);
    CFRelease(dest);
  }
  CGImageRelease(image);
  CFRelease(regular);
  CFRelease(bold);
  CGContextRelease(ctx);
  CGColorSpaceRelease(space);
  return ok;
}

/// One thing to do at a time of the run.
struct Event {
  double time = 0;       ///< when, in seconds of the world's own time
  std::string what;      ///< `f`, `x`, `X` or `shot`
  std::string file;      ///< where a `shot` goes
  bool done = false;     ///< already done
};

/// Prints the usage and returns the exit code for a wrong command line.
int usage() {
  std::fprintf(stderr, "usage: render_frames SCENE SEED WxH day|night|HOUR full|terminal|mono [f@T] [x@T] [X@T] [shot@T=FILE]...\n");
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) return usage();
  AssetPack pack = AssetPack::embedded();
  const auto scene = pack.scene(argv[1]);
  if (!scene) {
    std::fprintf(stderr, "render_frames: no scene called %s\n", argv[1]);
    return 2;
  }
  int width = 0, height = 0;
  char tail = 0;
  if (std::sscanf(argv[3], "%dx%d%c", &width, &height, &tail) != 2 || width < 1 || height < 1) return usage();
  World world(pack, scene, width, height, static_cast<uint64_t>(std::atoll(argv[2])));
  const std::string time = argv[4];
  if (time == "night") world.setTimeMode(World::TimeMode::Night);
  else if (time == "day") world.setTimeMode(World::TimeMode::Day);
  else world.setHour(std::atof(time.c_str()));
  const std::string styleName = argv[5];
  const dio::Style style = styleName == "terminal" ? dio::Style::Terminal : styleName == "mono" ? dio::Style::Mono : dio::Style::Full;

  std::vector<Event> events;
  double end = 0;
  for (int i = 6; i < argc; ++i) {
    const std::string arg = argv[i];
    const size_t at = arg.find('@');
    if (at == std::string::npos) return usage();
    Event e;
    e.what = arg.substr(0, at);
    const std::string rest = arg.substr(at + 1);
    const size_t eq = rest.find('=');
    e.time = std::atof(rest.substr(0, eq).c_str());
    if (eq != std::string::npos) e.file = rest.substr(eq + 1);
    if ((e.what == "shot") != !e.file.empty() || (e.what != "shot" && e.what != "f" && e.what != "x" && e.what != "X")) return usage();
    end = std::max(end, e.time);
    events.push_back(e);
  }

  Frame frame;
  constexpr double kStep = 0.05;  // the world's own tick: a picture at T is after T / 0.05 steps
  for (double t = 0; t <= end + 1e-9; t += kStep) {
    for (Event& e : events) {
      if (e.done || t + 1e-9 < e.time) continue;
      e.done = true;
      if (e.what == "f") world.interact();
      else if (e.what == "x") world.triggerRare(RarePick::Common);
      else if (e.what == "X") world.triggerRare(RarePick::Other);
      else {
        world.render(frame, style);
        if (!writePng(frame, e.file)) {
          std::fprintf(stderr, "render_frames: cannot write %s\n", e.file.c_str());
          return 1;
        }
      }
    }
    world.step(kStep);
  }
  return 0;
}
