#include "tinto/diarization.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>

#include <sherpa-onnx-c-api.h>

namespace tinto {

namespace {

// One voice embedding per turn, read from the audio without dither. A long turn is
// read in windows whose embeddings are averaged by length. Empty for a turn too
// short for the model.
std::vector<std::vector<float>> EmbedTurns(const std::vector<float>& samples,
                                           const std::vector<SpeakerTurn>& turns,
                                           const char* model, int threads) {
  SherpaOnnxSpeakerEmbeddingExtractorConfig cfg{};
  cfg.model = model;
  cfg.num_threads = threads;
  cfg.provider = "cpu";
  const std::unique_ptr<const SherpaOnnxSpeakerEmbeddingExtractor,
                        decltype(&SherpaOnnxDestroySpeakerEmbeddingExtractor)> extractor(
      SherpaOnnxCreateSpeakerEmbeddingExtractor(&cfg), SherpaOnnxDestroySpeakerEmbeddingExtractor);
  if (!extractor) throw std::runtime_error("could not initialize the speaker models");
  const auto dim = SherpaOnnxSpeakerEmbeddingExtractorDim(extractor.get());

  std::vector<std::vector<float>> embeddings(turns.size());
  for (std::size_t i = 0; i < turns.size(); ++i) {
    const auto frame = [&](double sec) {
      return static_cast<std::size_t>(std::clamp(sec * 16000, 0.0, double(samples.size())));
    };
    for (const auto& [start, end] : EmbeddingWindows(turns[i].start_sec, turns[i].end_sec)) {
      const auto from = frame(start);
      const auto to = frame(end);
      if (to <= from) continue;
      const std::unique_ptr<const SherpaOnnxOnlineStream,
                            decltype(&SherpaOnnxDestroyOnlineStream)> stream(
          SherpaOnnxSpeakerEmbeddingExtractorCreateStream(extractor.get()),
          SherpaOnnxDestroyOnlineStream);
      if (!stream) throw std::runtime_error("could not read a speaker embedding");
      SherpaOnnxOnlineStreamAcceptWaveform(stream.get(), 16000, samples.data() + from,
                                           static_cast<std::int32_t>(to - from));
      SherpaOnnxOnlineStreamInputFinished(stream.get());
      if (!SherpaOnnxSpeakerEmbeddingExtractorIsReady(extractor.get(), stream.get())) continue;
      const std::unique_ptr<const float[],
                            decltype(&SherpaOnnxSpeakerEmbeddingExtractorDestroyEmbedding)> values(
          SherpaOnnxSpeakerEmbeddingExtractorComputeEmbedding(extractor.get(), stream.get()),
          SherpaOnnxSpeakerEmbeddingExtractorDestroyEmbedding);
      if (!values) throw std::runtime_error("could not read a speaker embedding");
      double square = 0;
      for (std::int32_t d = 0; d < dim; ++d) square += double(values[d]) * values[d];
      if (!(square > 0)) continue;
      const auto weight = static_cast<float>((to - from) / std::sqrt(square));
      embeddings[i].resize(dim, 0);
      for (std::int32_t d = 0; d < dim; ++d) embeddings[i][d] += values[d] * weight;
    }
  }
  return embeddings;
}

}  // namespace

std::vector<SpeakerTurn> AnalyzeSpeakers(const std::vector<float>& samples,
                                         const std::filesystem::path& models,
                                         int threads, int speaker_count) {
  if (samples.empty() || samples.size() > std::numeric_limits<std::int32_t>::max()) {
    throw std::runtime_error("empty or unsupported audio length for diarization");
  }

  const auto [segmentation, dither] = ChooseSegmentation(models);
  const auto embedding = models / "embedding.onnx";
  for (const auto& path : {std::filesystem::path(segmentation), embedding}) {
    if (!std::filesystem::is_regular_file(path)) {
      throw std::runtime_error("missing model: " + path.string());
    }
  }
  const auto segmentation_path = segmentation.u8string();
  const auto embedding_path = embedding.u8string();

  SherpaOnnxOfflineSpeakerDiarizationConfig cfg{};
  cfg.segmentation.pyannote.model = segmentation_path.c_str();
  cfg.segmentation.provider = "cpu";
  cfg.segmentation.num_threads = threads;
  cfg.embedding.model = embedding_path.c_str();
  cfg.embedding.provider = "cpu";
  cfg.embedding.num_threads = threads;
  cfg.clustering.num_clusters = speaker_count == 0 ? -1 : speaker_count;
  cfg.clustering.threshold = 0.5f;
  cfg.min_duration_on = 0.3f;
  cfg.min_duration_off = 0.5f;

  const std::unique_ptr<const SherpaOnnxOfflineSpeakerDiarization,
                        decltype(&SherpaOnnxDestroyOfflineSpeakerDiarization)> diarizer(
      SherpaOnnxCreateOfflineSpeakerDiarization(&cfg), SherpaOnnxDestroyOfflineSpeakerDiarization);
  if (!diarizer) throw std::runtime_error("could not initialize the speaker models");

  const auto input = dither > 0 ? Dither(samples, dither) : samples;
  std::vector<SpeakerTurn> turns;
  int first_cluster = 0;  // the blocks' groups are unrelated until reclustered
  for (const auto& [from, to] : AnalysisBlocks(input.size(), speaker_count)) {
    const std::unique_ptr<const SherpaOnnxOfflineSpeakerDiarizationResult,
                          decltype(&SherpaOnnxOfflineSpeakerDiarizationDestroyResult)> result(
        SherpaOnnxOfflineSpeakerDiarizationProcess(diarizer.get(), input.data() + from,
                                                   static_cast<std::int32_t>(to - from)),
        SherpaOnnxOfflineSpeakerDiarizationDestroyResult);
    if (!result) throw std::runtime_error("speaker diarization failed");
    const auto count = SherpaOnnxOfflineSpeakerDiarizationResultGetNumSegments(result.get());
    if (count <= 0) continue;

    const std::unique_ptr<const SherpaOnnxOfflineSpeakerDiarizationSegment[],
                          decltype(&SherpaOnnxOfflineSpeakerDiarizationDestroySegment)> segments(
        SherpaOnnxOfflineSpeakerDiarizationResultSortByStartTime(result.get()),
        SherpaOnnxOfflineSpeakerDiarizationDestroySegment);
    if (!segments) throw std::runtime_error("could not read speaker turns");
    const double offset = from / 16000.0;
    int clusters = 0;
    for (std::int32_t i = 0; i < count; ++i) {
      turns.push_back({offset + segments[i].start, offset + segments[i].end,
                       first_cluster + segments[i].speaker});
      clusters = std::max(clusters, segments[i].speaker + 1);
    }
    first_cluster += clusters;
  }
  if (turns.empty()) return turns;
  if (speaker_count != 0) return turns;
  // The clustering above splits a long meeting into tens of speakers.
  auto embeddings = EmbedTurns(samples, turns, embedding_path.c_str(), threads);
  return ReclusterSpeakers(std::move(turns), std::move(embeddings), kSpeakerMergeDistance);
}

}  // namespace tinto
