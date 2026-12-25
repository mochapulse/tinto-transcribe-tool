#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "tinto/job_name.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_trash.hpp"
#include "tinto/paths.hpp"
#include "tinto/timestamp.hpp"

namespace fs = std::filesystem;
namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}
void SetHome(const fs::path& dir) {
#ifdef _WIN32
  _putenv_s("TINTO_HOME", dir.string().c_str());
#else
  setenv("TINTO_HOME", dir.string().c_str(), 1);
#endif
}
// Whether the next reserved name is "Untitled_<n>".
bool Next(const std::string& n) {
  return tinto::jobs::ReserveDefaultJobName() == std::optional<std::string>("Untitled_" + n);
}
std::string MakeJob(const std::string& name) {
  tinto::Job job;
  job.name = name;
  Check(tinto::jobs::CreateJob(job), "create job " + name);
  return job.id;
}
void Write(const fs::path& path, const std::string& content) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << content;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: job-name-test <scratch-dir>\n";
    return 2;
  }
  const fs::path scratch = fs::path(argv[1]);
  std::error_code ec;
  fs::remove_all(scratch, ec);
  fs::create_directories(scratch);
  using namespace tinto;

  // A fresh home for each case, not yet on disk.
  const auto home = [&](const char* name) {
    SetHome(scratch / name);
    return scratch / name;
  };

  home("sequence");
  Check(Next("1"), "starts at 1, creating tinto's home");
  Check(Next("2"), "increases");
  Check(Next("3"), "increases again");

  home("delete");
  {
    Check(Next("1"), "first number");
    const auto id = MakeJob("Untitled_1");
    Check(jobs::MoveToTrash(id, jobs::TrashKind::kJob).ok(), "trash the job");
    Check(Next("2"), "a deleted job's number is not reused");
    Check(jobs::PurgeTrash(time::NowMs() + jobs::kTrashRetentionMs + 1000).empty(), "purge");
    Check(!jobs::LoadJob(id), "job purged");
    Check(Next("3"), "a purged job's number is not reused");
  }

  home("own-names");
  {
    MakeJob("Untitled_10");
    MakeJob("Untitled_4");
    Check(Next("11"), "skips past the user's own Untitled_<n> among jobs");
    const auto id = MakeJob("Untitled_20");
    Check(jobs::MoveToTrash(id, jobs::TrashKind::kJob).ok(), "trash a named job");
    Check(Next("21"), "skips past an Untitled_<n> in the trash");
    MakeJob("Untitled_5");
    Check(Next("22"), "a lower name does not move the counter back");
  }

  home("resemblances");
  for (const char* name : {"untitled_50", "UNTITLED_51", "Untitled_52 ", "Untitled_53b",
                           "My Untitled_54", "Untitled_-55", "Untitled_+56", "Untitled_ 57",
                           "Untitled_5.8", "Untitled_", "Untitled59", "Untitled 60"}) {
    MakeJob(name);
  }
  Check(Next("1"), "names that only resemble Untitled_<n> do not count");

  {
    const auto dir = home("corrupt");
    Check(Next("1") && Next("2"), "two numbers");
    MakeJob("Untitled_2");
    for (const char* content : {"", "garbage", "-7", "12abc", "99999999999999999999999999"}) {
      Write(dir / "untitled-counter", content);
      Check(Next("3"), "a corrupt counter falls back to the names: '" + std::string(content) + "'");
    }
    Check(Next("4"), "a corrupt counter is repaired");
    fs::remove(dir / "untitled-counter");
    Check(Next("3"), "a missing counter falls back to the names");
  }

  {
    const auto dir = home("bad-jobs");
    MakeJob("Untitled_3");
    Write(dir / "jobs" / "broken" / "job.json", "{not json");
    Write(dir / "jobs" / "empty" / "job.json", "");
    fs::create_directories(dir / "jobs" / "directory" / "job.json");
    fs::create_directories(dir / "jobs" / "no-job-file");
    Write(dir / "jobs" / "stray-file", "x");
    Write(dir / "trash" / "broken" / "data" / "job.json", "{not json");
    Write(dir / "trash" / "partial" / "entry.json", "{");
    Write(dir / "trash" / "stray-file", "x");
    Check(Next("4"), "unreadable jobs and trash entries are skipped");
  }

  home("overflow");
  MakeJob("Untitled_99999999999999999999999999");
  Check(Next("1"), "digits too large to be a number do not count");
  MakeJob("Untitled_18446744073709551615");
  Check(!jobs::ReserveDefaultJobName(), "no number above the largest one");

  {
    const auto dir = home("counter-is-directory");
    fs::create_directories(dir / "untitled-counter");
    Check(!jobs::ReserveDefaultJobName(), "a counter that cannot be read gives no name");
  }
  {
    const auto dir = home("lock-is-directory");
    fs::create_directories(dir / "untitled.lock");
    Check(!jobs::ReserveDefaultJobName(), "no lock, no name");
  }
  {
    const auto dir = home("jobs-is-file");
    Write(dir / "jobs", "x");
    Check(!jobs::ReserveDefaultJobName(), "jobs that cannot be listed give no name");
  }
  {
    Write(scratch / "home-is-file", "x");
    home("home-is-file");
    Check(!jobs::ReserveDefaultJobName(), "no home, no name");
  }

  home("concurrent");
  {
    std::vector<std::optional<std::string>> names(16);
    std::vector<std::thread> threads;
    for (auto& name : names) {
      threads.emplace_back([&name] { name = jobs::ReserveDefaultJobName(); });
    }
    for (auto& thread : threads) thread.join();
    std::set<std::string> distinct;
    for (const auto& name : names) {
      if (name) distinct.insert(*name);
    }
    Check(distinct.size() == names.size(), "concurrent callers get different numbers");
    Check(Next("17"), "no number skipped by concurrent callers");
  }

  if (failures == 0) std::cout << "job-name: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
