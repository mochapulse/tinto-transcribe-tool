// An audio file as the record stage's audio source.
#include "tinto/app/file_source.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <iostream>
#include <thread>
#include <vector>

#include "tinto/app/real_services.hpp"
#include "tinto/storage.hpp"

namespace tinto::app {

namespace {

constexpr std::size_t kBlockFrames = tinto::kCaptureSampleRate / 10;  // 100 ms

// Longest the replay timeline may run ahead of the wall clock. The capture mixer holds 30 s
// and only drains up to "now", so a file is replayed up to this far ahead of real time and in
// real time beyond it.
constexpr double kMaxLeadSeconds = 20.0;

// Feeds the file to the pipeline in 100 ms blocks, stamped on the replay timeline like a
// device would, and raises `finished` once the last block was delivered.
class FileCapture : public tinto::ICapture {
 public:
  FileCapture(std::filesystem::path wav, std::shared_ptr<std::atomic<bool>> finished)
      : wav_(std::move(wav)), finished_(std::move(finished)) {}
  ~FileCapture() override { Stop(); }

  bool Start(tinto::CaptureSelection, const std::string&, Callback cb) override {
    try {
      samples_ = tinto::ReadMonoWav(wav_);
    } catch (const std::exception& e) {
      std::cerr << "file source: " << e.what() << ": " << wav_.string() << "\n";
      return false;
    }
    finished_->store(false);
    stop_.store(false);
    const auto begin = std::chrono::steady_clock::now();
    thread_ = std::thread([this, begin, cb = std::move(cb)] {
      using Seconds = std::chrono::duration<double>;
      for (std::size_t at = 0; at < samples_.size() && !stop_.load(); at += kBlockFrames) {
        const std::size_t count = std::min(kBlockFrames, samples_.size() - at);
        const double end_seconds = static_cast<double>(at + count) / tinto::kCaptureSampleRate;
        const auto due = begin + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                     Seconds(end_seconds - kMaxLeadSeconds));
        while (!stop_.load() && std::chrono::steady_clock::now() < due) {
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        const auto stamp = begin + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                       Seconds(end_seconds));
        cb(tinto::AudioFrame{samples_.data() + at, count, tinto::kCaptureSampleRate, 1,
                             tinto::AudioSource::kInput, stamp});
      }
      finished_->store(true);
    });
    return true;
  }

  void Refresh() override {}

  void Stop() override {
    stop_.store(true);
    if (thread_.joinable()) thread_.join();
  }

 private:
  std::filesystem::path wav_;
  std::shared_ptr<std::atomic<bool>> finished_;
  std::vector<float> samples_;
  std::atomic<bool> stop_{false};
  std::thread thread_;
};

}  // namespace

Services MakeFileSourceServices(std::shared_ptr<IModelFactory> models,
                                const FileSourceOptions& options) {
  auto finished = std::make_shared<std::atomic<bool>>(false);
  auto factory = [wav = options.wav, finished]() {
    return std::unique_ptr<tinto::ICapture>(new FileCapture(wav, finished));
  };
  Services services = MakeRealServices(factory, [finished] { return finished->load(); });
  if (models) services.models = std::move(models);
  return services;
}

}  // namespace tinto::app
