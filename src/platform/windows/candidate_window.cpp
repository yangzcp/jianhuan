#define NOMINMAX
#include "candidate_window.h"

#include <gdiplus.h>
#include <windowsx.h>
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
constexpr int kFooterHeight = 24;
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
  delete comment_font_;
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
  delete comment_font_;
  font_ = new Gdiplus::Font(font_family_.c_str(), static_cast<float>(size),
                            Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  emoji_font_ = new Gdiplus::Font(L"Segoe UI Emoji", static_cast<float>(size),
                                  Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  comment_font_ = new Gdiplus::Font(font_family_.c_str(), static_cast<float>(size) * 0.7f,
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
  read_metrics(comment_font_, comment_m_);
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

void CandidateWindow::Show(int x, int y, const std::vector<std::string>& items, int highlighted,
                           int page_no, bool is_last_page, const std::vector<std::string>& comments) {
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
  const std::wstring family = ToWide(settings.font_family);
  if (size != font_size_ || family != font_family_) {
    font_family_ = family;
    RebuildFonts(size);
  }
  vertical_ = settings.vertical;
  theme_ = settings.theme;
  page_no_ = page_no;
  is_last_page_ = is_last_page;
  show_comment_ = settings.show_comment;
  items_.clear();
  for (const auto& item : items) items_.push_back(ToWide(item));
  comments_.clear();
  for (const auto& comment : comments) comments_.push_back(ToWide(comment));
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
  layout.wordWidths.resize(count);
  layout.commentWidths.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    layout.emoji[i] = HasEmoji(items_[i]);
    const std::wstring num = std::to_wstring(i + 1);
    Gdiplus::RectF numBounds;
    measure.MeasureString(num.c_str(), static_cast<INT>(num.size()), font_, Gdiplus::PointF(0, 0), &numBounds);
    Gdiplus::RectF wordBounds;
    measure.MeasureString(items_[i].c_str(), static_cast<INT>(items_[i].size()),
                          layout.emoji[i] ? emoji_font_ : font_, Gdiplus::PointF(0, 0), &wordBounds);
    layout.wordWidths[i] = wordBounds.Width;
    layout.commentWidths[i] = 0;
    if (show_comment_ && i < comments_.size() && !comments_[i].empty()) {
      Gdiplus::RectF commentBounds;
      measure.MeasureString(comments_[i].c_str(), static_cast<INT>(comments_[i].size()),
                            comment_font_, Gdiplus::PointF(0, 0), &commentBounds);
      layout.commentWidths[i] = commentBounds.Width;
    }
    layout.widths[i] = numBounds.Width + kNumGap + wordBounds.Width +
                       (layout.commentWidths[i] > 0 ? kNumGap + layout.commentWidths[i] : 0) +
                       kItemPadding * 2;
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
  const ThemePalette palette = GetPalette(theme_);
  float cursorX = kPaddingX;
  float cursorY = 6;
  for (std::size_t i = 0; i < items_.size(); ++i) {
    const float rowWidth = vertical_ ? layout.maxWidth : layout.widths[i];
    const Gdiplus::RectF itemRect(cursorX, cursorY, rowWidth, static_cast<float>(kItemHeight));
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
    if (layout.commentWidths[i] > 0 && i < comments_.size()) {
      Gdiplus::SolidBrush commentBrush(Gdiplus::Color(150, palette.text.GetR(), palette.text.GetG(), palette.text.GetB()));
      const float commentX = textX + layout.numWidths[i] + kNumGap + layout.wordWidths[i] + kNumGap;
      graphics.DrawString(comments_[i].c_str(), static_cast<INT>(comments_[i].size()), comment_font_,
                          Gdiplus::PointF(commentX, comment_m_.MidlineY(centerY)), &commentBrush);
    }
    if (vertical_) {
      cursorY += kItemHeight;
    } else {
      cursorX += layout.widths[i] + kSpacing;
    }
  }
}

void CandidateWindow::DrawFooter(Gdiplus::Graphics& graphics, int width, int height) {
  const ThemePalette palette = GetPalette(theme_);
  Gdiplus::Font footerFont(font_family_.c_str(), font_size_ * 0.6f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  Gdiplus::SolidBrush brush(Gdiplus::Color(160, palette.text.GetR(), palette.text.GetG(), palette.text.GetB()));
  const std::wstring label = L"‹ " + std::to_wstring(page_no_ + 1) + L" ›";
  Gdiplus::RectF bounds;
  graphics.MeasureString(label.c_str(), static_cast<INT>(label.size()), &footerFont, Gdiplus::PointF(0, 0), &bounds);
  Gdiplus::FontFamily family;
  footerFont.GetFamily(&family);
  const float em = static_cast<float>(family.GetEmHeight(Gdiplus::FontStyleRegular));
  const float ascent = static_cast<float>(family.GetCellAscent(Gdiplus::FontStyleRegular));
  const float descent = static_cast<float>(family.GetCellDescent(Gdiplus::FontStyleRegular));
  const float centerY = height - kFooterHeight / 2.0f;
  const float textY = centerY - (ascent + descent) * footerFont.GetSize() / em / 2.0f;
  graphics.DrawString(label.c_str(), static_cast<INT>(label.size()), &footerFont,
                      Gdiplus::PointF((width - bounds.Width) / 2.0f, textY), &brush);
}

void CandidateWindow::Render(int x, int y) {
  if (items_ != measured_items_ || font_size_ != measured_font_size_ ||
      font_family_ != measured_font_family_ || show_comment_ != measured_show_comment_ ||
      comments_ != measured_comments_) {
    layout_ = MeasureItems();
    measured_items_ = items_;
    measured_font_size_ = font_size_;
    measured_font_family_ = font_family_;
    measured_show_comment_ = show_comment_;
    measured_comments_ = comments_;
  }
  const ItemLayout& layout = layout_;
  const int width = vertical_ ? static_cast<int>(layout.maxWidth) + kPaddingX * 2
                              : static_cast<int>(std::max(layout.itemsWidth, 40.0f)) + kPaddingX * 2;
  const bool showFooter = page_no_ > 0 || !is_last_page_;
  const int baseHeight = vertical_ ? static_cast<int>(items_.size()) * kItemHeight + 12 : kItemHeight + 12;
  const int height = baseHeight + (showFooter ? kFooterHeight : 0);
  POINT anchor = {x, y};
  HMONITOR monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info = {};
  info.cbSize = sizeof(info);
  GetMonitorInfoW(monitor, &info);
  x = std::max(static_cast<int>(info.rcWork.left), std::min(x, static_cast<int>(info.rcWork.right) - width));
  y = std::max(static_cast<int>(info.rcWork.top), std::min(y, static_cast<int>(info.rcWork.bottom) - height));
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
  if (showFooter) DrawFooter(graphics, width, height);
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

void CandidateWindow::SetClickHandler(std::function<void(int)> handler) {
  click_handler_ = std::move(handler);
}

void CandidateWindow::SetWheelHandler(std::function<void(bool)> handler) {
  wheel_handler_ = std::move(handler);
}

int CandidateWindow::HitTest(int px, int py) const {
  if (layout_.widths.size() != items_.size()) return -1;
  float cursorX = kPaddingX;
  float cursorY = 6;
  for (std::size_t i = 0; i < items_.size(); ++i) {
    const float rowWidth = vertical_ ? layout_.maxWidth : layout_.widths[i];
    if (px >= cursorX && px < cursorX + rowWidth && py >= cursorY && py < cursorY + kItemHeight) {
      return static_cast<int>(i);
    }
    if (vertical_) cursorY += kItemHeight;
    else cursorX += layout_.widths[i] + kSpacing;
  }
  return -1;
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) {
    const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }
  auto* self = reinterpret_cast<CandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
  if (message == WM_LBUTTONDOWN) {
    const int index = self->HitTest(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
    if (index >= 0 && self->click_handler_) self->click_handler_(index);
    return 0;
  }
  if (message == WM_MOUSEWHEEL) {
    if (self->wheel_handler_) self->wheel_handler_(GET_WHEEL_DELTA_WPARAM(wparam) < 0);
    return 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}