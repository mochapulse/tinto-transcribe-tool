// select_lang: deterministic, label-free subset selection by language mix (plan T19, D6/D7).
//
//   select_lang --in refs.tsv --report report.tsv --summary summary.json [options]
//
// Input TSV (UTF-8, tab separated, no header):
//   id <TAB> reference text <TAB> duration_seconds [<TAB> corpus_spanish_share]
// The optional 4th column is the corpus's own language tag (fraction of Spanish
// words, 0..1). When present it is used as the file's Spanish share; otherwise the
// English-lexicon heuristic over the reference text is used (english = flagged
// tokens / all tokens, spanish = 1 - english).
//
// Rules, applied in order, each recorded per file in the report:
//   too_short         fewer than --min-tokens word tokens
//   english_dominant  English share above --max-english-file (default 0.30)
//   over_budget       eligible but beyond --hours-budget (files are ranked by English
//                     share, highest first, then by id, so code-switching content is
//                     preferred and the choice is fully deterministic)
//   kept              selected
// The overall English-term share (token weighted over kept files) is reported with the
// target range [--target-min, --target-max] (default 0.05..0.15).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "lexicon.hpp"

using namespace tinto_data;

namespace {

struct Item {
  std::string id;
  double duration = 0;
  size_t tokens = 0;
  size_t english = 0;
  double english_share = 0;
  std::string source = "lexicon";  // or "tag"
  std::string verdict;
};

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> f;
  size_t p = 0;
  for (;;) {
    size_t q = line.find('\t', p);
    if (q == std::string::npos) { f.push_back(line.substr(p)); break; }
    f.push_back(line.substr(p, q - p));
    p = q + 1;
  }
  return f;
}

std::string json_escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (static_cast<unsigned char>(c) < 0x20) o += ' ';
    else o += c;
  }
  return o;
}

void usage() {
  std::fputs(
      "usage: select_lang --in refs.tsv --report report.tsv --summary summary.json\n"
      "       [--selected selected.txt] [--min-tokens N=50] [--max-english-file F=0.30]\n"
      "       [--hours-budget H] [--target-min F=0.05] [--target-max F=0.15] [--require-range]\n",
      stderr);
}

}  // namespace

int main(int argc, char** argv) {
  std::string in, report, summary, selected;
  size_t min_tokens = 50;
  double max_file = 0.30, budget_h = -1, tmin = 0.05, tmax = 0.15;
  bool require_range = false;
  for (int i = 1; i < argc; ++i) {
    auto next = [&]() -> const char* {
      if (i + 1 >= argc) { usage(); std::exit(2); }
      return argv[++i];
    };
    if (!std::strcmp(argv[i], "--in")) in = next();
    else if (!std::strcmp(argv[i], "--report")) report = next();
    else if (!std::strcmp(argv[i], "--summary")) summary = next();
    else if (!std::strcmp(argv[i], "--selected")) selected = next();
    else if (!std::strcmp(argv[i], "--min-tokens")) min_tokens = std::strtoul(next(), nullptr, 10);
    else if (!std::strcmp(argv[i], "--max-english-file")) max_file = std::atof(next());
    else if (!std::strcmp(argv[i], "--hours-budget")) budget_h = std::atof(next());
    else if (!std::strcmp(argv[i], "--target-min")) tmin = std::atof(next());
    else if (!std::strcmp(argv[i], "--target-max")) tmax = std::atof(next());
    else if (!std::strcmp(argv[i], "--require-range")) require_range = true;
    else { usage(); return 2; }
  }
  if (in.empty() || report.empty() || summary.empty()) { usage(); return 2; }

  std::ifstream f(in);
  if (!f) { std::fprintf(stderr, "select_lang: cannot open %s\n", in.c_str()); return 1; }
  std::vector<Item> items;
  std::string line;
  size_t lineno = 0;
  while (std::getline(f, line)) {
    ++lineno;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    auto c = split_tabs(line);
    if (c.size() < 3) {
      std::fprintf(stderr, "select_lang: %s:%zu: expected at least 3 tab-separated columns\n", in.c_str(), lineno);
      return 1;
    }
    Item it;
    it.id = c[0];
    it.duration = std::atof(c[2].c_str());
    auto toks = tokenize(c[1]);
    it.tokens = toks.size();
    for (const auto& t : toks) if (is_english_term(t)) ++it.english;
    it.english_share = it.tokens ? double(it.english) / double(it.tokens) : 0.0;
    if (c.size() >= 4 && !c[3].empty()) {
      double spa = std::atof(c[3].c_str());
      it.english_share = 1.0 - spa;
      it.english = static_cast<size_t>(it.english_share * double(it.tokens) + 0.5);
      it.source = "tag";
    }
    items.push_back(it);
  }

  // Rule pass 1: per-file rules.
  std::vector<size_t> eligible;
  for (size_t i = 0; i < items.size(); ++i) {
    Item& it = items[i];
    if (it.tokens < min_tokens) it.verdict = "dropped:too_short";
    else if (it.english_share > max_file) it.verdict = "dropped:english_dominant";
    else eligible.push_back(i);
  }
  // Rule pass 2: deterministic budget (English share descending, then id).
  std::sort(eligible.begin(), eligible.end(), [&](size_t a, size_t b) {
    if (items[a].english_share != items[b].english_share) return items[a].english_share > items[b].english_share;
    return items[a].id < items[b].id;
  });
  double hours = 0;
  size_t kept_n = 0, kept_tok = 0, kept_eng = 0;
  for (size_t i : eligible) {
    Item& it = items[i];
    if (budget_h >= 0 && hours + it.duration / 3600.0 > budget_h) { it.verdict = "dropped:over_budget"; continue; }
    it.verdict = "kept";
    hours += it.duration / 3600.0;
    ++kept_n;
    kept_tok += it.tokens;
    kept_eng += it.english;
  }
  const double overall = kept_tok ? double(kept_eng) / double(kept_tok) : 0.0;
  const bool in_range = kept_n > 0 && overall >= tmin && overall <= tmax;

  std::ofstream r(report);
  r << "id\tverdict\ttokens\tenglish_tokens\tenglish_share\tshare_source\tduration_s\n";
  for (const auto& it : items)
    r << it.id << '\t' << it.verdict << '\t' << it.tokens << '\t' << it.english << '\t' << it.english_share
      << '\t' << it.source << '\t' << it.duration << '\n';
  if (!selected.empty()) {
    std::vector<std::string> ids;
    for (const auto& it : items) if (it.verdict == "kept") ids.push_back(it.id);
    std::sort(ids.begin(), ids.end());
    std::ofstream s(selected);
    for (const auto& id : ids) s << id << '\n';
  }
  size_t dropped_short = 0, dropped_eng = 0, dropped_budget = 0;
  for (const auto& it : items) {
    if (it.verdict == "dropped:too_short") ++dropped_short;
    else if (it.verdict == "dropped:english_dominant") ++dropped_eng;
    else if (it.verdict == "dropped:over_budget") ++dropped_budget;
  }
  std::ofstream j(summary);
  j << "{\n  \"input\": \"" << json_escape(in) << "\",\n"
    << "  \"files_total\": " << items.size() << ",\n"
    << "  \"files_kept\": " << kept_n << ",\n"
    << "  \"dropped_too_short\": " << dropped_short << ",\n"
    << "  \"dropped_english_dominant\": " << dropped_eng << ",\n"
    << "  \"dropped_over_budget\": " << dropped_budget << ",\n"
    << "  \"hours_kept\": " << hours << ",\n"
    << "  \"english_term_share\": " << overall << ",\n"
    << "  \"target_range\": [" << tmin << ", " << tmax << "],\n"
    << "  \"in_target_range\": " << (in_range ? "true" : "false") << ",\n"
    << "  \"rules\": {\"min_tokens\": " << min_tokens << ", \"max_english_file\": " << max_file
    << ", \"hours_budget\": " << budget_h << "}\n}\n";
  std::printf("kept %zu/%zu files, %.2f h, English-term share %.4f (target %.2f-%.2f): %s\n", kept_n,
              items.size(), hours, overall, tmin, tmax, in_range ? "in range" : "OUT OF RANGE");
  return (require_range && !in_range) ? 3 : 0;
}
