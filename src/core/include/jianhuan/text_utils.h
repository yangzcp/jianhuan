#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <unordered_set>
#include <vector>

namespace jianhuan {
namespace text_utils {

/** Decode a UTF-8 string into UTF-32 code points. */
inline std::u32string DecodeUtf8(const std::string& text) {
  std::u32string out;
  for (std::size_t i = 0; i < text.size();) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    char32_t point = 0;
    int width = 1;
    if (lead < 0x80) { point = lead; width = 1; }
    else if ((lead & 0xE0) == 0xC0) { point = lead & 0x1F; width = 2; }
    else if ((lead & 0xF0) == 0xE0) { point = lead & 0x0F; width = 3; }
    else { point = lead & 0x07; width = 4; }
    for (int k = 1; k < width && i + k < text.size(); k++) {
      point = (point << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
    }
    out.push_back(point);
    i += width;
  }
  return out;
}

/** True when two QWERTY keys are horizontally or diagonally adjacent. */
inline bool IsAdjacentKey(char left, char right) {
  static const char* const rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
  int leftRow = -1, leftCol = -1, rightRow = -1, rightCol = -1;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; rows[r][c]; c++) {
      if (rows[r][c] == left) { leftRow = r; leftCol = c; }
      if (rows[r][c] == right) { rightRow = r; rightCol = c; }
    }
  }
  if (leftRow < 0 || rightRow < 0) return false;
  const int rowDelta = std::abs(leftRow - rightRow);
  const int colDelta = std::abs(leftCol - rightCol);
  return (rowDelta == 0 && colDelta == 1) || (rowDelta == 1 && colDelta <= 1);
}

/** Damerau-Levenshtein distance with keyboard-adjacency-weighted substitution. */
inline double ComputeAdjEditDistance(const std::string& left, const std::string& right) {
  const std::size_t rows = left.size();
  const std::size_t cols = right.size();
  std::vector<std::vector<double>> cost(rows + 1, std::vector<double>(cols + 1, 0));
  for (std::size_t i = 0; i <= rows; i++) cost[i][0] = static_cast<double>(i);
  for (std::size_t j = 0; j <= cols; j++) cost[0][j] = static_cast<double>(j);
  for (std::size_t i = 1; i <= rows; i++) {
    for (std::size_t j = 1; j <= cols; j++) {
      const double substitution = left[i - 1] == right[j - 1]
                                      ? 0.0
                                      : (IsAdjacentKey(left[i - 1], right[j - 1]) ? 0.5 : 1.0);
      double best = std::min({cost[i - 1][j] + 1.0, cost[i][j - 1] + 1.0, cost[i - 1][j - 1] + substitution});
      if (i > 1 && j > 1 && left[i - 1] == right[j - 2] && left[i - 2] == right[j - 1]) {
        best = std::min(best, cost[i - 2][j - 2] + 0.5);
      }
      cost[i][j] = best;
    }
  }
  return cost[rows][cols];
}

/** Count syllables by greedy longest-match; returns -1 when not fully segmentable. */
inline int CountSyllables(const std::unordered_set<std::string>& syllables, const std::string& input) {
  std::size_t pos = 0;
  int count = 0;
  while (pos < input.size()) {
    bool matched = false;
    for (std::size_t len = std::min<std::size_t>(6, input.size() - pos); len >= 1; len--) {
      if (syllables.count(input.substr(pos, len))) {
        pos += len;
        count++;
        matched = true;
        break;
      }
    }
    if (!matched) return -1;
  }
  return count;
}

/** True when the input segments cleanly into known pinyin syllables. */
inline bool IsValidSyllableSequence(const std::unordered_set<std::string>& syllables, const std::string& input) {
  return CountSyllables(syllables, input) >= 0;
}

/** Convert a digit string to per-digit Chinese numerals (lower or upper). */
inline std::string ToChineseNumerals(const std::string& digits, bool upper) {
  const char* lowerDigits[] = {"零", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
  const char* upperDigits[] = {"零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"};
  std::string out;
  for (char c : digits) {
    if (c < '0' || c > '9') return {};
    out += upper ? upperDigits[c - '0'] : lowerDigits[c - '0'];
  }
  return out;
}

/** Evaluate a simple + - * / expression (* / before + -). */
inline bool EvaluateExpression(const std::string& expr, double& result) {
  std::vector<double> nums;
  std::vector<char> ops;
  std::string number;
  const auto flush = [&]() {
    if (number.empty()) return false;
    nums.push_back(std::stod(number));
    number.clear();
    return true;
  };
  for (char c : expr) {
    if ((c >= '0' && c <= '9') || c == '.') {
      number += c;
    } else if (c == '+' || c == '-' || c == '*' || c == '/') {
      if (!flush()) return false;
      ops.push_back(c);
    } else {
      return false;
    }
  }
  if (!flush()) return false;
  if (nums.size() != ops.size() + 1) return false;
  std::vector<double> addends;
  std::vector<char> addops;
  addends.push_back(nums[0]);
  for (std::size_t i = 0; i < ops.size(); ++i) {
    if (ops[i] == '*') {
      addends.back() *= nums[i + 1];
    } else if (ops[i] == '/') {
      if (nums[i + 1] == 0) return false;
      addends.back() /= nums[i + 1];
    } else {
      addops.push_back(ops[i]);
      addends.push_back(nums[i + 1]);
    }
  }
  double acc = addends[0];
  for (std::size_t i = 0; i < addops.size(); ++i) {
    acc = addops[i] == '+' ? acc + addends[i + 1] : acc - addends[i + 1];
  }
  result = acc;
  return true;
}

/** v-mode candidates: v123 numerals, vdate dates, v expr calc, vemoji/vfh panels. */
inline std::vector<std::string> BuildVModeCandidates(const std::string& input) {
  std::vector<std::string> out;
  if (input.size() < 2 || input[0] != 'v') return out;
  const std::string body = input.substr(1);
  if (body == "date" || body == "rq" || body == "today") {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    out.push_back(buffer);
    std::snprintf(buffer, sizeof(buffer), "%04d/%02d/%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    out.push_back(buffer);
    std::snprintf(buffer, sizeof(buffer), "%d年%d月%d日", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    out.push_back(buffer);
    return out;
  }
  if (body == "emoji") {
    out = {"😄", "😂", "", "😊", "😍", "🤔", "", "", "💪", "🎉", "❤", "🔥", "✨", "🌟", "", "👌"};
    return out;
  }
  if (body == "fh" || body == "symbol") {
    out = {"°", "℃", "±", "×", "÷", "≈", "≠", "≤", "≥", "∞", "√", "π", "①", "②", "③", "★"};
    return out;
  }
  bool allDigits = !body.empty();
  for (char c : body) {
    if (c < '0' || c > '9') allDigits = false;
  }
  if (allDigits) {
    out.push_back(ToChineseNumerals(body, false));
    out.push_back(ToChineseNumerals(body, true));
    out.push_back(body);
    return out;
  }
  double value = 0;
  if (EvaluateExpression(body, value)) {
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    out.push_back(buffer);
    return out;
  }
  return out;
}

}  // namespace text_utils
}  // namespace jianhuan