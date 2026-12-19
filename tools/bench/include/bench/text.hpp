#pragma once
// Fixed text normalization (version kNormalizationVersion) and word-level scoring.
// The policy is documented in tools/bench/README.md; changing it requires a new version.

#include <string>
#include <vector>

namespace tinto::bench {

inline constexpr const char* kNormalizationVersion = "norm-v1";

// Lowercases, folds accents (except n-tilde), removes punctuation, keeps digits as written.
std::string Normalize(const std::string& utf8);

// Normalizes, then splits on whitespace.
std::vector<std::string> Tokenize(const std::string& utf8);

enum class Op { kMatch, kSubstitution, kDeletion };

struct Alignment {
  // One entry per reference token: whether it was matched, substituted, or deleted.
  std::vector<Op> reference_ops;
  int insertions = 0;
  int substitutions = 0;
  int deletions = 0;
};

// Minimum-edit-distance alignment of already tokenized word lists.
Alignment Align(const std::vector<std::string>& reference, const std::vector<std::string>& hypothesis);

// Word error rate on raw text: (S + D + I) / N, after normalization. An empty reference
// scores 0.0 for an empty hypothesis and 1.0 otherwise.
double Wer(const std::string& reference, const std::string& hypothesis);

// True when a normalized token is in the small built-in English lexicon.
bool IsEnglishTerm(const std::string& normalized_token);

// Fraction of reference tokens that are English terms (0 for an empty reference).
double EnglishShare(const std::string& reference);

// Error rate counting only reference tokens that are English terms: the fraction of them
// that were substituted or deleted. Returns a negative value when the reference has none.
double EnglishTermErrorRate(const std::string& reference, const std::string& hypothesis);

}  // namespace tinto::bench
