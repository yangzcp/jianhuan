#include <windows.h>
#include <opencc/SimpleConverter.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: build_traditional <opencc_data_dir> <out_file> <dict...>\n";
    return 1;
  }
  _putenv_s("OPENCC_DEFAULT_DATA", argv[1]);
  opencc::SimpleConverter converter("t2s");
  std::set<std::string> chars;
  for (int i = 3; i < argc; i++) {
    std::ifstream file(argv[i]);
    std::string line;
    bool inBody = false;
    while (std::getline(file, line)) {
      if (line == "...") { inBody = true; continue; }
      if (!inBody) continue;
      const auto tab = line.find('\t');
      if (tab == std::string::npos) continue;
      const std::string text = line.substr(0, tab);
      if (text.size() == 3 || text.size() == 4) chars.insert(text);
    }
  }
  std::ofstream out(argv[2]);
  int count = 0;
  for (const auto& c : chars) {
    const std::string simplified = converter.Convert(c);
    if (simplified != c) {
      out << c << "\n";
      count++;
    }
  }
  std::cout << "traditional chars " << count << "\n";
  return 0;
}