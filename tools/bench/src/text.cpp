#include "bench/text.hpp"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <unordered_set>

namespace tinto::bench {
namespace {

std::vector<std::uint32_t> Decode(const std::string& s) {
  std::vector<std::uint32_t> out;
  for (std::size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = c;
    int extra = 0;
    if (c >= 0xF0) { cp = c & 0x07; extra = 3; }
    else if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
    else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
    ++i;
    for (int k = 0; k < extra && i < s.size(); ++k, ++i) {
      cp = (cp << 6) | (static_cast<unsigned char>(s[i]) & 0x3F);
    }
    out.push_back(cp);
  }
  return out;
}

void Encode(std::uint32_t cp, std::string& out) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

constexpr std::uint32_t kEnTilde = 0xF1;  // n with tilde: kept, it changes the word.

// Lowercase + accent fold for the Latin-1 supplement; other code points pass through.
std::uint32_t FoldLetter(std::uint32_t cp) {
  if (cp >= 'A' && cp <= 'Z') return cp + 32;
  if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 32;  // uppercase Latin-1 -> lowercase
  if (cp >= 0xE0 && cp <= 0xE5) return 'a';
  if (cp == 0xE7) return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp >= 0xF2 && cp <= 0xF6) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  return cp;
}

bool IsLetterOrDigit(std::uint32_t cp) {
  if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9')) return true;
  if (cp >= 0xC0 && cp <= 0x24F) return cp != 0xD7 && cp != 0xF7;  // Latin letters
  if (cp >= 0x370 && cp <= 0x1FFF) return true;                   // other scripts
  return false;
}

bool IsDigit(std::uint32_t cp) { return cp >= '0' && cp <= '9'; }

bool IsApostrophe(std::uint32_t cp) { return cp == '\'' || cp == 0x2019 || cp == 0x2018; }

}  // namespace

std::string Normalize(const std::string& utf8) {
  const auto cps = Decode(utf8);
  std::string out;
  bool pending_space = false;
  for (std::size_t i = 0; i < cps.size(); ++i) {
    const std::uint32_t cp = cps[i];
    if (IsLetterOrDigit(cp)) {
      if (pending_space && !out.empty()) out += ' ';
      pending_space = false;
      Encode(FoldLetter(cp), out);
    } else if (IsApostrophe(cp)) {
      // Joins the surrounding letters: "don't" -> "dont".
    } else if ((cp == '.' || cp == ',') && i > 0 && i + 1 < cps.size() && IsDigit(cps[i - 1]) &&
               IsDigit(cps[i + 1])) {
      // Separator inside a number: "1.000" -> "1000", "3,5" -> "35".
    } else {
      pending_space = true;  // whitespace, punctuation, symbols and everything else
    }
  }
  return out;
}

std::vector<std::string> Tokenize(const std::string& utf8) {
  std::istringstream stream(Normalize(utf8));
  std::vector<std::string> tokens;
  std::string token;
  while (stream >> token) tokens.push_back(token);
  return tokens;
}

Alignment Align(const std::vector<std::string>& ref, const std::vector<std::string>& hyp) {
  const std::size_t n = ref.size();
  const std::size_t m = hyp.size();
  std::vector<std::vector<int>> d(n + 1, std::vector<int>(m + 1, 0));
  for (std::size_t i = 0; i <= n; ++i) d[i][0] = static_cast<int>(i);
  for (std::size_t j = 0; j <= m; ++j) d[0][j] = static_cast<int>(j);
  for (std::size_t i = 1; i <= n; ++i) {
    for (std::size_t j = 1; j <= m; ++j) {
      const int sub = d[i - 1][j - 1] + (ref[i - 1] == hyp[j - 1] ? 0 : 1);
      d[i][j] = std::min({sub, d[i - 1][j] + 1, d[i][j - 1] + 1});
    }
  }
  Alignment a;
  a.reference_ops.assign(n, Op::kMatch);
  std::size_t i = n, j = m;
  while (i > 0 || j > 0) {
    if (i > 0 && j > 0 && d[i][j] == d[i - 1][j - 1] + (ref[i - 1] == hyp[j - 1] ? 0 : 1)) {
      if (ref[i - 1] != hyp[j - 1]) {
        a.reference_ops[i - 1] = Op::kSubstitution;
        ++a.substitutions;
      }
      --i;
      --j;
    } else if (i > 0 && d[i][j] == d[i - 1][j] + 1) {
      a.reference_ops[i - 1] = Op::kDeletion;
      ++a.deletions;
      --i;
    } else {
      ++a.insertions;
      --j;
    }
  }
  return a;
}

double Wer(const std::string& reference, const std::string& hypothesis) {
  const auto ref = Tokenize(reference);
  const auto hyp = Tokenize(hypothesis);
  if (ref.empty()) return hyp.empty() ? 0.0 : 1.0;
  const Alignment a = Align(ref, hyp);
  return static_cast<double>(a.substitutions + a.deletions + a.insertions) /
         static_cast<double>(ref.size());
}

bool IsEnglishTerm(const std::string& token) {
  // Small heuristic lexicon: English function words and technical vocabulary that are common
  // in Spanish speech about software and science. Words that are also valid Spanish words
  // (a, me, he, son, no, come, red, sale, pan, ...) are deliberately excluded.
  static const std::unordered_set<std::string> kLexicon = {
      "the", "and", "of", "to", "is", "are", "was", "were", "with", "for", "that", "this", "you",
      "your", "we", "it", "not", "but", "from", "have", "has", "will", "can", "would", "what",
      "how", "they", "there", "their", "then", "than", "which", "about", "just", "all",
      "software", "hardware", "machine", "learning", "deep", "dataset", "training",
      "fine", "tuning", "token", "tokens", "prompt", "cloud", "server", "backend", "frontend",
      "deploy", "commit", "merge", "branch", "pipeline", "feedback", "meeting", "team",
      "manager", "startup", "marketing", "business", "online", "offline", "streaming", "update",
      "upgrade", "download", "upload", "email", "link", "click", "input", "output", "code",
      "bug", "debug", "release", "build", "framework", "library", "open", "source", "model",
      "benchmark", "timeline", "workflow", "dashboard", "smartphone", "browser", "script",
      "thread", "cache", "buffer", "kernel", "runtime", "device", "network", "wireless",
      "playlist", "podcast", "stream", "chat", "post", "like", "share", "hashtag", "hello",
      "thanks", "please", "okay", "ok", "yes", "right", "well", "so", "because", "when",
      "where", "who", "why", "really", "very", "good", "great", "work", "working", "think"};
  return kLexicon.count(token) != 0;
}

double EnglishShare(const std::string& reference) {
  const auto ref = Tokenize(reference);
  if (ref.empty()) return 0.0;
  std::size_t english = 0;
  for (const auto& t : ref) english += IsEnglishTerm(t) ? 1 : 0;
  return static_cast<double>(english) / static_cast<double>(ref.size());
}

double EnglishTermErrorRate(const std::string& reference, const std::string& hypothesis) {
  const auto ref = Tokenize(reference);
  const auto hyp = Tokenize(hypothesis);
  const Alignment a = Align(ref, hyp);
  int total = 0, wrong = 0;
  for (std::size_t i = 0; i < ref.size(); ++i) {
    if (!IsEnglishTerm(ref[i])) continue;
    ++total;
    if (a.reference_ops[i] != Op::kMatch) ++wrong;
  }
  if (total == 0) return -1.0;
  return static_cast<double>(wrong) / static_cast<double>(total);
}

}  // namespace tinto::bench
