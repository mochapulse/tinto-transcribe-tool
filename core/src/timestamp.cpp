#include "tinto/timestamp.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tinto::time {
namespace {

std::time_t Seconds(std::int64_t utc_ms) {
  return static_cast<std::time_t>(utc_ms / 1000 - (utc_ms % 1000 < 0 ? 1 : 0));
}

int Fraction(std::int64_t utc_ms) {
  return static_cast<int>((utc_ms % 1000 + 1000) % 1000);
}

bool ToTm(std::time_t seconds, bool local, std::tm& result) {
#ifdef _WIN32
  if (!local) return gmtime_s(&result, &seconds) == 0;

  // Keep the process TZ override for controlled runs. Otherwise apply Windows'
  // system time-zone rules for the year of the recorded instant.
  if (const char* zone = std::getenv("TZ"); zone && *zone)
    return localtime_s(&result, &seconds) == 0;

  std::tm utc{};
  if (gmtime_s(&utc, &seconds) != 0) return false;
  const SYSTEMTIME source{static_cast<WORD>(utc.tm_year + 1900),
                          static_cast<WORD>(utc.tm_mon + 1),
                          static_cast<WORD>(utc.tm_wday),
                          static_cast<WORD>(utc.tm_mday),
                          static_cast<WORD>(utc.tm_hour),
                          static_cast<WORD>(utc.tm_min),
                          static_cast<WORD>(utc.tm_sec), 0};
  SYSTEMTIME wall{};
  if (!SystemTimeToTzSpecificLocalTimeEx(nullptr, &source, &wall)) return false;
  result.tm_year = wall.wYear - 1900;
  result.tm_mon = wall.wMonth - 1;
  result.tm_mday = wall.wDay;
  result.tm_hour = wall.wHour;
  result.tm_min = wall.wMinute;
  result.tm_sec = wall.wSecond;
  return true;
#else
  return (local ? localtime_r(&seconds, &result) : gmtime_r(&seconds, &result)) != nullptr;
#endif
}

std::time_t AsUtc(std::tm value) {
#ifdef _WIN32
  return _mkgmtime(&value);
#else
  return timegm(&value);
#endif
}

std::string Format(const std::tm& tm, std::int64_t utc_ms, const char* format,
                   const char* suffix) {
  char date[32];
  if (std::strftime(date, sizeof date, format, &tm) == 0) return {};
  char fraction[8];
  std::snprintf(fraction, sizeof fraction, ".%03d", Fraction(utc_ms));
  return std::string(date) + fraction + suffix;
}

}  // namespace

std::int64_t NowMs() {
  return std::chrono::floor<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string DirectoryName(std::int64_t utc_ms) {
  std::tm local{};
  if (!ToTm(Seconds(utc_ms), true, local)) return {};
  return Format(local, utc_ms, "%Y-%m-%d_%H-%M-%S", "");
}

std::string FormatUtc(std::int64_t utc_ms) {
  std::tm utc{};
  if (!ToTm(Seconds(utc_ms), false, utc)) return {};
  return Format(utc, utc_ms, "%Y-%m-%dT%H:%M:%S", "Z");
}

std::string FormatLocal(std::int64_t utc_ms) {
  const auto seconds = Seconds(utc_ms);
  std::tm local{};
  if (!ToTm(seconds, true, local)) return {};
  const auto offset_seconds = static_cast<long long>(AsUtc(local)) - seconds;
  const auto minutes = std::llabs(offset_seconds) / 60;
  char suffix[24];
  std::snprintf(suffix, sizeof suffix, "%c%02lld:%02lld",
                offset_seconds < 0 ? '-' : '+', minutes / 60, minutes % 60);
  return Format(local, utc_ms, "%Y-%m-%dT%H:%M:%S", suffix);
}

std::optional<std::int64_t> ParseUtc(const std::string& timestamp) {
  // Stored job times have UTC seconds (legacy) or UTC milliseconds.
  if ((timestamp.size() != 20 && timestamp.size() != 24) || timestamp.back() != 'Z')
    return std::nullopt;
  std::tm value{};
  if (std::sscanf(timestamp.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &value.tm_year,
                  &value.tm_mon, &value.tm_mday, &value.tm_hour, &value.tm_min,
                  &value.tm_sec) != 6) return std::nullopt;
  value.tm_year -= 1900;
  --value.tm_mon;
  int fraction = 0;
  if (timestamp.size() == 24 &&
      std::sscanf(timestamp.c_str() + 19, ".%3dZ", &fraction) != 1) return std::nullopt;
  const auto ms = static_cast<std::int64_t>(AsUtc(value)) * 1000 + fraction;
  auto canonical = FormatUtc(ms);
  if (canonical.empty()) return std::nullopt;
  if (timestamp.size() == 20) canonical.erase(19, 4);
  if (canonical != timestamp) return std::nullopt;
  return ms;
}

std::string TranscriptTime(double wav_seconds, std::optional<double> session_seconds,
                           std::optional<std::int64_t> utc_ms, const std::string& local_time) {
  const long total = std::lround(session_seconds.value_or(wav_seconds));
  char offset[32];
  std::snprintf(offset, sizeof offset, "%02ld:%02ld", total / 60, total % 60);
  std::string result = std::string(offset) + (session_seconds ? " into the meeting" : " of audio");
  if (!local_time.empty()) {
    result += " (" + local_time + ")";
  } else if (utc_ms) {
    // Legacy segments only stored UTC. Preserve their original transcript heading.
    const auto utc = FormatUtc(*utc_ms);
    if (!utc.empty()) result += " (" + utc.substr(11, 8) + " UTC)";
  }
  return result;
}

}  // namespace tinto::time
