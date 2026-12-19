#pragma once

#include <string>

#include "tinto/config.hpp"

namespace tinto {

std::string FindAsrModel(Quality quality);
std::string FindVadModel();

// Resolves a model identifier (a table pick or a size name) to a ggml file in the
// models directory. An id first matches a file stem exactly ("large-v3-q5_0" ->
// "ggml-large-v3-q5_0.bin", or "<id>.bin"). Otherwise a bare size name (base, small,
// medium, turbo, large-v3-turbo) falls back to FindAsrModel; an id that names a
// quantization ("-q") never falls back, so it cannot load another quantization.
// `known` is false when the id is neither an exact file nor a size name.
// Returns an empty path when the id is known but no file exists.
std::string FindAsrModelById(const std::string& id, bool& known);

}  // namespace tinto
