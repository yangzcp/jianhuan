#include <windows.h>
#include <opencc/SimpleConverter.hpp>

#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {
std::vector<std::string> SplitChars(const std::string& text) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < text.size();) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    const int width = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : 4;
    out.push_back(text.substr(i, width));
    i += width;
  }
  return out;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: build_s2t <opencc_data_dir> <out_file> <code_or_dict...>\n";
    return 1;
  }
  _putenv_s("OPENCC_DEFAULT_DATA", argv[1]);
  opencc::SimpleConverter converter("s2t");
  std::set<std::string> texts;
  for (int i = 3; i < argc; i++) {
    std::ifstream file(argv[i]);
    std::string line;
    while (std::getline(file, line)) {
      if (line == "...") continue;
      const auto tab = line.find('\t');
      if (tab == std::string::npos) continue;
      const std::string text = line.substr(0, tab);
      if (text.empty()) continue;
      texts.insert(text);
      for (const auto& ch : SplitChars(text)) texts.insert(ch);
    }
  }
  std::ofstream out(argv[2]);
  int count = 0;
  for (const auto& text : texts) {
    const std::string traditional = converter.Convert(text);
    if (traditional != text) {
      out << text << "\t" << traditional << "\n";
      count++;
    }
  }
  std::cout << "s2t entries " << count << "\n";
  return 0;
}