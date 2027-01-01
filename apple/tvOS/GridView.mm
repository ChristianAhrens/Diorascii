/// @file GridView.mm
/// @brief A view that draws a dio::Frame as a grid of monospace character cells.

#import "GridView.h"

#import <CoreText/CoreText.h>

#include <unordered_map>

/// A glyph ready to draw: the font that has it (the grid font or a fallback) and its index.
struct CachedGlyph {
  CTFontRef font = nullptr;
  CGGlyph glyph = 0;
};

@implementation GridView {
  /// The frame to draw.
  dio::Frame _frame;
  /// Regular and bold font, and the size of one cell in points.
  UIFont* _font;
  UIFont* _boldFont;
  CGSize _cell;
  /// Distance from the top of a cell to the text baseline.
  CGFloat _baseline;
  /// Where the grid starts: the view's top-left corner plus half of the remainder that is too
  /// small for another cell, on the pixel grid.
  CGPoint _origin;
  /// Device pixels per point (1 at 1080p, 2 at 4K); everything is placed on this grid.
  CGFloat _scale;
  int _columns, _rows;
  /// Glyph lookups, keyed by code point and weight, so a frame costs no text layout.
  std::unordered_map<uint64_t, CachedGlyph> _glyphs;
  /// Keeps the fallback fonts that glyphs refer to alive.
  NSMutableArray* _fallbackFonts;
}

/// Columns and rows of the grid on a 16:9 screen. tvOS lays out 1080p and 4K alike in 1920 by
/// 1080 points (4K only draws the same cells with twice the pixels), so a cell is exactly 10 by
/// 20 points and the grid fills the screen to the last point: 192 by 54 cells. The font size
/// follows from the cell width.
static const int kTargetColumns = 192;
static const int kTargetRows = 54;

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.backgroundColor = UIColor.blackColor;
    self.opaque = YES;
    self.clearsContextBeforeDrawing = NO;
    _scale = UIScreen.mainScreen.scale;
    // The advance of a monospaced font is proportional to its size: measure it once at a
    // reference size and scale the font so that kTargetColumns cells span the screen.
    const CGFloat reference = 100;
    const CGFloat ratio =
        [@"M" sizeWithAttributes:@{
                 NSFontAttributeName : [UIFont monospacedSystemFontOfSize:reference weight:UIFontWeightRegular]
               }].width / reference;
    const CGSize screen = UIScreen.mainScreen.bounds.size;
    const CGFloat size = screen.width / kTargetColumns / ratio;
    _font = [UIFont monospacedSystemFontOfSize:size weight:UIFontWeightRegular];
    _boldFont = [UIFont monospacedSystemFontOfSize:size weight:UIFontWeightBold];
    // Cells are whole points, so neighbouring backgrounds meet without anti-aliased seams and
    // every glyph sits at the same offset inside its cell. The font's own line height is a little
    // shorter than the cell; the text is centred in it.
    _cell = CGSizeMake(screen.width / kTargetColumns, screen.height / kTargetRows);
    _baseline = _font.ascender + (_cell.height - _font.lineHeight) / 2;
    _fallbackFonts = [NSMutableArray array];
  }
  return self;
}

/// The view must be focusable: on tvOS the Siri Remote's touches and presses only reach a view
/// that has focus (or its ancestors), so without this the remote would do nothing.
- (BOOL)canBecomeFocused {
  return YES;
}

- (void)didUpdateFocusInContext:(UIFocusUpdateContext*)context withAnimationCoordinator:(UIFocusAnimationCoordinator*)coordinator {
  [super didUpdateFocusInContext:context withAnimationCoordinator:coordinator];
#ifndef NDEBUG
  NSLog(@"DIORASCII-INPUT focus changed: grid focused=%d", self.isFocused);
#endif
}

- (UIFocusEffect*)focusEffect {
  return nil;  // no highlight around the whole screen
}

/// Rounds a length to whole device pixels.
- (CGFloat)snap:(CGFloat)value {
  return round(value * _scale) / _scale;
}

- (void)layoutSubviews {
  [super layoutSubviews];
  // The whole view, not the safe area: current televisions do not overscan, and the safe area's
  // margins would show as black borders around the picture.
  const CGRect area = self.bounds;
  // The small addend keeps an exact fit from rounding down to one cell less.
  _columns = MAX(1, static_cast<int>(area.size.width / _cell.width + 1e-6));
  _rows = MAX(1, static_cast<int>(area.size.height / _cell.height + 1e-6));
  _origin = CGPointMake([self snap:area.origin.x + (area.size.width - _columns * _cell.width) / 2],
                        [self snap:area.origin.y + (area.size.height - _rows * _cell.height) / 2]);
}

- (int)columns { return _columns; }
- (int)rows { return _rows; }

- (void)showFrame:(const dio::Frame&)frame {
  _frame = frame;
  [self setNeedsDisplay];
}

/// Finds (and remembers) the glyph for a code point. Characters the grid font lacks come from a
/// system fallback font; characters nobody has stay empty.
- (CachedGlyph)glyphFor:(char32_t)ch bold:(bool)bold {
  const uint64_t key = (static_cast<uint64_t>(ch) << 1) | (bold ? 1 : 0);
  auto it = _glyphs.find(key);
  if (it != _glyphs.end()) return it->second;
  CachedGlyph result;
  CTFontRef base = (__bridge CTFontRef)(bold ? _boldFont : _font);
  UniChar units[2];
  CFIndex count = 1;
  if (ch < 0x10000) {
    units[0] = static_cast<UniChar>(ch);
  } else {
    units[0] = static_cast<UniChar>(0xD800 + ((ch - 0x10000) >> 10));
    units[1] = static_cast<UniChar>(0xDC00 + ((ch - 0x10000) & 0x3FF));
    count = 2;
  }
  CGGlyph glyphs[2] = {0, 0};
  if (CTFontGetGlyphsForCharacters(base, units, glyphs, count)) {
    result.font = base;
    result.glyph = glyphs[0];
  } else {
    NSString* text = [NSString stringWithCharacters:units length:static_cast<NSUInteger>(count)];
    CTFontRef fallback = CTFontCreateForString(base, (__bridge CFStringRef)text, CFRangeMake(0, count));
    if (fallback) {
      if (CTFontGetGlyphsForCharacters(fallback, units, glyphs, count)) {
        result.font = fallback;
        result.glyph = glyphs[0];
      }
      [_fallbackFonts addObject:(__bridge_transfer id)fallback];
    }
  }
  _glyphs[key] = result;
  return result;
}

- (void)drawRect:(CGRect)rect {
  CGContextRef ctx = UIGraphicsGetCurrentContext();
  const dio::Rgb defaultFg{200, 200, 200}, defaultBg{0, 0, 0};
  uint32_t lastColor = 0xFFFFFFFF;  // no color set yet
  auto setColor = [&](dio::Rgb c) {
    const uint32_t key = (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | c.b;
    if (key == lastColor) return;
    lastColor = key;
    CGContextSetRGBFillColor(ctx, c.r / 255.0, c.g / 255.0, c.b / 255.0, 1);
  };
  /// The colors a cell is drawn in, after defaults and reverse video.
  auto colorsOf = [&](const dio::Cell& c, dio::Rgb& fg, dio::Rgb& bg) {
    fg = c.defaultFg ? defaultFg : c.fg;
    bg = c.defaultBg ? defaultBg : c.bg;
    if (c.reverse) std::swap(fg, bg);
  };

  setColor(defaultBg);
  CGContextFillRect(ctx, rect);

  // Backgrounds: one rectangle per run of equal color.
  for (int y = 0; y < _frame.height(); ++y) {
    int x = 0;
    while (x < _frame.width()) {
      dio::Rgb fg, bg;
      colorsOf(_frame.at(x, y), fg, bg);
      int end = x + 1;
      while (end < _frame.width()) {
        dio::Rgb fg2, bg2;
        colorsOf(_frame.at(end, y), fg2, bg2);
        if (!(bg2 == bg)) break;
        ++end;
      }
      if (!(bg == defaultBg)) {
        setColor(bg);
        const CGFloat x0 = _origin.x + x * _cell.width, x1 = _origin.x + end * _cell.width;
        const CGFloat y0 = _origin.y + y * _cell.height, y1 = y0 + _cell.height;
        CGContextFillRect(ctx, CGRectMake(x0, y0, x1 - x0, y1 - y0));
      }
      x = end;
    }
  }

  // Glyphs. UIKit's context has its origin at the top left, while Core Text draws glyphs for a
  // bottom-left origin: flip the context back and use negated y coordinates.
  CGContextSaveGState(ctx);
  CGContextScaleCTM(ctx, 1, -1);
  for (int y = 0; y < _frame.height(); ++y) {
    for (int x = 0; x < _frame.width(); ++x) {
      const dio::Cell& c = _frame.at(x, y);
      if (c.ch == U' ' || c.ch == 0) continue;
      const CachedGlyph g = [self glyphFor:c.ch bold:c.bold];
      if (!g.font || !g.glyph) continue;
      dio::Rgb fg, bg;
      colorsOf(c, fg, bg);
      setColor(fg);
      CGPoint position = CGPointMake(_origin.x + x * _cell.width, -[self snap:_origin.y + y * _cell.height + _baseline]);
      CGGlyph glyph = g.glyph;
      CTFontDrawGlyphs(g.font, &glyph, &position, 1, ctx);
    }
  }
  CGContextRestoreGState(ctx);
}

@end
