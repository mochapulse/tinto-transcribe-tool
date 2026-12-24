# Live signal

While it records, the record worker copies each captured block into shared memory, one ring per
source (microphone and system), so that a viewer can draw the waveform without opening an audio
device. The copy is taken before the mixer and the speech gate, so silence is visible.

Only Windows publishes it. Elsewhere `tinto::live::Writer::Create` and `Reader::Open` return
null and recording is unaffected.

## Reading

The Windows tray ([ui/tray](../ui/tray/README.md)) draws it in its panel.

Include `tinto/app/live_signal.hpp` and link `tinto_signal`, which depends on nothing else.

```cpp
auto reader = tinto::live::Reader::Open(job_id);  // null: nothing to draw
std::vector<float> window(tinto::live::kRingFrames);
const auto mic = reader->Read(tinto::live::Source::kMicrophone, window.data(), window.size());
// window[0, mic.count) holds the newest samples, oldest first; mic.end is the running count.
```

`Read` returns no samples when a source has not been written for 500 ms: the writer stopped or
died, or the device delivers nothing (loopback while the system is silent). Draw it flat. A reader
keeps the mapping alive, so release it when the job stops recording.

## Format

- Mapping name: `Local\tinto-signal-<job id>`, local to the logon session. It vanishes when the
  processes that hold it exit.
- Format: 16 kHz mono float, 4 seconds per source.
- A header with a magic number and the layout version; per source a claimed and a completed
  running sample count and the last-write time. The claimed count shows which samples the writer
  overwrote during a read.
- One writer per mapping. Writing never blocks or allocates; readers never write.
- A pause of 500 ms or more in a source is stored as silence when it resumes.

No audio goes to disk, the network or `tinto serve` through this path. Any process of the same
user can read the mapping, as it could open the microphone itself.
