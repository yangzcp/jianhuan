#pragma once

#include <string>
#include <vector>

namespace jianhuan {
namespace engine_protocol {

/** Named pipe endpoint shared by the TSF client and the out-of-process engine server. */
constexpr wchar_t kPipeName[] = L"\\\\.\\pipe\\jianhuan_engine";

/** Sanitize a field so tab/newline delimiters survive the wire format. */
inline std::string EscapeField(const std::string& value) {
  std::string out = value;
  for (char& c : out) {
    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
  }
  return out;
}

inline std::vector<std::string> SplitFields(const std::string& line) {
  std::vector<std::string> out;
  std::string current;
  for (char c : line) {
    if (c == '\t') {
      out.push_back(current);
      current.clear();
    } else {
      current += c;
    }
  }
  out.push_back(current);
  return out;
}

inline std::string JoinFields(const std::vector<std::string>& fields) {
  std::string out;
  for (std::size_t i = 0; i < fields.size(); i++) {
    if (i) out += '\t';
    out += EscapeField(fields[i]);
  }
  return out;
}

}  // namespace engine_protocol
}  // namespace jianhuan