#include "bench/sha256.hpp"
#include "bench/text.hpp"
#include "check.hpp"

using namespace tinto::bench;

int main() {
  // Normalization policy (see tools/bench/README.md).
  CHECK_EQ(Normalize("\xC2\xA1Hola, Mundo! \xC3\x89l dijo: \xC2\xAB""A\xC3\xB1o 2024\xC2\xBB"),
           std::string("hola mundo el dijo a\xC3\xB1o 2024"));
  CHECK_EQ(Normalize("Don't STOP"), std::string("dont stop"));
  CHECK_EQ(Normalize("1.000 y 3,5 km, ok. 7,"), std::string("1000 y 35 km ok 7"));
  CHECK_EQ(Normalize("Cami\xC3\xB3n \xC3\x81\xC3\x89\xC3\x8D\xC3\x93\xC3\x9A\xC3\x9C"),
           std::string("camion aeiouu"));
  CHECK_EQ(Normalize("\xC3\x91""and\xC3\xBA"), std::string("\xC3\xB1""andu"));  // n-tilde kept
  CHECK_EQ(Normalize("  ...  "), std::string());
  CHECK_EQ(Tokenize("Uno, dos;  tres").size(), std::size_t(3));

  // WER by hand. Each case: reference words N, edits S+D+I.
  // "el gato negro duerme" vs "el gato duerme mucho": delete negro, insert mucho -> 2/4.
  CHECK_NEAR(Wer("el gato negro duerme", "el gato duerme mucho"), 0.5, 1e-12);
  // "hola mundo" vs "hola": 1 deletion / 2.
  CHECK_NEAR(Wer("hola mundo", "hola"), 0.5, 1e-12);
  // "a b c d" vs "x b d": a->x substitution, c deleted -> 2/4.
  CHECK_NEAR(Wer("a b c d", "x b d"), 0.5, 1e-12);
  // Case, punctuation and accents are normalized away: identical -> 0.
  CHECK_NEAR(Wer("Uno, dos! Tres cuatro cinco.", "uno dos tres cuatro cinco"), 0.0, 1e-12);
  CHECK_NEAR(Wer("Camión", "camion"), 0.0, 1e-12);
  // One reference word, three hypothesis words: 2 insertions / 1 = 2.0 (WER may exceed 1).
  CHECK_NEAR(Wer("a", "a b c"), 2.0, 1e-12);
  // Four words fully wrong, same length: 4 substitutions / 4 = 1.0.
  CHECK_NEAR(Wer("uno dos tres cuatro", "cinco seis siete ocho"), 1.0, 1e-12);
  CHECK_NEAR(Wer("", ""), 0.0, 1e-12);
  CHECK_NEAR(Wer("", "algo"), 1.0, 1e-12);
  CHECK_NEAR(Wer("algo", ""), 1.0, 1e-12);

  // English terms. Reference tokens: usamos el deploy en el cloud server = 7, English = 3.
  const std::string ref = "Usamos el deploy en el cloud server";
  CHECK_NEAR(EnglishShare(ref), 3.0 / 7.0, 1e-12);
  CHECK(IsEnglishTerm("deploy"));
  CHECK(!IsEnglishTerm("el"));
  CHECK(!IsEnglishTerm("son"));  // Spanish word, deliberately not in the lexicon
  // cloud -> clown is the only English-term error: 1/3.
  CHECK_NEAR(EnglishTermErrorRate(ref, "usamos el deploy en el clown server"), 1.0 / 3.0, 1e-12);
  // Dropping "server" is also an English-term error: 1/3. Non-English errors do not count.
  CHECK_NEAR(EnglishTermErrorRate(ref, "usamos el deploy en el cloud"), 1.0 / 3.0, 1e-12);
  CHECK_NEAR(EnglishTermErrorRate(ref, "usamos la deploy en la cloud server"), 0.0, 1e-12);
  CHECK(EnglishTermErrorRate("solo palabras en espanol", "solo palabras") < 0);
  CHECK_NEAR(EnglishShare(""), 0.0, 1e-12);

  // SHA-256 known vectors.
  CHECK_EQ(Sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(Sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(Sha256Hex(std::string(1000, 'a')),
           std::string("41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"));
  TEST_MAIN_END();
}
