// English-term lexicon heuristic for Spanish-dominant corpora (no human labelling, D6/D7).
#pragma once
#include <string>
#include <vector>

namespace tinto_data {

// Splits text into lowercase word tokens. Letters a-z, apostrophes and UTF-8 bytes
// (so accented Spanish words stay whole) form tokens; digits and punctuation split.
std::vector<std::string> tokenize(const std::string& text);

// True if the lowercase token is an English term: it is in the English lexicon and is
// not also a common Spanish word (ambiguous forms such as "he", "me", "a" are excluded).
bool is_english_term(const std::string& token);

}  // namespace tinto_data
