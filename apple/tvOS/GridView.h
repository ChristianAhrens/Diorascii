/// @file GridView.h
/// @brief A view that draws a dio::Frame as a grid of monospace character cells.

#import <UIKit/UIKit.h>

#include "core/frame.h"

NS_ASSUME_NONNULL_BEGIN

/// Draws a frame with a bundled monospace font: a filled rectangle per cell background and one
/// glyph per cell. A cell is 1/192 of the screen width and 1/54 of its height, and the font size is chosen to fit
/// the cell width, so the grid is the same on every display.
@interface GridView : UIView

/// Columns that fit into the view (192 on a 16:9 Apple TV, with 54 rows).
@property(nonatomic, readonly) int columns;
/// Rows that fit into the view.
@property(nonatomic, readonly) int rows;

/// Shows `frame` (copied) on the next draw.
- (void)showFrame:(const dio::Frame&)frame;

@end

NS_ASSUME_NONNULL_END
