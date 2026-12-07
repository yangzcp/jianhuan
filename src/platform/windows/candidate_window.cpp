#define NOMINMAX
#include "candidate_window.h"

#include <gdiplus.h>
#include <algorithm>
#include <filesystem>
#include "jianhuan/settings.h"

namespace {
constexpr wchar_t kClassName[] = L"JianhuanCandidateWindow";
constexpr int kPaddingX = 8;
constexpr int kItemHeight = 36;
constexpr int kItemPadding = 6;
constexpr int kNumGap = 2;
constexpr int kSpacing = 2;
constexpr float kRadius = 10.0f;
bool HasEmoji(const std::wstring& text) {
  for (wchar_t ch : text) {
    if (ch >= 0xD800 && ch <= 0xDFFF) return true;
    if (ch >= 0x2600 && ch <= 0x27BF) return true;
    if (ch >= 0xFE00 && ch <= 0xFE0F) return true;
  }
  return false;
}
std::wstring ToWide(const std::string& text) {
  if (text.empty()) return {};
  const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring result(length, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), length);
  return result;
}
void AddRoundedRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius) {
  const float d = radius * 2;
  path.AddArc(rect.X, rect.Y, d, d, 180, 90);
  path.AddArc(rect.GetRight() - d, rect.Y, d, d, 270, 90);
  path.AddArc(rect.GetRight() - d, rect.GetBottom() - d, d, d, 0, 90);
  path.AddArc(rect.X, rect.GetBottom() - d, d, d, 90, 90);
  path.CloseFigure();
}
struct ThemePalette {
  Gdiplus::Color background;
  Gdiplus::Color border;
  Gdiplus::Color text;
  Gdiplus::Color highlightBackground;
  Gdiplus::Color highlightText;
};

ThemePalette GetPalette(int theme) {
  if (theme == 1) {
    return {Gdiplus::Color(30, 30, 30), Gdiplus::Color(90, 90, 120), Gdiplus::Color(120, 220, 140),
            Gdiplus::Color(70, 70, 110), Gdiplus::Color(180, 180, 255)};
  }
  if (theme == 2) {
    return {Gdiplus::Color(240, 248, 255), Gdiplus::Color(60, 120, 220), Gdiplus::Color(20, 80, 180),
            Gdiplus::Color(200, 225, 255), Gdiplus::Color(10, 60, 160)};
  }
  return {Gdiplus::Color(255, 255, 255), Gdiplus::Color(140, 140, 240), Gdiplus::Color(45, 160, 60),
          Gdiplus::Color(205, 205, 250), Gdiplus::Color(105, 105, 215)};
}

std::string UserDir() {
  wchar_t appdata[MAX_PATH] = {};
  GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  return (std::filesystem::path(appdata) / "Jianhuan").string();
}
}  // namespace

CandidateWindow::~CandidateWindow() {
  Hide();
  if (hwnd_) DestroyWindow(hwnd_);
  delete font_;
  delete emoji_font_;
  if (gdiplus_ready_) Gdiplus::GdiplusShutdown(gdiplus_token_);
}

void CandidateWindow::EnsureWindow() {
  if (hwnd_) return;
  WNDCLASSW wc = {};
  wc.lpfnWndProc = CandidateWindow::WndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = kClassName;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                          kClassName, L"", WS_POPUP, 0, 0, 1, 1,
                          nullptr, nullptr, wc.hInstance, this);
}

void CandidateWindow::RebuildFonts(int size) {
  delete font_;
  delete emoji_font_;
  font_ = new Gdiplus::Font(L"Microsoft YaHei UI", static_cast<float>(size),
                            Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  emoji_font_ = new Gdiplus::Font(L"Segoe UI Emoji", static_cast<float>(size),
                                  Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  const auto read_metrics = [](Gdiplus::Font* f, FontMetrics& m) {
    Gdiplus::FontFamily family;
    f->GetFamily(&family);
    m.em = static_cast<float>(family.GetEmHeight(Gdiplus::FontStyleRegular));
    m.ascent = static_cast<float>(family.GetCellAscent(Gdiplus::FontStyleRegular));
    m.descent = static_cast<float>(family.GetCellDescent(Gdiplus::FontStyleRegular));
    m.size = f->GetSize();
  };
  read_metrics(font_, font_m_);
  read_metrics(emoji_font_, emoji_m_);
  font_size_ = size;
}

bool CandidateWindow::EnsureGdiplus() {
  if (gdiplus_ready_) return true;
  Gdiplus::GdiplusStartupInput input;
  gdiplus_ready_ = Gdiplus::GdiplusStartup(&gdiplus_token_, &input, nullptr) == Gdiplus::Ok;
  if (!gdiplus_ready_) return false;
  RebuildFonts(font_size_);
  return true;
}

void CandidateWindow::Show(int x, int y, const std::vector<std::string>& items, int highlighted) {
  EnsureWindow();
  if (!EnsureGdiplus()) return;
  jianhuan::Settings settings;
  {
    static std::filesystem::file_time_type last_mtime{};
    static bool cached_valid = false;
    static jianhuan::Settings cached{};
    const auto ini = std::filesystem::path(UserDir()) / "jianhuan.ini";
    std::error_code ec;
    const auto mt = std::filesystem::last_write_time(ini, ec);
    if (!cached_valid || (!ec && mt != last_mtime)) {
      jianhuan::load_settings(UserDir(), cached);
      last_mtime = mt;
      cached_valid = true;
    }
    settings = cached;
  }
  const int size = settings.font_size >= 12 && settings.font_size <= 40 ? settings.font_size : 22;
  if (size != font_size_) RebuildFonts(size);
  vertical_ = settings.vertical;
  theme_ = settings.theme;
  items_.clear();
  for (const auto& item : items) items_.push_back(ToWide(item));
  highlighted_ = highlighted;
  Render(x, y);
}

void CandidateWindow::Hide() {
  if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

CandidateWindow::ItemLayout CandidateWindow::MeasureItems() {
  ItemLayout layout;
  HDC screen = GetDC(nullptr);
  Gdiplus::Graphics measure(screen);
  measure.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
  const std::size_t count = items_.size();
  layout.emoji.resize(count);
  layout.widths.resize(count);
  layout.numWidths.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    layout.emoji[i] = HasEmoji(items_[i]);
    const std::wstring num = std::to_wstring(i + 1);
    Gdiplus::RectF numBounds;
    measure.MeasureString(num.c_str(), static_cast<INT>(num.size()), font_, Gdiplus::PointF(0, 0), &numBounds);
    Gdiplus::RectF wordBounds;
    measure.MeasureString(items_[i].c_str(), static_cast<INT>(items_[i].size()),
                          layout.emoji[i] ? emoji_font_ : font_, Gdiplus::PointF(0, 0), &wordBounds);
    layout.widths[i] = numBounds.Width + kNumGap + wordBounds.Width + kItemPadding * 2;
    layout.numWidths[i] = numBounds.Width;
    layout.itemsWidth += layout.widths[i] + kSpacing;
    layout.maxWidth = std::max(layout.maxWidth, layout.widths[i]);
  }
  ReleaseDC(nullptr, screen);
  return layout;
}

void CandidateWindow::DrawBackground(Gdiplus::Graphics& graphics, int width, int height) {
  graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
  graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
  const ThemePalette palette = GetPalette(theme_);
  Gdiplus::SolidBrush white(palette.background);
  Gdiplus::Pen border(palette.border, 2.0f);
  Gdiplus::GraphicsPath background;
  AddRoundedRect(background, Gdiplus::RectF(1.0f, 1.0f, width - 2.0f, height - 2.0f), kRadius);
  graphics.FillPath(&white, &background);
  graphics.DrawPath(&border, &background);
}

void CandidateWindow::DrawItems(Gdiplus::Graphics& graphics, const ItemLayout& layout) {
  float cursorX = kPaddingX;
  float cursorY = 6;
  for (std::size_t i = 0; i < items_.size(); ++i) {
    const float rowWidth = vertical_ ? layout.maxWidth : layout.widths[i];
    const Gdiplus::RectF itemRect(cursorX, cursorY, rowWidth, static_cast<float>(kItemHeight));
    const ThemePalette palette = GetPalette(theme_);
    Gdiplus::SolidBrush textBrush(palette.text);
    if (static_cast<int>(i) == highlighted_) {
      Gdiplus::SolidBrush highlight(palette.highlightBackground);
      Gdiplus::GraphicsPath pill;
      AddRoundedRect(pill, itemRect, 8.0f);
      graphics.FillPath(&highlight, &pill);
      textBrush.SetColor(palette.highlightText);
    }
    const float centerY = cursorY + kItemHeight / 2.0f;
    const float textX = itemRect.X + kItemPadding;
    const std::wstring num = std::to_wstring(i + 1);
    graphics.DrawString(num.c_str(), static_cast<INT>(num.size()), font_,
                        Gdiplus::PointF(textX, font_m_.MidlineY(centerY)), &textBrush);
    Gdiplus::Font* wordFont = layout.emoji[i] ? emoji_font_ : font_;
    const FontMetrics& metrics = layout.emoji[i] ? emoji_m_ : font_m_;
    const float wordY = metrics.MidlineY(centerY) + (layout.emoji[i] ? -2.0f : 0.0f);
    graphics.DrawString(items_[i].c_str(), static_cast<INT>(items_[i].size()), wordFont,
                        Gdiplus::PointF(textX + layout.numWidths[i] + kNumGap, wordY), &textBrush);
    if (vertical_) {
      cursorY += kItemHeight;
    } else {
      cursorX += layout.widths[i] + kSpacing;
    }
  }
}

void CandidateWindow::Render(int x, int y) {
  const ItemLayout layout = MeasureItems();
  const int width = vertical_ ? static_cast<int>(layout.maxWidth) + kPaddingX * 2
                              : static_cast<int>(std::max(layout.itemsWidth, 40.0f)) + kPaddingX * 2;
  const int height = vertical_ ? static_cast<int>(items_.size()) * kItemHeight + 12 : kItemHeight + 12;
  x = std::max(0, std::min(x, GetSystemMetrics(SM_CXSCREEN) - width));
  y = std::max(0, std::min(y, GetSystemMetrics(SM_CYSCREEN) - height));
  HDC screen = GetDC(nullptr);
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC memory = CreateCompatibleDC(screen);
  HBITMAP bitmap = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(memory, bitmap);
  Gdiplus::Graphics graphics(memory);
  DrawBackground(graphics, width, height);
  DrawItems(graphics, layout);
  POINT position = {x, y};
  SIZE size = {width, height};
  POINT source = {0, 0};
  BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  UpdateLayeredWindow(hwnd_, screen, &position, &size, memory, &source, 0, &blend, ULW_ALPHA);
  SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  SelectObject(memory, old);
  DeleteObject(bitmap);
  DeleteDC(memory);
  ReleaseDC(nullptr, screen);
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  return DefWindowProcW(hwnd, message, wparam, lparam);
}