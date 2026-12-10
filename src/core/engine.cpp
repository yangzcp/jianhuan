#include "jianhuan/engine.h"
#include "jianhuan/settings.h"
#include "jianhuan/text_utils.h"

#include <rime_api.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace jianhuan {
namespace {
constexpr double kUserFreqWeight = 2.0;
constexpr double kUserPhraseBonus = 14.0;
constexpr std::int64_t kUserFreqHalfLifeSec = 30 * 24 * 3600;
constexpr double kNativeBonus = 0.25;
constexpr double kEmojiBonus = 5.0;
constexpr double kEnglishExactBonus = 6.0;
constexpr double kRawFallbackPenalty = 100.0;
constexpr double kCodeLengthPenalty = 0.001;
constexpr double kLmTieBreakWeight = 0.01;
constexpr double kAdjacentPenaltyWeight = 0.3;
constexpr double kStrayPenalty = 3.0;
constexpr double kExactWordBonus = 12.0;
constexpr double kCompletionBonus = 4.0;
constexpr double kMixedBonus = 20.0;
constexpr double kTypoBonus = 6.0;
constexpr double kPredictCoverageBonus = 6.0;
constexpr double kPartialCoverBonus = 8.0;
constexpr double kTraditionalPenalty = 3.0;
constexpr std::size_t kMaxS2tWord = 8;
constexpr std::size_t kMaxTypoInject = 8;
constexpr std::size_t kMaxMixedInject = 10;
constexpr std::size_t kMaxVariants = 80;
constexpr int kDefaultPageSize = 5;
constexpr int kMinMixedEnglish = 4;
constexpr int kMinMixedSyllables = 2;
constexpr int kMinPredictInput = 3;
constexpr int kMinPredictCoverageInput = 5;
constexpr char32_t kLmBos = 0x02;
constexpr double kVModeBonus = 30.0;
constexpr double kContextWeight = 1.0;
struct FuzzyFlags {
  bool zh = true;
  bool ch = true;
  bool sh = true;
  bool nl = true;
  bool eng = true;
  bool ing = true;
  bool ang = true;
};
bool ContainsText(const std::vector<Candidate>& candidates, const std::string& text) {
  return std::any_of(candidates.begin(), candidates.end(),
                     [&](const Candidate& c) { return c.text == text; });
}
bool ContainsString(const std::vector<std::string>& texts, const std::string& text) {
  return std::find(texts.begin(), texts.end(), text) != texts.end();
}
}  // namespace
struct Engine::Impl {
  struct SessionRank {
    std::vector<int> perm;
    int rime_count = 0;
    std::vector<std::string> injected;
    std::vector<std::string> mixed_injected;
    std::string pending_commit;
    std::string composed_text;
    std::string composed_code;
  };
  struct UserFreqEntry {
    double weight = 0;
    std::int64_t epoch = 0;
  };
  RimeApi* api = nullptr;
  std::mutex mutex;
  bool initialized = false;
  std::string user_data_dir;
  std::unordered_map<std::string, std::vector<std::string>> predict;
  std::unordered_map<std::string, int> predict_len;
  bool predict_loaded = false;
  std::unordered_map<std::string, double> freq;
  std::unordered_map<std::string, UserFreqEntry> user_freq;
  std::string user_freq_path;
  std::unordered_map<std::string, std::vector<std::string>> user_phrases;
  std::string user_phrases_path;
  std::unordered_map<std::string, std::string> code;
  std::unordered_map<std::string, std::string> revcode;
  std::unordered_set<std::string> syllables;
  std::unordered_set<char32_t> traditional;
  std::unordered_map<std::string, std::string> leadingChar;
  std::unordered_map<std::string, std::string> s2t;
  bool output_traditional = false;
  std::unordered_set<std::string> english;
  int page_size = kDefaultPageSize;
  bool fuzzy = true;
  FuzzyFlags fuzzyFlags;
  char32_t last_char = 0;
  bool navigate = false;
  std::unordered_map<char32_t, std::uint32_t> uni;
  std::unordered_map<std::uint64_t, std::uint32_t> bi;
  std::uint32_t vocab = 0;
  bool lm_loaded = false;
  std::unordered_map<std::uint64_t, SessionRank> rank;
};
namespace {
void LoadPredict(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  constexpr std::size_t kMinPrefix = 3;
  constexpr std::size_t kMaxPerPrefix = 6;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    const std::string text = line.substr(0, tab);
    const std::string code = line.substr(tab + 1);
    if (text.empty() || code.size() < kMinPrefix) continue;
    for (std::size_t len = kMinPrefix; len <= code.size(); ++len) {
      auto& bucket = impl->predict[code.substr(0, len)];
      if (!ContainsString(bucket, text)) {
        bucket.push_back(text);
        impl->predict_len[text] = static_cast<int>(code.size());
      }
    }
  }
  for (auto& [prefix, bucket] : impl->predict) {
    std::stable_sort(bucket.begin(), bucket.end(), [&](const std::string& a, const std::string& b) {
      return impl->predict_len[a] < impl->predict_len[b];
    });
    if (bucket.size() > kMaxPerPrefix) bucket.resize(kMaxPerPrefix);
  }
  impl->predict_loaded = !impl->predict.empty();
}
void LoadFreq(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    const std::string text = line.substr(0, tab);
    if (text.empty()) continue;
    impl->freq[text] = std::stod(line.substr(tab + 1));
  }
}
void LoadCode(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    impl->code[line.substr(0, tab)] = line.substr(tab + 1);
  }
}
void LoadRevCode(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    impl->revcode[line.substr(0, tab)] = line.substr(tab + 1);
  }
}
void LoadSyllables(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty()) impl->syllables.insert(line);
  }
}
void BuildLeadingChar(Engine::Impl* impl) {
  for (const auto& [text, code] : impl->code) {
    if (impl->syllables.count(code) == 0) continue;
    const auto cur = impl->leadingChar.find(code);
    const auto fit = impl->freq.find(text);
    const double freq = fit != impl->freq.end() ? fit->second : 0.0;
    if (cur == impl->leadingChar.end()) {
      impl->leadingChar[code] = text;
    } else {
      const auto cit = impl->freq.find(cur->second);
      const double curFreq = cit != impl->freq.end() ? cit->second : 0.0;
      if (freq > curFreq) impl->leadingChar[code] = text;
    }
  }
}

void LoadTraditional(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const std::u32string points = text_utils::DecodeUtf8(line);
    if (points.size() == 1) impl->traditional.insert(points[0]);
  }
}
void LoadS2T(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    impl->s2t[line.substr(0, tab)] = line.substr(tab + 1);
  }
}

void LoadEnglish(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    const std::string word = line.substr(0, tab);
    if (word.size() >= 2) impl->english.insert(word);
  }
}
double DecayedUserFreq(const Engine::Impl::UserFreqEntry& entry, std::int64_t now) {
  const std::int64_t age = now > entry.epoch ? now - entry.epoch : 0;
  return entry.weight * std::pow(0.5, static_cast<double>(age) / kUserFreqHalfLifeSec);
}
void LoadUserFreq(Engine::Impl* impl, const std::string& path) {
  impl->user_freq_path = path;
  std::ifstream file(path);
  if (!file.is_open()) return;
  const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
  std::string line;
  while (std::getline(file, line)) {
    if (line.empty()) continue;
    const auto t1 = line.find('\t');
    if (t1 == std::string::npos) {
      auto& entry = impl->user_freq[line];
      entry.weight += 1.0;
      entry.epoch = now;
      continue;
    }
    const auto t2 = line.find('\t', t1 + 1);
    const std::string text = line.substr(0, t1);
    Engine::Impl::UserFreqEntry entry;
    entry.weight = std::stod(line.substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1));
    entry.epoch = t2 == std::string::npos ? now : std::stoll(line.substr(t2 + 1));
    impl->user_freq[text] = entry;
  }
}
void RecordUserFreq(Engine::Impl* impl, const std::string& text) {
  if (text.empty() || impl->user_freq_path.empty()) return;
  const std::u32string points = text_utils::DecodeUtf8(text);
  if (!points.empty()) impl->last_char = points.back();
  const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
  auto& entry = impl->user_freq[text];
  entry.weight = DecayedUserFreq(entry, now) + 1.0;
  entry.epoch = now;
  std::ofstream file(impl->user_freq_path, std::ios::app);
  if (file.is_open()) file << text << "\t" << entry.weight << "\t" << entry.epoch << "\n";
}
void LoadUserPhrases(Engine::Impl* impl, const std::string& path) {
  impl->user_phrases_path = path;
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) continue;
    const std::string code = line.substr(0, tab);
    const std::string text = line.substr(tab + 1);
    if (code.empty() || text.empty()) continue;
    auto& bucket = impl->user_phrases[code];
    if (!ContainsString(bucket, text)) bucket.push_back(text);
  }
}
void RecordUserPhrase(Engine::Impl* impl, const std::string& code, const std::string& text) {
  if (code.empty() || text.empty() || impl->user_phrases_path.empty()) return;
  auto& bucket = impl->user_phrases[code];
  if (ContainsString(bucket, text)) return;
  bucket.push_back(text);
  std::ofstream file(impl->user_phrases_path, std::ios::app);
  if (file.is_open()) file << code << "\t" << text << "\n";
}
void LoadLm(Engine::Impl* impl, const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) return;
  std::string line;
  while (std::getline(file, line)) {
    const auto t1 = line.find('\t');
    if (t1 == std::string::npos) continue;
    const auto t2 = line.find('\t', t1 + 1);
    if (t2 == std::string::npos) continue;
    const std::string type = line.substr(0, t1);
    const std::u32string chars = text_utils::DecodeUtf8(line.substr(t1 + 1, t2 - t1 - 1));
    const std::uint32_t count = static_cast<std::uint32_t>(std::stoul(line.substr(t2 + 1)));
    if (type == "U" && chars.size() == 1) {
      impl->uni[chars[0]] = count;
    } else if (type == "B" && chars.size() == 2) {
      impl->bi[(static_cast<std::uint64_t>(chars[0]) << 32) | chars[1]] = count;
    }
  }
  impl->vocab = static_cast<std::uint32_t>(impl->uni.size());
  impl->lm_loaded = impl->vocab > 0;
}
double ComputeLmScore(Engine::Impl* impl, const std::string& text) {
  const std::u32string chars = text_utils::DecodeUtf8(text);
  if (chars.empty()) return -10.0;
  double sum = 0;
  char32_t prev = kLmBos;
  for (char32_t c : chars) {
    const auto bit = impl->bi.find((static_cast<std::uint64_t>(prev) << 32) | c);
    const auto uit = impl->uni.find(prev);
    const double num = (bit != impl->bi.end() ? bit->second : 0) + 1.0;
    const double den = (uit != impl->uni.end() ? uit->second : 0) + impl->vocab + 1.0;
    sum += std::log(num / den);
    prev = c;
  }
  return sum / static_cast<double>(chars.size());
}
std::vector<std::string> BuildTypoFuzzyVariants(const std::string& input, bool fuzzyOnly, const FuzzyFlags& flags) {
  std::vector<std::string> out;
  const auto push = [&](std::string variant) {
    if (variant != input && variant.size() >= 2 && out.size() < kMaxVariants &&
        !ContainsString(out, variant)) {
      out.push_back(std::move(variant));
    }
  };
  const char* rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
  const auto neighbors = [&](char key) {
    std::string result;
    for (const char* row : rows) {
      for (int i = 0; row[i]; i++) {
        if (row[i] == key) {
          if (i > 0) result += row[i - 1];
          if (row[i + 1]) result += row[i + 1];
        }
      }
    }
    return result;
  };
  for (std::size_t i = 0; i < input.size(); i++) {
    if (!fuzzyOnly) {
      push(input.substr(0, i) + input.substr(i + 1));
      if (i + 1 < input.size()) {
        std::string variant = input;
        std::swap(variant[i], variant[i + 1]);
        push(variant);
      }
      for (char key : neighbors(input[i])) {
        std::string variant = input;
        variant[i] = key;
        push(variant);
      }
    }
    if (flags.nl && (input[i] == 'n' || input[i] == 'l')) {
      std::string variant = input;
      variant[i] = (input[i] == 'n') ? 'l' : 'n';
      push(variant);
    }
    if (input[i] == 's' && flags.sh) push(input.substr(0, i + 1) + "h" + input.substr(i + 1));
    if (input[i] == 'c' && flags.ch) push(input.substr(0, i + 1) + "h" + input.substr(i + 1));
    if (input[i] == 'z' && flags.zh) push(input.substr(0, i + 1) + "h" + input.substr(i + 1));
  }
  const auto replaceSuffix = [&](const std::string& from, const std::string& to) {
    if (!flags.eng && !flags.ing && !flags.ang) return;
    if (input.size() >= from.size() && input.compare(input.size() - from.size(), from.size(), from) == 0) {
      push(input.substr(0, input.size() - from.size()) + to);
    }
  };
  if (flags.eng) { replaceSuffix("eng", "en"); replaceSuffix("en", "eng"); }
  if (flags.ing) { replaceSuffix("ing", "in"); replaceSuffix("in", "ing"); }
  if (flags.ang) { replaceSuffix("ang", "an"); replaceSuffix("an", "ang"); }
  return out;
}
void InjectPredictions(Engine::Impl* impl, Context& context, const std::string& input,
                       std::vector<std::string>& injected, bool& fullMatch) {
  if (context.page_no != 0 || !impl->predict_loaded ||
      input.size() < static_cast<std::size_t>(kMinPredictInput) ||
      impl->syllables.count(input) > 0) {
    return;
  }
  const auto pit = impl->predict.find(input);
  if (pit == impl->predict.end() || pit->second.empty()) return;
  const int inputLen = static_cast<int>(input.size());
  for (const auto& text : pit->second) {
    if (impl->predict_len[text] != inputLen) continue;
    if (ContainsText(context.candidates, text)) {
      fullMatch = true;
      break;
    }
  }
  if (fullMatch) return;
  for (const auto& text : pit->second) {
    if (!ContainsText(context.candidates, text)) {
      context.candidates.push_back({text, ""});
      injected.push_back(text);
    }
  }
}
void InjectTypoCorrections(Engine::Impl* impl, Context& context, const std::string& input,
                           bool fullMatch, std::vector<std::string>& injected,
                           std::vector<std::string>& typoInjected) {
  if (context.page_no != 0 || fullMatch || input.size() < 2 ||
      impl->predict.find(input) != impl->predict.end()) {
    return;
  }
  bool fuzzyOnly = impl->syllables.count(input) > 0;
  std::vector<std::string> fullVariants;
  if (!fuzzyOnly && text_utils::IsValidSyllableSequence(impl->syllables, input)) {
    const auto kit = impl->revcode.find(input);
    if (kit != impl->revcode.end()) {
      const auto kif = impl->freq.find(kit->second);
      const double knownFreq = kif != impl->freq.end() ? kif->second : 0.0;
      double bestTarget = 0.0;
      fullVariants = BuildTypoFuzzyVariants(input, false, impl->fuzzyFlags);
      for (const auto& variant : fullVariants) {
        const auto rit = impl->revcode.find(variant);
        if (rit == impl->revcode.end()) continue;
        const auto fit = impl->freq.find(rit->second);
        if (fit != impl->freq.end()) bestTarget = std::max(bestTarget, fit->second);
      }
      fuzzyOnly = knownFreq >= bestTarget;
    }
  }
  const std::vector<std::string> variants =
      fuzzyOnly ? BuildTypoFuzzyVariants(input, true, impl->fuzzyFlags)
                : (fullVariants.empty() ? BuildTypoFuzzyVariants(input, false, impl->fuzzyFlags)
                                        : fullVariants);
  std::vector<std::pair<std::string, double>> hits;
  for (const auto& variant : variants) {
    const auto rit = impl->revcode.find(variant);
    if (rit == impl->revcode.end()) continue;
    const auto fit = impl->freq.find(rit->second);
    hits.emplace_back(rit->second, fit != impl->freq.end() ? fit->second : 0.0);
  }
  std::stable_sort(hits.begin(), hits.end(),
                   [](const auto& a, const auto& b) { return a.second > b.second; });
  for (const auto& [text, freq] : hits) {
    if (injected.size() >= kMaxTypoInject) break;
    if (!ContainsText(context.candidates, text)) {
      context.candidates.push_back({text, ""});
      injected.push_back(text);
      typoInjected.push_back(text);
    }
  }
}
void InjectMixedInput(Engine::Impl* impl, Context& context, const std::string& input,
                      std::vector<std::string>& injected, std::vector<std::string>& mixedInjected) {
  if (context.page_no != 0 || input.size() < 4) return;
  const auto addMixed = [&](const std::string& text) {
    if (injected.size() >= kMaxMixedInject) return;
    mixedInjected.push_back(text);
    if (!ContainsText(context.candidates, text)) {
      context.candidates.push_back({text, ""});
      injected.push_back(text);
    }
  };
  for (const auto& english : impl->english) {
    if (injected.size() >= kMaxMixedInject) break;
    if (english.size() < static_cast<std::size_t>(kMinMixedEnglish) || input.size() <= english.size()) continue;
    if (text_utils::IsValidSyllableSequence(impl->syllables, english)) continue;
    if (input.compare(input.size() - english.size(), english.size(), english) == 0) {
      const std::string prefix = input.substr(0, input.size() - english.size());
      const auto pit = impl->revcode.find(prefix);
      if (pit != impl->revcode.end() &&
          text_utils::CountSyllables(impl->syllables, prefix) >= kMinMixedSyllables) {
        addMixed(pit->second + english);
      }
    }
    if (input.compare(0, english.size(), english) == 0) {
      const std::string suffix = input.substr(english.size());
      const auto sit = impl->revcode.find(suffix);
      if (sit != impl->revcode.end() &&
          text_utils::CountSyllables(impl->syllables, suffix) >= kMinMixedSyllables) {
        addMixed(english + sit->second);
      }
    }
  }
}
double ComputeCandidateScore(Engine::Impl* impl, const std::string& text, bool native,
                             const std::string& input, const std::vector<std::string>& typoInjected,
                             const std::vector<std::string>& mixedInjected,
                             const std::vector<std::string>& vmodeInjected,
                             const std::vector<std::string>& learnedInjected,
                             const std::string& fullPreview, bool allowPreview) {
  const auto fit = impl->freq.find(text);
  const double freq = fit != impl->freq.end() ? fit->second : 0.0;
  double score = std::log10(freq + 1.0);
  const auto ufit = impl->user_freq.find(text);
  if (ufit != impl->user_freq.end()) {
    const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    score += kUserFreqWeight * std::log10(DecayedUserFreq(ufit->second, now) + 1.0);
  }
  if (native) score += kNativeBonus;
  for (unsigned char ch : text) {
    if (ch >= 0xF0) {
      score += kEmojiBonus;
      break;
    }
  }
  const std::u32string points = text_utils::DecodeUtf8(text);
  for (char32_t point : points) {
    if (impl->traditional.count(point)) {
      score -= kTraditionalPenalty;
      break;
    }
  }
  if (native && text == input) {
    if (freq <= 0.0) {
      score -= kRawFallbackPenalty;
    } else if (impl->syllables.count(input) == 0) {
      score += kEnglishExactBonus;
    }
  }
  const auto lit = impl->predict_len.find(text);
  const int codeLen = lit != impl->predict_len.end() ? lit->second : 0;
  score -= kCodeLengthPenalty * codeLen;
  if (impl->lm_loaded) score += kLmTieBreakWeight * ComputeLmScore(impl, text);
  const auto cit = impl->code.find(text);
  const bool hasCode = cit != impl->code.end();
  const std::string code = hasCode ? cit->second : std::string{};
  if (hasCode && code != input && ContainsString(typoInjected, text)) {
    score -= kAdjacentPenaltyWeight * text_utils::ComputeAdjEditDistance(input, code);
  }
  if (native && hasCode && code != input) {
    const bool prefix = code.compare(0, input.size(), input) == 0 ||
                        input.compare(0, code.size(), code) == 0;
    const auto b = impl->predict.find(input);
    const bool inBucket = b != impl->predict.end() && ContainsString(b->second, text);
    if (!prefix && !inBucket) score -= kStrayPenalty;
  }
  if (allowPreview && native && hasCode && code.size() < input.size() &&
      input.compare(0, code.size(), code) == 0 &&
      impl->predict.find(input) == impl->predict.end()) {
    score += kPartialCoverBonus;
  }
  if (freq > 0.0 && hasCode) {
    if (code == input) {
      score += kExactWordBonus;
    } else if (code.size() > input.size() && code.compare(0, input.size(), input) == 0) {
      score += kCompletionBonus;
    }
  }
  if (ContainsString(mixedInjected, text)) score += kMixedBonus;
  if (ContainsString(vmodeInjected, text)) score += kVModeBonus;
  if (ContainsString(learnedInjected, text)) score += kUserPhraseBonus;
  if (impl->last_char != 0 && !text.empty()) {
    const auto bit = impl->bi.find((static_cast<std::uint64_t>(impl->last_char) << 32) | points[0]);
    const auto uit = impl->uni.find(impl->last_char);
    const double num = (bit != impl->bi.end() ? bit->second : 0) + 1.0;
    const double den = (uit != impl->uni.end() ? uit->second : 0) + impl->vocab + 1.0;
    score += kContextWeight * std::log(num / den);
  }
  if (ContainsString(typoInjected, text)) score += kTypoBonus;
  if (input.size() >= static_cast<std::size_t>(kMinPredictCoverageInput) &&
      codeLen >= static_cast<int>(input.size())) {
    const auto b = impl->predict.find(input);
    if (b != impl->predict.end() && ContainsString(b->second, text)) score += kPredictCoverageBonus;
  }
  return score;
}
void RankAndTruncate(Engine::Impl* impl, Context& context, int nativeCount, int nativeHighlighted,
                     const std::string& input, const std::vector<std::string>& typoInjected,
                     const std::vector<std::string>& mixedInjected,
                     const std::vector<std::string>& vmodeInjected,
                     const std::vector<std::string>& learnedInjected,
                     const std::string& fullPreview, bool allowPreview, bool preserveHighlight, std::vector<int>& orderOut) {
  const int total = static_cast<int>(context.candidates.size());
  std::vector<double> scores(total);
  for (int i = 0; i < total; ++i) {
    scores[i] = ComputeCandidateScore(impl, context.candidates[i].text, i < nativeCount, input,
                                      typoInjected, mixedInjected, vmodeInjected, learnedInjected, fullPreview, allowPreview);
  }
  std::vector<int> order(total);
  for (int i = 0; i < total; ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return scores[a] > scores[b]; });
  const std::vector<int> fullOrder = order;
  std::vector<Candidate> ranked;
  ranked.reserve(total);
  for (int idx : order) ranked.push_back(context.candidates[idx]);
  const int page = impl->page_size > 0 ? impl->page_size
                                       : (context.page_size > 0 ? context.page_size : kDefaultPageSize);
  if (static_cast<int>(ranked.size()) > page) {
    ranked.resize(page);
    order.resize(page);
  }
  const bool multiSyllable = input.size() >= 2 && impl->syllables.count(input) == 0;
  if (multiSyllable && page >= 2) {
    std::string firstSyllable;
    for (std::size_t len = std::min<std::size_t>(6, input.size()); len >= 1; len--) {
      if (impl->syllables.count(input.substr(0, len))) {
        firstSyllable = input.substr(0, len);
        break;
      }
    }
    const auto isLeadingChar = [&](int idx) {
      if (firstSyllable.empty()) return false;
      const auto cit = impl->code.find(context.candidates[idx].text);
      return cit != impl->code.end() && cit->second == firstSyllable;
    };
    bool hasLeading = false;
    for (int idx : order) {
      if (isLeadingChar(idx)) { hasLeading = true; break; }
    }
    if (!hasLeading) {
      for (int idx : fullOrder) {
        if (isLeadingChar(idx)) {
          ranked.insert(ranked.begin() + 1, context.candidates[idx]);
          order.insert(order.begin() + 1, idx);
          if (static_cast<int>(ranked.size()) > page) {
            ranked.pop_back();
            order.pop_back();
          }
          break;
        }
      }
    }
  }
  int displayedHighlight = 0;
  if (preserveHighlight) {
    for (int pos = 0; pos < static_cast<int>(order.size()); ++pos) {
      if (order[pos] == nativeHighlighted) {
        displayedHighlight = pos;
        break;
      }
    }
  }
  context.highlighted = displayedHighlight;
  context.candidates = std::move(ranked);
  orderOut = std::move(order);
}
std::string EdgeChar(const std::string& text, bool first) {
  if (text.empty()) return {};
  if (first) {
    std::size_t end = 1;
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) end++;
    return text.substr(0, end);
  }
  std::size_t start = text.size() - 1;
  while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) start--;
  return text.substr(start);
}
void ApplyPrefs(Engine::Impl* impl, const Settings& prefs) {
  impl->page_size = prefs.page_size > 0 ? prefs.page_size : kDefaultPageSize;
  impl->fuzzy = prefs.fuzzy;
  impl->fuzzyFlags.zh = prefs.fuzzy_zh;
  impl->fuzzyFlags.ch = prefs.fuzzy_ch;
  impl->fuzzyFlags.sh = prefs.fuzzy_sh;
  impl->fuzzyFlags.nl = prefs.fuzzy_nl;
  impl->fuzzyFlags.eng = prefs.fuzzy_eng;
  impl->fuzzyFlags.ing = prefs.fuzzy_ing;
  impl->fuzzyFlags.ang = prefs.fuzzy_ang;
  if (!prefs.fuzzy) {
    impl->fuzzyFlags = FuzzyFlags{false, false, false, false, false, false, false};
  }
  impl->output_traditional = prefs.output_traditional;
}
std::string ToTraditional(Engine::Impl* impl, const std::string& text) {
  if (!impl->output_traditional || impl->s2t.empty()) return text;
  std::vector<std::size_t> off;
  for (std::size_t i = 0; i < text.size();) {
    off.push_back(i);
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    i += lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : 4;
  }
  off.push_back(text.size());
  const std::size_t n = off.size() - 1;
  std::string out;
  std::size_t i = 0;
  while (i < n) {
    bool matched = false;
    for (std::size_t j = std::min(n, i + kMaxS2tWord); j > i; j--) {
      const auto it = impl->s2t.find(text.substr(off[i], off[j] - off[i]));
      if (it != impl->s2t.end()) {
        out += it->second;
        i = j;
        matched = true;
        break;
      }
    }
    if (!matched) {
      out += text.substr(off[i], off[i + 1] - off[i]);
      i++;
    }
  }
  return out;
}
}  // namespace
Engine& Engine::instance() {
  static Engine engine;
  return engine;
}
Engine::~Engine() {
  shutdown();
}
bool Engine::initialized() const {
  return impl_ && impl_->initialized;
}
bool Engine::initialize(const std::string& shared_data_dir, const std::string& user_data_dir) {
  if (!impl_) impl_ = new Impl();
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->initialized) return true;
  std::error_code ec;
  std::filesystem::create_directories(user_data_dir, ec);
#ifdef _WIN32
  const unsigned long pid = GetCurrentProcessId();
#else
  const unsigned long pid = getpid();
#endif
  const auto rime_user = std::filesystem::path(user_data_dir) / ("proc_" + std::to_string(pid));
  std::filesystem::create_directories(rime_user, ec);
  std::filesystem::create_directories(rime_user / "log", ec);
  const auto src_phrase = std::filesystem::path(shared_data_dir) / "custom_phrase.txt";
  const auto dst_phrase = rime_user / "custom_phrase.txt";
  if (std::filesystem::exists(src_phrase) && !std::filesystem::exists(dst_phrase)) {
    std::filesystem::copy_file(src_phrase, dst_phrase, ec);
  }
  const std::filesystem::path shared(shared_data_dir);
  LoadPredict(impl_, (shared / "jianhuan_predict.txt").string());
  LoadFreq(impl_, (shared / "jianhuan_freq.txt").string());
  LoadCode(impl_, (shared / "jianhuan_code.txt").string());
  LoadRevCode(impl_, (shared / "jianhuan_revcode.txt").string());
  LoadSyllables(impl_, (shared / "jianhuan_syllables.txt").string());
  LoadEnglish(impl_, (shared / "jianhuan_english.dict.yaml").string());
  LoadTraditional(impl_, (shared / "jianhuan_traditional.txt").string());
  LoadS2T(impl_, (shared / "jianhuan_s2t.txt").string());
  BuildLeadingChar(impl_);
  Settings prefs;
  if (load_settings(user_data_dir, prefs)) ApplyPrefs(impl_, prefs);
  LoadLm(impl_, (shared / "jianhuan_lm.txt").string());
  LoadUserFreq(impl_, (std::filesystem::path(user_data_dir) / "jianhuan_user_freq.txt").string());
  LoadUserPhrases(impl_, (std::filesystem::path(user_data_dir) / "jianhuan_user_phrases.txt").string());
  RimeApi* api = rime_get_api();
  if (!api) return false;
  RimeTraits traits = {};
  RIME_STRUCT_INIT(RimeTraits, traits);
  const std::string rime_user_str = rime_user.string();
  const std::string log_dir = (rime_user / "log").string();
  traits.shared_data_dir = shared_data_dir.c_str();
  traits.user_data_dir = rime_user_str.c_str();
  traits.distribution_name = "Jianhuan";
  traits.distribution_code_name = "jianhuan";
  traits.distribution_version = JIANHUAN_VERSION;
  traits.app_name = "rime.jianhuan";
  traits.min_log_level = 2;
  traits.log_dir = log_dir.c_str();
  api->setup(&traits);
  api->initialize(&traits);
  const bool has_prebuilt = std::filesystem::exists(shared / "build" / "jianhuan_pinyin.table.bin");
  if (!has_prebuilt) {
    api->start_maintenance(false);
    api->join_maintenance_thread();
    api->deploy_schema((shared / "jianhuan_pinyin.schema.yaml").string().c_str());
    api->deploy_schema((shared / "jianhuan_double_pinyin.schema.yaml").string().c_str());
  }
  impl_->api = api;
  impl_->initialized = true;
  impl_->user_data_dir = user_data_dir;
  return true;
}
std::string Engine::user_data_dir() const {
  return impl_ ? impl_->user_data_dir : std::string{};
}
void Engine::reload_settings() {
  if (!initialized()) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  Settings prefs;
  if (load_settings(impl_->user_data_dir, prefs)) ApplyPrefs(impl_, prefs);
}
void Engine::set_output_traditional(bool value) {
  if (!initialized()) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->output_traditional = value;
}
void Engine::shutdown() {
  if (!impl_) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->initialized && impl_->api) impl_->api->finalize();
  impl_->initialized = false;
  impl_->api = nullptr;
}
std::uint64_t Engine::create_session() {
  if (!initialized()) return 0;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return static_cast<std::uint64_t>(impl_->api->create_session());
}
void Engine::destroy_session(std::uint64_t session) {
  if (!initialized() || session == 0) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->rank.erase(session);
  impl_->api->destroy_session(static_cast<RimeSessionId>(session));
}
bool Engine::process_key(std::uint64_t session, int keycode, int mask) {
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->api->process_key(static_cast<RimeSessionId>(session), keycode, mask) != False;
}
void Engine::clear_composition(std::uint64_t session) {
  if (!initialized() || session == 0) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->rank[session].pending_commit.clear();
  impl_->rank[session].composed_text.clear();
  impl_->rank[session].composed_code.clear();
  impl_->api->clear_composition(static_cast<RimeSessionId>(session));
}
bool Engine::get_commit(std::uint64_t session, std::string& text) {
  text.clear();
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  auto& rank = impl_->rank[session];
  auto& pending = rank.pending_commit;
  if (!pending.empty()) {
    text = pending;
    pending.clear();
  } else {
    RimeCommit commit = {};
    RIME_STRUCT_INIT(RimeCommit, commit);
    if (!impl_->api->get_commit(static_cast<RimeSessionId>(session), &commit)) return false;
    if (commit.text) text = commit.text;
    impl_->api->free_commit(&commit);
  }
  const char* raw = impl_->api->get_input(static_cast<RimeSessionId>(session));
  const std::string cur = raw ? raw : "";
  if (!cur.empty()) {
    rank.composed_text += text;
    return false;
  }
  const std::string combined = rank.composed_text + text;
  if (!rank.composed_text.empty()) {
    RecordUserPhrase(impl_, rank.composed_code, combined);
  }
  rank.composed_text.clear();
  rank.composed_code.clear();
  RecordUserFreq(impl_, combined);
  text = ToTraditional(impl_, combined);
  return true;
}
bool Engine::get_context(std::uint64_t session, Context& context) {
  context = Context{};
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  RimeContext ctx = {};
  RIME_STRUCT_INIT(RimeContext, ctx);
  if (!impl_->api->get_context(static_cast<RimeSessionId>(session), &ctx)) return false;
  if (ctx.composition.preedit) context.preedit = ctx.composition.preedit;
  context.preedit = impl_->rank[session].composed_text + context.preedit;
  context.page_no = ctx.menu.page_no;
  context.page_size = ctx.menu.page_size;
  context.is_last_page = ctx.menu.is_last_page != False;
  context.highlighted = ctx.menu.highlighted_candidate_index;
  for (int i = 0; i < ctx.menu.num_candidates; ++i) {
    const RimeCandidate& candidate = ctx.menu.candidates[i];
    context.candidates.push_back({candidate.text ? candidate.text : "",
                                  candidate.comment ? candidate.comment : ""});
  }
  const char* raw = impl_->api->get_input(static_cast<RimeSessionId>(session));
  const std::string input = raw ? raw : "";
  const bool allowPreview = text_utils::IsValidSyllableSequence(impl_->syllables, input);
  std::string fullPreview;
  if (RIME_STRUCT_HAS_MEMBER(ctx, ctx.commit_text_preview) && ctx.commit_text_preview) {
    fullPreview = ctx.commit_text_preview;
  }
  const int nativeCount = static_cast<int>(context.candidates.size());
  const int nativeHighlighted = context.highlighted;
  const bool preserveHighlight = impl_->navigate;
  impl_->navigate = false;
  std::vector<std::string> injected;
  std::vector<std::string> typoInjected;
  std::vector<std::string> mixedInjected;
  bool fullMatch = false;
  InjectPredictions(impl_, context, input, injected, fullMatch);
  InjectTypoCorrections(impl_, context, input, fullMatch, injected, typoInjected);
  InjectMixedInput(impl_, context, input, injected, mixedInjected);
  std::vector<std::string> learnedInjected;
  const auto upit = impl_->user_phrases.find(input);
  if (upit != impl_->user_phrases.end()) {
    for (const auto& text : upit->second) {
      if (!ContainsText(context.candidates, text)) {
        context.candidates.push_back({text, ""});
        injected.push_back(text);
        learnedInjected.push_back(text);
      }
    }
  }
  std::vector<std::string> vmodeInjected;
  for (const auto& text : text_utils::BuildVModeCandidates(input)) {
    if (!ContainsText(context.candidates, text)) {
      context.candidates.push_back({text, ""});
      injected.push_back(text);
      vmodeInjected.push_back(text);
    }
  }
  if (input.size() >= 2 && impl_->syllables.count(input) == 0) {
    std::string firstSyllable;
    for (std::size_t len = std::min<std::size_t>(6, input.size()); len >= 1; len--) {
      if (impl_->syllables.count(input.substr(0, len))) { firstSyllable = input.substr(0, len); break; }
    }
    const auto lit = impl_->leadingChar.find(firstSyllable);
    if (!firstSyllable.empty() && lit != impl_->leadingChar.end() &&
        !ContainsText(context.candidates, lit->second)) {
      context.candidates.push_back({lit->second, ""});
      injected.push_back(lit->second);
    }
  }
  std::vector<int> order;
  RankAndTruncate(impl_, context, nativeCount, nativeHighlighted, input, typoInjected, mixedInjected, vmodeInjected, learnedInjected, fullPreview, allowPreview, preserveHighlight, order);
  auto& rank = impl_->rank[session];
  rank.perm = std::move(order);
  rank.rime_count = nativeCount;
  rank.injected = std::move(injected);
  rank.pending_commit.clear();
  impl_->api->free_context(&ctx);
  return true;
}
bool Engine::is_composing(std::uint64_t session) {
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  RimeStatus status = {};
  RIME_STRUCT_INIT(RimeStatus, status);
  if (!impl_->api->get_status(static_cast<RimeSessionId>(session), &status)) return false;
  const bool composing = status.is_composing != False;
  impl_->api->free_status(&status);
  return composing;
}
std::string Engine::raw_input(std::uint64_t session) {
  if (!initialized() || session == 0) return {};
  std::lock_guard<std::mutex> lock(impl_->mutex);
  const char* input = impl_->api->get_input(static_cast<RimeSessionId>(session));
  return input ? std::string(input) : std::string{};
}
bool Engine::select_candidate_on_current_page(std::uint64_t session, std::size_t index) {
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  const char* raw = impl_->api->get_input(static_cast<RimeSessionId>(session));
  const std::string prior = raw ? raw : "";
  const auto& rank = impl_->rank[session];
  std::string selected;
  bool ok = false;
  bool segmented = false;
  if (rank.perm.empty()) {
    ok = impl_->api->select_candidate_on_current_page(static_cast<RimeSessionId>(session), index) != False;
  } else {
    const int merged = index < rank.perm.size() ? rank.perm[index] : static_cast<int>(index);
    if (merged < rank.rime_count) {
      RimeContext ctx = {};
      RIME_STRUCT_INIT(RimeContext, ctx);
      if (impl_->api->get_context(static_cast<RimeSessionId>(session), &ctx)) {
        if (merged < ctx.menu.num_candidates && ctx.menu.candidates[merged].text) {
          selected = ctx.menu.candidates[merged].text;
        }
        impl_->api->free_context(&ctx);
      }
      ok = impl_->api->select_candidate_on_current_page(static_cast<RimeSessionId>(session), merged) != False;
    } else {
      const int j = merged - rank.rime_count;
      if (j >= 0 && j < static_cast<int>(rank.injected.size())) {
        selected = rank.injected[j];
        const auto icit = impl_->code.find(selected);
        if (icit != impl_->code.end() && prior.size() > icit->second.size() &&
            prior.compare(0, icit->second.size(), icit->second) == 0) {
          auto& r = impl_->rank[session];
          if (r.composed_code.empty()) r.composed_code = prior;
          r.composed_text += selected;
          impl_->api->clear_composition(static_cast<RimeSessionId>(session));
          for (char c : prior.substr(icit->second.size())) {
            impl_->api->process_key(static_cast<RimeSessionId>(session), static_cast<unsigned char>(c), 0);
          }
          segmented = true;
        } else {
          impl_->rank[session].pending_commit = selected;
          impl_->api->clear_composition(static_cast<RimeSessionId>(session));
        }
        ok = true;
      }
    }
  }
  if (ok && !selected.empty() && !segmented) {
    const auto cit = impl_->code.find(selected);
    if (cit != impl_->code.end() && prior.size() > cit->second.size() &&
        prior.compare(0, cit->second.size(), cit->second) == 0) {
      RimeStatus status = {};
      RIME_STRUCT_INIT(RimeStatus, status);
      bool composing = false;
      if (impl_->api->get_status(static_cast<RimeSessionId>(session), &status)) {
        composing = status.is_composing != False;
        impl_->api->free_status(&status);
      }
      if (composing) {
        auto& r = impl_->rank[session];
        if (r.composed_code.empty()) r.composed_code = prior;
        r.composed_text += selected;
        impl_->api->clear_composition(static_cast<RimeSessionId>(session));
        for (char c : prior.substr(cit->second.size())) {
          impl_->api->process_key(static_cast<RimeSessionId>(session), static_cast<unsigned char>(c), 0);
        }
      }
    }
  }
  return ok;
}
bool Engine::commit_edge_char(std::uint64_t session, bool first) {
  if (!initialized() || session == 0) return false;
  Context ctx;
  if (!get_context(session, ctx) || ctx.candidates.empty()) return false;
  int hi = ctx.highlighted < 0 ? 0 : ctx.highlighted;
  if (hi >= static_cast<int>(ctx.candidates.size())) hi = 0;
  const std::string edge = EdgeChar(ctx.candidates[hi].text, first);
  if (edge.empty()) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->rank[session].pending_commit = edge;
  impl_->api->clear_composition(static_cast<RimeSessionId>(session));
  return true;
}
void Engine::set_navigate(bool value) {
  if (impl_) impl_->navigate = value;
}

bool Engine::change_page(std::uint64_t session, bool backward) {
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->api->change_page(static_cast<RimeSessionId>(session), backward ? True : False) != False;
}
void Engine::set_option(std::uint64_t session, const std::string& option, bool value) {
  if (!initialized() || session == 0) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->api->set_option(static_cast<RimeSessionId>(session), option.c_str(), value ? True : False);
}
bool Engine::get_option(std::uint64_t session, const std::string& option) {
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->api->get_option(static_cast<RimeSessionId>(session), option.c_str()) != False;
}
bool Engine::select_schema(std::uint64_t session, const std::string& schema_id) {
  if (!initialized() || session == 0) return false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->api->select_schema(static_cast<RimeSessionId>(session), schema_id.c_str()) != False;
}
std::string Engine::current_schema(std::uint64_t session) {
  if (!initialized() || session == 0) return {};
  std::lock_guard<std::mutex> lock(impl_->mutex);
  char buffer[256] = {};
  if (!impl_->api->get_current_schema(static_cast<RimeSessionId>(session), buffer, sizeof(buffer))) return {};
  return buffer;
}
}  // namespace jianhuan