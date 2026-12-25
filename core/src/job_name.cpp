#include "tinto/job_name.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <system_error>

#include "file_lock.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_trash.hpp"
#include "tinto/paths.hpp"

namespace tinto::jobs {

namespace fs = std::filesystem;

namespace {

const std::string kPrefix = "Untitled_";

// The number written by `text`, digits only. Nullopt for anything else, including a number
// too large to hold.
std::optional<std::uint64_t> ParseNumber(const std::string& text) {
  std::uint64_t number = 0;
  const char* end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, number);
  if (parsed.ec != std::errc() || parsed.ptr != end) return std::nullopt;
  return number;
}

// The stored counter; 0 when there is none or it does not hold a number. Nullopt when it
// exists but cannot be read, so that a number it holds is not handed out again.
std::optional<std::uint64_t> ReadCounter(const fs::path& path) {
  std::error_code ec;
  const auto type = fs::status(path, ec).type();
  if (type == fs::file_type::not_found) return 0;
  // Only a regular file is opened: reading anything else could block.
  if (type != fs::file_type::regular) return std::nullopt;
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::string text;
  std::getline(in, text);
  return ParseNumber(text).value_or(0);
}

void Count(const std::optional<Job>& job, std::uint64_t& highest) {
  if (!job || job->name.rfind(kPrefix, 0) != 0) return;
  if (const auto number = ParseNumber(job->name.substr(kPrefix.size()))) {
    highest = std::max(highest, *number);
  }
}

// Calls `visit` for every entry of `dir`. An entry that cannot be read is skipped. False when
// the directory exists but cannot be listed.
template <typename Visit>
bool ForEachEntry(const fs::path& dir, Visit visit) {
  std::error_code ec;
  const auto type = fs::status(dir, ec).type();
  if (type == fs::file_type::not_found) return true;
  if (type != fs::file_type::directory) return false;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    try {
      visit(it->path());
    } catch (const std::exception&) {
    }
  }
  return !ec;
}

bool CountJobs(std::uint64_t& highest) {
  return ForEachEntry(JobsDir(), [&](const fs::path& dir) {
    std::error_code ec;
    if (fs::is_regular_file(dir / "job.json", ec)) {
      Count(LoadJob(dir.filename().string()), highest);
    }
  });
}

// A trashed job keeps its job.json under data/. Links are not followed inside the trash.
bool CountTrashedJobs(std::uint64_t& highest) {
  return ForEachEntry(TrashDir(), [&](const fs::path& entry) {
    const auto data = entry / "data";
    std::error_code ec;
    if (fs::symlink_status(entry, ec).type() != fs::file_type::directory ||
        fs::symlink_status(data, ec).type() != fs::file_type::directory ||
        !fs::is_regular_file(data / "job.json", ec)) {
      return;
    }
    std::ifstream in(data / "job.json", std::ios::binary);
    Count(FromJson(std::string(std::istreambuf_iterator<char>(in), {})), highest);
  });
}

}  // namespace

std::optional<std::string> ReserveDefaultJobName() noexcept {
  try {
    const auto home = paths::home();
    std::error_code ec;
    fs::create_directories(home, ec);
    // Held from reading the counter to storing it, by threads and processes alike.
    FileLock lock(home / "untitled.lock");
    if (!lock.locked()) return std::nullopt;
    const auto counter_file = home / "untitled-counter";
    const auto counter = ReadCounter(counter_file);
    if (!counter) return std::nullopt;
    std::uint64_t highest = *counter;
    // Jobs before the trash, so that a job deleted meanwhile is not missed.
    if (!CountJobs(highest) || !CountTrashedJobs(highest)) return std::nullopt;
    if (highest == std::numeric_limits<std::uint64_t>::max()) return std::nullopt;
    const auto number = std::to_string(highest + 1);
    if (!WriteFileAtomic(counter_file, number + "\n")) return std::nullopt;
    return kPrefix + number;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

}  // namespace tinto::jobs
