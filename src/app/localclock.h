/// @file app/localclock.h
/// @brief The host's local time of day, for frontends that feed Session::setClockHour().

#pragma once
#include <ctime>

namespace dio {

/// Time of day of a broken-down calendar time in hours, 0 (inclusive) to 24 (exclusive), with the
/// minutes and seconds as a fraction. Pure, so the conversion is testable without a clock.
inline double clockHourOf(const std::tm& t) {
  return t.tm_hour + t.tm_min / 60.0 + t.tm_sec / 3600.0;
}

/// Local time of day of the host computer in hours, 0 (inclusive) to 24 (exclusive), with the
/// minutes and seconds as a fraction; 12.0 (noon) if the local time cannot be determined. Lives
/// with the frontends because the core reads no clock. Thread safe: it converts into its own
/// std::tm (localtime_s on Windows, localtime_r elsewhere) instead of the shared one of std::localtime.
inline double localClockHour() {
  const std::time_t now = std::time(nullptr);
  std::tm t{};
#ifdef _WIN32
  const bool ok = localtime_s(&t, &now) == 0;
#else
  const bool ok = localtime_r(&now, &t) != nullptr;
#endif
  return ok ? clockHourOf(t) : 12.0;
}

}  // namespace dio
