#include "tinto/timemap.hpp"

#include <cmath>

#include "json.hpp"

namespace tinto {

namespace {
using json = nlohmann::ordered_json;

std::int64_t FramesToMs(std::uint64_t frames, std::uint32_t rate) {
  return static_cast<std::int64_t>(
      std::llround(static_cast<long double>(frames) * 1000.0L / rate));
}
}  // namespace

TimeMap::TimeMap(std::uint32_t sample_rate, std::int64_t session_start_utc_ms)
    : sample_rate_(sample_rate ? sample_rate : 16000),
      session_start_utc_ms_(session_start_utc_ms) {}

std::uint64_t TimeMap::total_frames() const {
  return chunks_.empty() ? 0 : chunks_.back().wav_frame + chunks_.back().frames;
}

bool TimeMap::AddChunk(std::uint64_t session_frame, std::uint64_t frames) {
  if (frames == 0) return false;
  if (!chunks_.empty() &&
      session_frame < chunks_.back().session_frame + chunks_.back().frames) {
    return false;
  }
  TimeMapChunk chunk;
  chunk.wav_frame = total_frames();
  chunk.frames = frames;
  chunk.session_frame = session_frame;
  chunk.utc_ms = session_start_utc_ms_ + FramesToMs(session_frame, sample_rate_);
  chunks_.push_back(chunk);
  return true;
}

std::optional<std::int64_t> TimeMap::UtcMsAtWavFrame(std::uint64_t wav_frame) const {
  for (std::size_t i = 0; i < chunks_.size(); ++i) {
    const auto& c = chunks_[i];
    // A boundary frame belongs to the chunk that starts there, not the one that ends.
    const bool last = i + 1 == chunks_.size();
    if (wav_frame >= c.wav_frame &&
        (wav_frame < c.wav_frame + c.frames || (last && wav_frame == c.wav_frame + c.frames))) {
      return session_start_utc_ms_ +
             FramesToMs(c.session_frame + (wav_frame - c.wav_frame), sample_rate_);
    }
  }
  return std::nullopt;
}

std::optional<double> TimeMap::SessionSecondsAtWavFrame(std::uint64_t wav_frame) const {
  for (std::size_t i = 0; i < chunks_.size(); ++i) {
    const auto& c = chunks_[i];
    // A boundary frame belongs to the chunk that starts there, not the one that ends.
    const bool last = i + 1 == chunks_.size();
    if (wav_frame >= c.wav_frame &&
        (wav_frame < c.wav_frame + c.frames || (last && wav_frame == c.wav_frame + c.frames))) {
      return static_cast<double>(c.session_frame + (wav_frame - c.wav_frame)) / sample_rate_;
    }
  }
  return std::nullopt;
}

std::optional<std::uint64_t> TimeMap::WavFrameAtUtcMs(std::int64_t utc_ms) const {
  if (utc_ms < session_start_utc_ms_) return std::nullopt;
  const long double session_frame =
      static_cast<long double>(utc_ms - session_start_utc_ms_) * sample_rate_ / 1000.0L;
  for (const auto& c : chunks_) {
    if (session_frame >= c.session_frame && session_frame < c.session_frame + c.frames) {
      return c.wav_frame + static_cast<std::uint64_t>(session_frame - c.session_frame);
    }
  }
  return std::nullopt;
}

std::string ToJson(const TimeMap& map) {
  json chunks = json::array();
  for (const auto& c : map.chunks()) {
    chunks.push_back({{"wav_frame", c.wav_frame},
                      {"frames", c.frames},
                      {"session_frame", c.session_frame},
                      {"utc_ms", c.utc_ms}});
  }
  const json doc = {{"version", kTimeMapFormatVersion},
                    {"sample_rate", map.sample_rate()},
                    {"session_start_utc_ms", map.session_start_utc_ms()},
                    {"total_frames", map.total_frames()},
                    {"chunks", chunks}};
  return doc.dump(2) + "\n";
}

std::optional<TimeMap> TimeMapFromJson(const std::string& text) {
  json doc = json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (!doc.is_object()) return std::nullopt;
  const auto version = doc.find("version");
  const auto rate = doc.find("sample_rate");
  const auto start = doc.find("session_start_utc_ms");
  const auto chunks = doc.find("chunks");
  if (version == doc.end() || !version->is_number_integer() ||
      version->get<int>() != kTimeMapFormatVersion || rate == doc.end() ||
      !rate->is_number_unsigned() || rate->get<std::uint32_t>() == 0 ||
      start == doc.end() || !start->is_number_integer() || chunks == doc.end() ||
      !chunks->is_array()) {
    return std::nullopt;
  }
  TimeMap map(rate->get<std::uint32_t>(), start->get<std::int64_t>());
  for (const auto& c : *chunks) {
    if (!c.is_object()) return std::nullopt;
    const auto wav = c.find("wav_frame");
    const auto frames = c.find("frames");
    const auto session = c.find("session_frame");
    if (wav == c.end() || !wav->is_number_unsigned() || frames == c.end() ||
        !frames->is_number_unsigned() || session == c.end() ||
        !session->is_number_unsigned()) {
      return std::nullopt;
    }
    if (wav->get<std::uint64_t>() != map.total_frames() ||
        !map.AddChunk(session->get<std::uint64_t>(), frames->get<std::uint64_t>())) {
      return std::nullopt;
    }
  }
  return map;
}

}  // namespace tinto
