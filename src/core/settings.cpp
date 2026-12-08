#include "jianhuan/settings.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace jianhuan {
namespace {
bool parse_bool(const std::string& value) {
  return value == "true" || value == "1";
}
}  // namespace
bool load_settings(const std::string& user_data_dir, Settings& settings) {
  settings = Settings{};
  const auto path = std::filesystem::path(user_data_dir) / "jianhuan.ini";
  std::ifstream file(path);
  if (!file.is_open()) {
    return false;
  }
  std::string line;
  while (std::getline(file, line)) {
    const auto separator = line.find('=');
    if (separator == std::string::npos) {
      continue;
    }
    const std::string key = line.substr(0, separator);
    const std::string value = line.substr(separator + 1);
    if (key == "schema_id") {
      settings.schema_id = value;
    } else if (key == "ascii_mode") {
      settings.ascii_mode = parse_bool(value);
    } else if (key == "full_shape") {
      settings.full_shape = parse_bool(value);
    } else if (key == "ascii_punct") {
      settings.ascii_punct = parse_bool(value);
    } else if (key == "page_size") {
      settings.page_size = std::stoi(value);
    } else if (key == "font_size") {
      settings.font_size = std::stoi(value);
    } else if (key == "font_family") {
      if (!value.empty()) settings.font_family = value;
    } else if (key == "show_comment") {
      settings.show_comment = parse_bool(value);
    } else if (key == "vertical") {
      settings.vertical = parse_bool(value);
    } else if (key == "fuzzy") {
      settings.fuzzy = parse_bool(value);
    } else if (key == "theme") {
      settings.theme = std::stoi(value);
    } else if (key == "fuzzy_zh") {
      settings.fuzzy_zh = parse_bool(value);
    } else if (key == "fuzzy_ch") {
      settings.fuzzy_ch = parse_bool(value);
    } else if (key == "fuzzy_sh") {
      settings.fuzzy_sh = parse_bool(value);
    } else if (key == "fuzzy_nl") {
      settings.fuzzy_nl = parse_bool(value);
    } else if (key == "fuzzy_eng") {
      settings.fuzzy_eng = parse_bool(value);
    } else if (key == "fuzzy_ing") {
      settings.fuzzy_ing = parse_bool(value);
    } else if (key == "fuzzy_ang") {
      settings.fuzzy_ang = parse_bool(value);
    } else if (key == "output_traditional") {
      settings.output_traditional = parse_bool(value);
    } else if (key.rfind("app_", 0) == 0) {
      settings.app_ascii[key.substr(4)] = parse_bool(value);
    }
  }
  return true;
}
bool save_settings(const std::string& user_data_dir, const Settings& settings) {
  std::error_code ec;
  std::filesystem::create_directories(user_data_dir, ec);
  const auto path = std::filesystem::path(user_data_dir) / "jianhuan.ini";
  std::ofstream file(path, std::ios::trunc);
  if (!file.is_open()) {
    return false;
  }
  file << "schema_id=" << settings.schema_id << "\n";
  file << "ascii_mode=" << (settings.ascii_mode ? "true" : "false") << "\n";
  file << "full_shape=" << (settings.full_shape ? "true" : "false") << "\n";
  file << "ascii_punct=" << (settings.ascii_punct ? "true" : "false") << "\n";
  file << "page_size=" << settings.page_size << "\n";
  file << "font_size=" << settings.font_size << "\n";
  file << "font_family=" << settings.font_family << "\n";
  file << "show_comment=" << (settings.show_comment ? "true" : "false") << "\n";
  file << "vertical=" << (settings.vertical ? "true" : "false") << "\n";
  file << "fuzzy=" << (settings.fuzzy ? "true" : "false") << "\n";
  file << "theme=" << settings.theme << "\n";
  file << "fuzzy_zh=" << (settings.fuzzy_zh ? "true" : "false") << "\n";
  file << "fuzzy_ch=" << (settings.fuzzy_ch ? "true" : "false") << "\n";
  file << "fuzzy_sh=" << (settings.fuzzy_sh ? "true" : "false") << "\n";
  file << "fuzzy_nl=" << (settings.fuzzy_nl ? "true" : "false") << "\n";
  file << "fuzzy_eng=" << (settings.fuzzy_eng ? "true" : "false") << "\n";
  file << "fuzzy_ing=" << (settings.fuzzy_ing ? "true" : "false") << "\n";
  file << "fuzzy_ang=" << (settings.fuzzy_ang ? "true" : "false") << "\n";
  file << "output_traditional=" << (settings.output_traditional ? "true" : "false") << "\n";
  for (const auto& [exe, ascii] : settings.app_ascii) {
    file << "app_" << exe << "=" << (ascii ? "true" : "false") << "\n";
  }
  return true;
}
}  // namespace jianhuan