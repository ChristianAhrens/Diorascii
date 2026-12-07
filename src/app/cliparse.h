/// @file app/cliparse.h
/// @brief Parsers for command-line option values (no I/O, testable on their own).

#pragma once
#include <charconv>
#include <cstring>
#include <system_error>

namespace dio {

/// Parses a size given as "<width>x<height>" in characters, for example "100x30", into @p width
/// and @p height. Both numbers must be positive decimal integers and nothing may come before,
/// between or after them (no spaces, signs or trailing text). Returns false and leaves @p width
/// and @p height unchanged if @p text is null or malformed. Locale independent (std::from_chars).
inline bool parseSize(const char* text, int& width, int& height) {
  if (!text) return false;
  const char* const end = text + std::strlen(text);
  int w = 0, h = 0;
  const auto [afterW, errW] = std::from_chars(text, end, w);
  if (errW != std::errc{} || afterW == text || afterW == end || *afterW != 'x') return false;
  const char* const hStart = afterW + 1;
  const auto [afterH, errH] = std::from_chars(hStart, end, h);
  if (errH != std::errc{} || afterH == hStart || afterH != end) return false;
  if (w <= 0 || h <= 0) return false;
  width = w;
  height = h;
  return true;
}

}  // namespace dio
