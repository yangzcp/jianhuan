#pragma once

#include <map>
#include <string>

namespace jianhuan {

/** User preferences persisted to jianhuan.ini in the user data dir. */
struct Settings {
  std::string schema_id = "jianhuan_pinyin";
  bool ascii_mode = false;
  bool full_shape = false;
  bool ascii_punct = false;
  int page_size = 5;
  int font_size = 22;
  std::string font_family = "Microsoft YaHei UI";
  bool show_comment = false;
  bool vertical = false;
  bool fuzzy = true;
  int theme = 0;
  bool fuzzy_zh = true;
  bool fuzzy_ch = true;
  bool fuzzy_sh = true;
  bool fuzzy_nl = true;
  bool fuzzy_eng = true;
  bool fuzzy_ing = true;
  bool fuzzy_ang = true;
  bool output_traditional = false;
  std::map<std::string, bool> app_ascii;
};

bool load_settings(const std::string& user_data_dir, Settings& settings);
bool save_settings(const std::string& user_data_dir, const Settings& settings);

}  // namespace jianhuan