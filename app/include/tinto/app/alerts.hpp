#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "tinto/app/types.hpp"

// Desktop alerts for a job that completed or a stage that failed. The wording is shared by both
// platforms and is generic: it names the job and never carries transcript content or error text.
namespace tinto::app {

struct Alert {
  std::string title;
  std::string body;
};

// `name` is the job's display name; the ID stands in for an empty one.
Alert CompletionAlert(const std::string& job_id, const std::string& name);
Alert FailureAlert(Stage stage, const std::string& job_id, const std::string& name);

}  // namespace tinto::app

namespace tinto::client {

// Turns successive job lists into alerts, for a viewer that only polls (the Windows tray). What
// the first list already shows is never announced, and neither is a job that appears later
// although it is older than that list (a restored one).
class AlertTracker {
 public:
  std::vector<app::Alert> Update(const std::vector<app::JobSummary>& jobs, std::int64_t now_ms,
                                 std::int64_t now_utc_seconds);

 private:
  struct Seen {
    std::array<bool, 3> failure_told{};
    std::array<std::optional<std::int64_t>, 3> interrupted_since_ms;
    bool complete = false;
    bool deleted_output = false;  // a finished stage went back to pending with nothing running
  };
  std::map<std::string, Seen> seen_;
  std::optional<std::int64_t> since_utc_seconds_;  // time of the first list
};

}  // namespace tinto::client
