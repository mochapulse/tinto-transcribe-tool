// Deterministic noise overlay at a requested SNR.
#pragma once
#include <cstdint>
#include <vector>

namespace tinto_data {

// Mixes `noise` into `clean` so that 10*log10(P_clean / P_noise_scaled) == snr_db,
// with power measured over the whole clean signal. The noise start offset is drawn
// from a fixed PRNG (splitmix64) seeded with `seed`; the noise loops if it is
// shorter than the clean signal. Output has the same length as `clean`, is clipped
// to int16 and is byte-identical for identical inputs and seed.
// Returns an empty vector if either input is empty or the clean signal is silent.
std::vector<int16_t> mix_at_snr(const std::vector<int16_t>& clean,
                                const std::vector<int16_t>& noise, double snr_db,
                                uint64_t seed);

// Measured SNR in dB between a clean signal and (mixed - clean).
double measured_snr_db(const std::vector<int16_t>& clean, const std::vector<int16_t>& mixed);

}  // namespace tinto_data
