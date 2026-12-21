#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace tinto::time {

std::int64_t NowMs();
std::string DirectoryName(std::int64_t utc_ms);
std::string FormatUtc(std::int64_t utc_ms);
std::string FormatLocal(std::int64_t utc_ms);
std::optional<std::int64_t> ParseUtc(const std::string& timestamp);
std::string TranscriptTime(double wav_seconds, std::optional<double> session_seconds,
                           std::optional<std::int64_t> utc_ms, const std::string& local_time);

}  // namespace tinto::time
