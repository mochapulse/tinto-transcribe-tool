// The CUDA add-on installation with local fixture archives and a scripted downloader: no
// network and no GPU. Usage: cuda-install-test <scratch directory> <cmake executable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>

#include "tinto/cuda_install.hpp"
#include "tinto/model_install.hpp"

namespace fs = std::filesystem;
using tinto::CudaFile;
using tinto::CudaPin;
using tinto::InstallCudaFiles;

namespace {

int failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::cerr << "FAIL line " << __LINE__ << ": " << #condition << "\n";      \
      ++failures;                                                               \
    }                                                                           \
  } while (false)

void Write(const fs::path& file, const std::string& text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path& file) {
  std::ifstream input(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// Serves local files by URL, resuming after the bytes already present.
class FakeDownloader : public tinto::IDownloader {
 public:
  std::map<std::string, fs::path> sources;
  std::string interrupt;  // url whose transfer stops after two bytes
  int fetches = 0;
  std::size_t resumed = 0;

  bool Available() const override { return true; }
  bool Fetch(const std::string& url, const fs::path& file) override {
    ++fetches;
    const auto content = Read(sources.at(url));
    const auto have = fs::exists(file) ? Read(file).size() : 0;
    resumed += have;
    std::ofstream output(file, std::ios::binary | std::ios::app);
    if (url == interrupt) {
      output << content.substr(have, 2);
      return false;
    }
    output << content.substr(have);
    return true;
  }
};

CudaFile Describe(const std::string& name, const fs::path& file) {
  return {name, fs::file_size(file), tinto::Sha256OfFile(file)};
}

tinto::DownloadSpec Spec(const std::string& name, const fs::path& file) {
  const auto described = Describe(name, file);
  return {name, "https://example.invalid/" + name, described.bytes, described.sha256};
}

struct Fixture {
  fs::path source;
  fs::path base;
  CudaPin pin;
  FakeDownloader downloader;

  fs::path Root(const std::string& name) const { return base / fs::u8path(name) / "home with spaces"; }
};

void Pack(const fs::path& cmake, const fs::path& directory, const fs::path& archive,
          const std::string& entry) {
#ifdef _WIN32
  const std::string flags = "cf";
  const std::string format = " --format=zip";
#else
  const std::string flags = "cJf";
  const std::string format;
#endif
  auto quote = [](const fs::path& path) { return "\"" + path.string() + "\""; };
  std::string command = quote(cmake) + " -E chdir " + quote(directory) + " " + quote(cmake) +
                        " -E tar " + flags + " " + quote(archive) + format + " " + entry;
#ifdef _WIN32
  command = "\"" + command + "\"";  // cmd.exe strips one level of quotes
#endif
  CHECK(std::system(command.c_str()) == 0);
}

Fixture MakeFixture(const fs::path& base, const fs::path& cmake) {
  Fixture f;
  f.base = base;
  f.source = base / "source";
  Write(f.source / "tree" / "pkg-archive" / "lib" / "runtime.so.13.1", "runtime library");
  Write(f.source / "tree" / "pkg-archive" / "LICENSE", "license notice");
  Write(f.source / "tree" / "pkg-archive" / "lib" / "unwanted", "not pinned");
  Write(f.source / "backend", "ggml backend");
#ifdef _WIN32
  const std::string archive_name = "pkg-archive.zip";
#else
  const std::string archive_name = "pkg-archive.tar.xz";
#endif
  const auto archive = f.source / archive_name;
  Pack(cmake, f.source / "tree", archive, "pkg-archive");

  f.pin.id = "fixture";
  f.pin.downloads = {Spec("backend.so", f.source / "backend")};
  tinto::CudaArchive entry;
  entry.download = Spec(archive_name, archive);
  entry.members = {
      {"pkg-archive/lib/runtime.so.13.1",
       Describe("runtime.so.13", f.source / "tree" / "pkg-archive" / "lib" / "runtime.so.13.1")},
      {"pkg-archive/LICENSE", Describe("NOTICE.txt", f.source / "tree" / "pkg-archive" / "LICENSE")}};
  f.pin.archives = {entry};
  f.downloader.sources = {{f.pin.downloads[0].url, f.source / "backend"},
                          {entry.download.url, archive}};
  return f;
}

bool Accept(const fs::path&) { return true; }
bool Reject(const fs::path&) { return false; }

std::set<std::string> Names(const fs::path& directory) {
  std::set<std::string> names;
  for (const auto& entry : fs::directory_iterator(directory))
    names.insert(entry.path().filename().string());
  return names;
}

// A failed installation: a message, nothing activated, no staged files left behind.
void CheckRejected(const fs::path& root, const std::string& message, const std::string& expected) {
  CHECK(message.find(expected) != std::string::npos);
  if (message.find(expected) == std::string::npos) std::cerr << "  got: " << message << "\n";
  CHECK(!fs::exists(root / "active"));
  CHECK(!fs::exists(root / "staging"));
  CHECK(!fs::exists(root / "extract"));
}

void TestSuccess(Fixture f, const std::string& name) {
  const auto root = f.Root(name);
  fs::create_directories(root);
  bool probed = false;
  const auto message = InstallCudaFiles(f.pin, f.downloader, root, [&](const fs::path& staged) {
    probed = staged == root / "staging" && !fs::exists(root / "active") &&
             Read(staged / "runtime.so.13") == "runtime library";
    return true;
  }, nullptr);
  CHECK(message.empty());
  if (!message.empty()) std::cerr << "  got: " << message << "\n";
  CHECK(probed);
  CHECK((Names(root / "active") == std::set<std::string>{"NOTICE.txt", "backend.so", "runtime.so.13"}));
  CHECK(Read(root / "active" / "backend.so") == "ggml backend");
  CHECK(Read(root / "active" / "NOTICE.txt") == "license notice");
  CHECK((Names(root) == std::set<std::string>{"active"}));
  CHECK(tinto::CudaDownloadBytes(f.pin) ==
        fs::file_size(f.source / "backend") + f.pin.archives[0].download.bytes);
}

void TestInterrupted(Fixture f) {
  const auto root = f.Root("interrupted");
  f.downloader.interrupt = f.pin.archives[0].download.url;
  CheckRejected(root, InstallCudaFiles(f.pin, f.downloader, root, Accept, nullptr),
                "download failed");
  f.downloader.interrupt.clear();
  CHECK(InstallCudaFiles(f.pin, f.downloader, root, Accept, nullptr).empty());
  CHECK(f.downloader.resumed == 2);  // the archive resumed; the verified backend was not fetched again
  CHECK(f.downloader.fetches == 3);
  CHECK(fs::exists(root / "active" / "runtime.so.13"));
}

void TestCorruptDownloads(const Fixture& original) {
  for (int index = 0; index < 2; ++index) {
    Fixture f = original;
    const auto root = f.Root("corrupt" + std::to_string(index));
    const auto url = index ? f.pin.archives[0].download.url : f.pin.downloads[0].url;
    const auto bad = f.base / "bad";
    Write(bad, std::string(fs::file_size(f.downloader.sources.at(url)), 'x'));
    f.downloader.sources[url] = bad;
    CheckRejected(root, InstallCudaFiles(f.pin, f.downloader, root, Accept, nullptr),
                  "integrity check failed");
  }
}

void TestMembers(const Fixture& original) {
  Fixture mismatch = original;
  mismatch.pin.archives[0].members[0].file.sha256 = std::string(64, '0');
  auto root = mismatch.Root("member-hash");
  CheckRejected(root, InstallCudaFiles(mismatch.pin, mismatch.downloader, root, Accept, nullptr),
                "integrity check failed");

  Fixture missing = original;
  missing.pin.archives[0].members[0].path = "pkg-archive/lib/absent";
  root = missing.Root("member-missing");
  CheckRejected(root, InstallCudaFiles(missing.pin, missing.downloader, root, Accept, nullptr),
                "could not extract");
}

void TestLoadFailure(Fixture f) {
  const auto root = f.Root("rejected");
  CheckRejected(root, InstallCudaFiles(f.pin, f.downloader, root, Reject, nullptr),
                "could not initialize");
  const auto fetches = f.downloader.fetches;
  CHECK(InstallCudaFiles(f.pin, f.downloader, root, Accept, nullptr).empty());
  CHECK(f.downloader.fetches == fetches);  // verified downloads are reused
}

#ifndef _WIN32
// A pinned member that turns out to be a link is refused, whatever it points at.
void TestLinkMember(const Fixture& original, const fs::path& cmake) {
  Fixture f = original;
  const auto tree = f.base / "link-tree" / "pkg-archive" / "lib";
  fs::create_directories(tree);
  fs::create_symlink(f.source / "tree" / "pkg-archive" / "lib" / "runtime.so.13.1",
                     tree / "runtime.so.13.1");
  Write(f.base / "link-tree" / "pkg-archive" / "LICENSE", "license notice");
  const auto archive = f.base / "link.tar.xz";
  Pack(cmake, f.base / "link-tree", archive, "pkg-archive");
  const auto url = f.pin.archives[0].download.url;
  f.pin.archives[0].download = Spec(f.pin.archives[0].download.name, archive);
  f.downloader.sources[url] = archive;
  const auto root = f.Root("link");
  CheckRejected(root, InstallCudaFiles(f.pin, f.downloader, root, Accept, nullptr),
                "integrity check failed");
}
#endif

void TestPinned() {
  const auto& pin = tinto::PinnedCuda();
  CHECK(!pin.id.empty());
  std::set<std::string> names;
  auto check_file = [&](const std::string& name, std::uint64_t bytes, const std::string& sha256) {
    CHECK(bytes > 0);
    CHECK(sha256.size() == 64 && sha256.find_first_not_of("0123456789abcdef") == std::string::npos);
    CHECK(names.insert(name).second);
  };
  for (const auto& file : pin.downloads) {
    check_file(file.name, file.bytes, file.sha256);
    CHECK(file.url.rfind("https://github.com/mochapulse/tinto-transcribe-tool/releases/download/", 0) == 0);
  }
  for (const auto& archive : pin.archives) {
    CHECK(archive.download.url.rfind("https://developer.download.nvidia.com/compute/cuda/redist/", 0) == 0);
    CHECK(archive.download.bytes > 0 && archive.download.sha256.size() == 64);
    for (const auto& member : archive.members)
      check_file(member.file.name, member.file.bytes, member.file.sha256);
  }
  CHECK(names.size() == 6);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  const fs::path scratch = fs::absolute(argv[1]);
  const fs::path cmake = argv[2];
  fs::remove_all(scratch);
  const auto fixture = MakeFixture(scratch, cmake);

  TestSuccess(fixture, "success");
  TestSuccess(fixture, "caf\xc3\xa9 \xc3\xb1");  // the profile folder may not be ASCII
  TestInterrupted(fixture);
  TestCorruptDownloads(fixture);
  TestMembers(fixture);
  TestLoadFailure(fixture);
#ifndef _WIN32
  TestLinkMember(fixture, cmake);
#endif
  TestPinned();

  if (failures) return 1;
  fs::remove_all(scratch);
  return 0;
}
