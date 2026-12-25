#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include "tinto/diarization.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/storage.hpp"

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string original = "# Meeting Transcript\r\n\r\n"
      "**[00:00:00.500 — 00:00:01.000]**\r\nFirst turn.\r\n"
      "**[00:00:02.200 — 00:00:02.900]**\r\nOverlapping turn.\r\n"
      "**[00:00:03 — 00:00:04]**\r\nSecond turn.\r\n"
      "**[00:00:10.000 — 00:00:11.000]**\r\nUnattributed text.\r\n";
  const auto labeled = tinto::LabelTranscript(original, {{2, 4, 3}, {0, 3, 9}});
  if (labeled.speakers != 2 || labeled.labeled_segments != 3 ||
      labeled.markdown.find("01.000] · Speaker 1**\nFirst turn.") == std::string::npos ||
      labeled.markdown.find("02.900] · Speaker 1 + Speaker 2**") == std::string::npos ||
      labeled.markdown.find("04] · Speaker 2**") == std::string::npos ||
      labeled.markdown.find("11.000] · Unknown speaker**") == std::string::npos) {
    std::cerr << "Speaker labels did not preserve order, overlap, or original text\n";
    return 1;
  }

  // A sentence that starts and ends at one instant belongs to the turn around it.
  const tinto::SpeakerLabels instants({{2, 4, 3}, {0, 3, 9}});
  if (instants.For(1, 1) != "Speaker 1" || instants.For(0, 0) != "Speaker 1" ||
      instants.For(2.5, 2.5) != "Speaker 1 + Speaker 2" || instants.For(3, 3) != "Speaker 2" ||
      instants.For(4, 4) != "Speaker 2" || !instants.For(5, 5).empty() ||
      tinto::LabelTranscript("**[00:00:01 — 00:00:01]**\n", {{0, 3, 9}}).markdown.find(
          "01] · Speaker 1**") == std::string::npos) {
    std::cerr << "An instant was not given the speaker of its turn\n";
    return 1;
  }

  // Automatic counting: three long turns per voice, a short one of each, a stray
  // sound with too little speech to be a speaker, and a turn with no embedding.
  std::vector<tinto::SpeakerTurn> raw;
  std::vector<std::vector<float>> voices;
  double at = 0;
  const auto add = [&](double seconds, std::vector<float> voice) {
    raw.push_back({at, at + seconds, static_cast<int>(raw.size())});
    voices.push_back(std::move(voice));
    at += seconds + 1;
  };
  for (int i = 0; i < 3; ++i) {
    add(10, {1, 0.1f * i, 0});
    add(10, {0, 1, 0.1f * i});
  }
  add(0.5, {0.9f, 0.3f, 0});
  add(3, {0, 0, 1});
  add(0.2, {});
  const auto grouped = tinto::ReclusterSpeakers(raw, voices, 0.45f);
  bool right = grouped.size() == raw.size();
  for (std::size_t i = 0; right && i < 6; ++i) right = grouped[i].cluster == grouped[i % 2].cluster;
  if (!right || grouped[0].cluster == grouped[1].cluster ||
      grouped[6].cluster != grouped[0].cluster || grouped[7].cluster > 1 ||
      grouped[8].cluster != grouped[7].cluster) {
    std::cerr << "Automatic counting did not find the two voices\n";
    return 1;
  }
  // Touching or overlapping turns of one speaker are joined.
  const auto joined = tinto::ReclusterSpeakers({{0, 5, 0}, {4, 9, 1}, {9, 12, 2}},
                                               {{1, 0}, {1, 0}, {1, 0}}, 0.45f);
  const auto quiet = std::vector<float>{0.5f, -0.5f, 0.5f, -0.5f};
  if (joined.size() != 1 || joined[0].start_sec != 0 || joined[0].end_sec != 12 ||
      !tinto::ReclusterSpeakers({}, {}, 0.45f).empty() ||
      tinto::Dither(quiet, 0.25f) == quiet || tinto::Dither(quiet, 0.25f) != tinto::Dither(quiet, 0.25f) ||
      tinto::Dither({0, 0}, 0.25f) != std::vector<float>{0, 0}) {
    std::cerr << "Turn joining or dither is wrong\n";
    return 1;
  }

  // The embedding model cannot read more than 122 s at once, and its memory grows
  // by about 10 MB per second: long turns are read in equal windows of at most 30 s.
  const auto whole = tinto::EmbeddingWindows(5, 35);
  const auto parts = tinto::EmbeddingWindows(10, 110);
  if (whole.size() != 1 || whole[0] != std::pair<double, double>{5, 35} || parts.size() != 4 ||
      parts[0] != std::pair<double, double>{10, 35} || parts[3] != std::pair<double, double>{85, 110} ||
      !tinto::EmbeddingWindows(3, 3).empty()) {
    std::cerr << "A long turn was not split into embedding windows\n";
    return 1;
  }

  // The float segmentation model reads the audio as it is; an install that only has
  // the int8 one keeps working, with the noise it needs.
  const std::filesystem::path models = std::string(argv[1]) + ".models";
  std::filesystem::remove_all(models);
  std::filesystem::create_directories(models);
  std::ofstream(models / "segmentation.int8.onnx") << "int8";
  const auto old_install = tinto::ChooseSegmentation(models);
  std::ofstream(models / "segmentation.onnx") << "float";
  const auto current = tinto::ChooseSegmentation(models);
  std::filesystem::remove_all(models);
  if (old_install.file != models / "segmentation.int8.onnx" ||
      old_install.dither != tinto::kSegmentationDither ||
      current.file != models / "segmentation.onnx" || current.dither != 0 ||
      tinto::ChooseSegmentation(models).file != models / "segmentation.onnx") {
    std::cerr << "The wrong segmentation model was chosen\n";
    return 1;
  }

  // Automatic counting reads a long recording in equal blocks of at most 20 minutes,
  // so that the first pass fits in memory; a known speaker count reads it at once.
  constexpr std::size_t minute = 60 * 16000;
  using Blocks = std::vector<std::pair<std::size_t, std::size_t>>;
  if (tinto::AnalysisBlocks(20 * minute, 0) != Blocks{{0, 20 * minute}} ||
      tinto::AnalysisBlocks(minute, 0) != Blocks{{0, minute}} ||
      tinto::AnalysisBlocks(50 * minute, 0) !=
          Blocks{{0, 1000 * 16000}, {1000 * 16000, 2000 * 16000}, {2000 * 16000, 50 * minute}} ||
      tinto::AnalysisBlocks(125 * minute, 4) != Blocks{{0, 125 * minute}}) {
    std::cerr << "A long recording was not split into analysis blocks\n";
    return 1;
  }
#ifdef TINTO_WITH_DIARIZATION
  if (tinto::MakeSherpaDiarizer({}, 1, 0)->Settings().find("\"block_seconds\":1200") ==
          std::string::npos ||
      tinto::MakeSherpaDiarizer({}, 1, 4)->Settings().find("block_seconds") != std::string::npos) {
    std::cerr << "The run settings do not record the block length\n";
    return 1;
  }
#endif

  const std::filesystem::path path(argv[1]);
  tinto::WavWriter writer;
  const float first[]{0.125f, 0.25f, 0.5f};
  const float second[]{0.625f, 0.75f};
  if (!writer.Open(path.string()) || !writer.WriteAligned(2, first, 3) ||
      !writer.WriteAligned(4, second, 2) || !writer.WriteAligned(8, first, 1)) {
    std::cerr << "Could not write aligned PCM\n";
    return 1;
  }
  writer.Close();
  const auto pcm = tinto::ReadMonoWav(path);
  std::filesystem::remove(path);
  const std::vector<float> expected{0, 0, 0.125f, 0.25f, 0.5f, 0.75f, 0, 0, 0.125f};
  if (pcm != expected) {
    std::cerr << "Aligned WAV did not preserve gaps or trim duplicated audio\n";
    return 1;
  }
}
