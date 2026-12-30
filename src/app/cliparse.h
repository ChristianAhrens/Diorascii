/// @file app/cliparse.h
/// @brief Parsers for command-line option values (no I/O, testable on their own).

#pragma once
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <string>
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

/// Parses a point given as "<x>,<y>", for example "-0.5,0.8", into @p x and @p y. Each part must be
/// a whole number as std::strtod reads it, and there must be exactly one comma. Returns false and
/// leaves @p x and @p y unchanged if @p text is null or malformed. (std::strtod rather than
/// std::from_chars: the floating-point overloads are missing from older Apple standard libraries.)
inline bool parsePoint(const char* text, float& x, float& y) {
  if (!text) return false;
  const char* const comma = std::strchr(text, ',');
  if (!comma || std::strchr(comma + 1, ',')) return false;
  auto number = [](const std::string& s, double& out) {
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return !s.empty() && end != s.c_str() && *end == '\0';
  };
  double px = 0, py = 0;
  if (!number(std::string(text, comma), px) || !number(std::string(comma + 1), py)) return false;
  x = static_cast<float>(px);
  y = static_cast<float>(py);
  return true;
}

}  // namespace dio
