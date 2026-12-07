#include "jianhuan/text_utils.h"

#include <cassert>
#include <iostream>
#include <string>
#include <unordered_set>

namespace {

int Fail(const char* message) {
  std::cerr << "text_utils test failed: " << message << "\n";
  return 1;
}

int TestDecodeUtf8() {
  const std::string input = "a\xE4\xB8\xAD\xF0\x9F\x98\x84";
  const std::u32string actual = jianhuan::text_utils::DecodeUtf8(input);
  std::u32string expected = U"a\u4E2D";
  expected.push_back(static_cast<char32_t>(0x1F604));
  if (actual != expected) return Fail("DecodeUtf8 mixed ascii/cjk/emoji");
  if (jianhuan::text_utils::DecodeUtf8("") != U"") return Fail("DecodeUtf8 empty");
  return 0;
}

int TestIsAdjacentKey() {
  if (!jianhuan::text_utils::IsAdjacentKey('i', 'o')) return Fail("i/o adjacent");
  if (!jianhuan::text_utils::IsAdjacentKey('a', 's')) return Fail("a/s adjacent");
  if (jianhuan::text_utils::IsAdjacentKey('q', 'p')) return Fail("q/p not adjacent");
  if (jianhuan::text_utils::IsAdjacentKey('1', 'a')) return Fail("non-letter not adjacent");
  return 0;
}

int TestAdjEditDistance() {
  const double identical = jianhuan::text_utils::ComputeAdjEditDistance("nihao", "nihao");
  if (identical != 0.0) return Fail("identical distance 0");
  const double adjacent = jianhuan::text_utils::ComputeAdjEditDistance("nishui", "nishuo");
  if (adjacent != 0.5) return Fail("adjacent substitution 0.5");
  const double transposed = jianhuan::text_utils::ComputeAdjEditDistance("ab", "ba");
  if (transposed != 0.5) return Fail("transposition 0.5");
  const double inserted = jianhuan::text_utils::ComputeAdjEditDistance("went", "wenti");
  if (inserted != 1.0) return Fail("insertion 1.0");
  return 0;
}

int TestSyllables() {
  const std::unordered_set<std::string> syllables = {"ni", "hao", "wo", "men", "shi", "jie"};
  if (jianhuan::text_utils::CountSyllables(syllables, "nihao") != 2) return Fail("nihao 2 syllables");
  if (jianhuan::text_utils::CountSyllables(syllables, "wo") != 1) return Fail("wo 1 syllable");
  if (jianhuan::text_utils::CountSyllables(syllables, "xyz") != -1) return Fail("xyz not segmentable");
  if (!jianhuan::text_utils::IsValidSyllableSequence(syllables, "women")) return Fail("women valid");
  if (jianhuan::text_utils::IsValidSyllableSequence(syllables, "womx")) return Fail("womx invalid");
  return 0;
}

}  // namespace

int main() {
  if (TestDecodeUtf8()) return 1;
  if (TestIsAdjacentKey()) return 1;
  if (TestAdjEditDistance()) return 1;
  if (TestSyllables()) return 1;
  std::cout << "text_utils ok\n";
  return 0;
}