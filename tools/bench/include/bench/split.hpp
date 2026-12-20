#pragma once
// Pause-aware chunking for the "split" benchmark variant (plan T16/T20). Whisper decodes a long
// stitched recording as one stream, where a repetition loop can fill minutes of output; feeding it
// chunks that end on a pause (the way the product's VAD gate hands it speech) bounds a loop to one
// chunk. Deterministic, no model: cut points are the quietest 200 ms inside the last 40% of each chunk.

#include <cstddef>
#include <vector>

namespace tinto::bench {

struct Chunk {
  std::size_t begin = 0;  // first sample
  std::size_t end = 0;    // one past the last sample
};

// Splits `samples` (mono) into consecutive chunks of at most `max_sec` seconds. A chunk that fits is
// left whole. Every sample belongs to exactly one chunk. `max_sec <= 0` returns a single chunk.
std::vector<Chunk> SplitAtPauses(const std::vector<float>& samples, int sample_rate, double max_sec);

}  // namespace tinto::bench
