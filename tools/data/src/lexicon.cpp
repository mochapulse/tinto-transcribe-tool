#include "lexicon.hpp"

#include <unordered_set>

namespace tinto_data {

namespace {

// Common English function words and content words, plus frequent English loan terms in
// technical Spanish talks. Words that are also valid Spanish (a, he, me, son, come, pan,
// sin, mi, no, he, as, era, real, sed, once, ...) are deliberately absent.
const std::unordered_set<std::string>& english() {
  static const std::unordered_set<std::string> s = {
      "the", "and", "of", "to", "is", "are", "was", "were", "be", "been", "being", "with",
      "that", "this", "these", "those", "for", "you", "your", "we", "our", "they", "them",
      "their", "it", "its", "not", "but", "or", "if", "have", "has", "had", "will", "would",
      "can", "could", "should", "may", "might", "must", "do", "does", "did", "what", "which",
      "who", "whom", "whose", "how", "why", "when", "where", "from", "by", "at", "on", "in",
      "into", "out", "up", "down", "over", "under", "about", "than", "then", "there", "here",
      "just", "also", "very", "more", "most", "some", "any", "all", "each", "every", "other",
      "such", "only", "own", "same", "so", "too", "yes", "okay", "ok", "hello", "hi", "thanks",
      "thank", "please", "sorry", "like", "know", "think", "want", "need", "get", "got", "make",
      "made", "go", "going", "see", "look", "take", "said", "say", "tell", "work",
      "works", "working", "time", "people", "way", "thing", "things", "good", "great", "new",
      "first", "last", "long", "little", "big", "small", "right", "left", "back", "still",
      "well", "really", "actually", "because", "through", "between", "before", "after",
      "while", "without", "within", "another", "something", "anything", "nothing", "everything",
      "everyone", "someone", "i'm", "i've", "i'll", "i'd", "it's", "don't", "doesn't",
      "didn't", "can't", "won't", "isn't", "aren't", "wasn't", "that's", "there's", "we're",
      "they're", "you're", "let's", "what's", "he's", "she's", "my", "mine", "his", "hers",
      "she", "him", "us", "myself", "yourself", "oh", "yeah", "wow", "gonna", "wanna",
      "gotta", "dude", "guys", "man", "school", "friend", "friends", "mother", "father",
      "house", "home", "night", "day", "days", "week", "year", "years", "money", "love",
      "life", "world", "place", "family", "girl", "boy", "kids", "child", "children",
      // English terms frequent in technical and scientific Spanish talks.
      "software", "hardware", "startup", "startups", "machine", "learning", "deep", "data",
      "dataset", "cloud", "network", "networks", "open", "source", "user", "users", "design",
      "thinking", "feedback", "marketing", "branding", "hashtag", "online", "offline",
      "smartphone", "app", "apps", "tweet", "email", "website", "blog", "post", "podcast",
      "streaming", "download", "upload", "chip", "chips", "bit", "bits", "byte", "bytes",
      "code", "coding", "script", "debug", "bug", "bugs", "server", "servers", "backend",
      "frontend", "framework", "library", "update", "login", "password", "link", "links",
      "tag", "tags", "click", "like", "likes", "share", "followers", "trending", "mindset",
      "business", "manager", "team", "coaching", "workshop", "talk", "talks", "keynote",
      "slide", "slides", "brainstorming", "outsourcing", "freelance", "crowdfunding",
      "crowdsourcing", "gap", "boom", "stand", "fake", "news", "hacker", "hackers",
      "hacking", "drone", "drones", "robot", "robots", "gadget", "gadgets", "wifi", "tablet",
      "laptop", "notebook", "touch", "screen", "display", "pixel", "pixels", "camera",
      "video", "audio", "file", "files", "folder", "mouse", "keyboard", "cookie", "cookies",
      "spam", "phishing", "malware", "firewall", "wireless", "bluetooth", "gps", "laser",
      "nano", "big", "smart", "city", "cities", "make", "maker", "makers", "do-it-yourself",
      "diy", "crowd", "fund", "peer", "to-peer", "blockchain", "bitcoin", "token", "tokens",
      "wallet", "ranking", "rating", "score", "benchmark", "performance", "trade-off",
      "workflow", "pipeline", "feedback", "input", "output", "interface", "default",
  };
  return s;
}

}  // namespace

std::vector<std::string> tokenize(const std::string& text) {
  std::vector<std::string> out;
  std::string cur;
  auto flush = [&] {
    while (!cur.empty() && cur.back() == '\'') cur.pop_back();
    size_t b = 0;
    while (b < cur.size() && cur[b] == '\'') ++b;
    if (b < cur.size()) out.push_back(cur.substr(b));
    cur.clear();
  };
  for (unsigned char c : text) {
    if (c >= 'A' && c <= 'Z') cur.push_back(static_cast<char>(c - 'A' + 'a'));
    else if ((c >= 'a' && c <= 'z') || c == '\'' || c >= 0x80) cur.push_back(static_cast<char>(c));
    else if (c == '-' && !cur.empty()) cur.push_back('-');
    else flush();
  }
  flush();
  return out;
}

bool is_english_term(const std::string& token) { return english().count(token) != 0; }

}  // namespace tinto_data
