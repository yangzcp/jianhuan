#pragma once

#include <windows.h>
#include <gdiplus.h>

#include <functional>
#include <string>
#include <vector>

/** Layered GDI+ popup rendering the ranked candidate list (horizontal/vertical). */
class CandidateWindow {
 public:
  CandidateWindow() = default;
  CandidateWindow(const CandidateWindow&) = delete;
  CandidateWindow& operator=(const CandidateWindow&) = delete;
  ~CandidateWindow();
  void Show(int x, int y, const std::vector<std::string>& items, int highlighted,
            int page_no = 0, bool is_last_page = true,
            const std::vector<std::string>& comments = {});
  void Hide();
  void SetClickHandler(std::function<void(int)> handler);
  void SetWheelHandler(std::function<void(bool)> handler);

 private:
  static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  struct ItemLayout {
    std::vector<bool> emoji;
    std::vector<float> widths;
    std::vector<float> numWidths;
    std::vector<float> wordWidths;
    std::vector<float> commentWidths;
    float itemsWidth = 0;
    float maxWidth = 0;
  };
  void EnsureWindow();
  bool EnsureGdiplus();
  void RebuildFonts(int size);
  ItemLayout MeasureItems();
  int HitTest(int px, int py) const;
  void DrawBackground(Gdiplus::Graphics& graphics, int width, int height);
  void DrawItems(Gdiplus::Graphics& graphics, const ItemLayout& layout);
  void DrawFooter(Gdiplus::Graphics& graphics, int width, int height);
  void Render(int x, int y);

  struct FontMetrics {
    float ascent = 0;
    float descent = 0;
    float em = 0;
    float size = 0;
    float MidlineY(float center_y) const { return center_y - (ascent + descent) * size / em / 2.0f; }
  };

  HWND hwnd_ = nullptr;
  ULONG_PTR gdiplus_token_ = 0;
  bool gdiplus_ready_ = false;
  Gdiplus::Font* font_ = nullptr;
  Gdiplus::Font* emoji_font_ = nullptr;
  Gdiplus::Font* comment_font_ = nullptr;
  FontMetrics font_m_;
  FontMetrics emoji_m_;
  FontMetrics comment_m_;

  std::vector<std::wstring> items_;
  std::vector<std::wstring> comments_;
  int highlighted_ = 0;
  int font_size_ = 22;
  std::wstring font_family_ = L"Microsoft YaHei UI";
  bool show_comment_ = false;
  bool vertical_ = false;
  int theme_ = 0;
  int page_no_ = 0;
  bool is_last_page_ = true;
  std::vector<std::wstring> measured_items_;
  std::vector<std::wstring> measured_comments_;
  std::wstring measured_font_family_;
  bool measured_show_comment_ = false;
  int measured_font_size_ = -1;
  ItemLayout layout_;
  std::function<void(int)> click_handler_;
  std::function<void(bool)> wheel_handler_;
};