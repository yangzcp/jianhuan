#include <windows.h>
#include <commctrl.h>
#include <filesystem>
#include <string>
#include "jianhuan/settings.h"

namespace {
constexpr int kIdSchema = 101;
constexpr int kIdPageSize = 102;
constexpr int kIdPunct = 103;
constexpr int kIdFull = 104;
constexpr int kIdSave = 105;
constexpr int kIdCancel = 106;
constexpr int kIdFontSize = 107;
constexpr int kIdVertical = 108;
constexpr int kIdFuzzy = 109;
constexpr int kIdTheme = 110;
constexpr int kIdFuzzyZh = 111;
constexpr int kIdFuzzyCh = 112;
constexpr int kIdFuzzySh = 113;
constexpr int kIdFuzzyNl = 114;
constexpr int kIdFuzzyEng = 115;
constexpr int kIdFuzzyIng = 116;
constexpr int kIdFuzzyAng = 117;
constexpr int kIdTrad = 118;
constexpr int kIdFontFamily = 119;
constexpr int kIdComment = 120;
const char* kSchemaIds[] = {"jianhuan_pinyin",      "jianhuan_double_pinyin", "jianhuan_double_xiaohe",
                            "jianhuan_double_ziranma", "jianhuan_double_jiajia"};
const wchar_t* kSchemaNames[] = {L"全拼",          L"双拼（微软）",   L"双拼（小鹤）",
                                 L"双拼（自然码）", L"双拼（拼音加加）"};
constexpr int kSchemaCount = 5;
HWND g_schema = nullptr;
HWND g_page = nullptr;
HWND g_punct = nullptr;
HWND g_full = nullptr;
HWND g_font = nullptr;
HWND g_vertical = nullptr;
HWND g_fuzzy = nullptr;
HWND g_theme = nullptr;
HWND g_fzh = nullptr;
HWND g_fch = nullptr;
HWND g_fsh = nullptr;
HWND g_fnl = nullptr;
HWND g_feng = nullptr;
HWND g_fing = nullptr;
HWND g_fang = nullptr;
HWND g_trad = nullptr;
HWND g_fontfamily = nullptr;
HWND g_comment = nullptr;
std::string UserDir() {
  wchar_t appdata[MAX_PATH] = {};
  GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  return (std::filesystem::path(appdata) / "Jianhuan").string();
}
void LoadControls() {
  jianhuan::Settings settings;
  jianhuan::load_settings(UserDir(), settings);
  int schemaIndex = 0;
  for (int i = 0; i < kSchemaCount; i++) {
    if (settings.schema_id == kSchemaIds[i]) { schemaIndex = i; break; }
  }
  SendMessageW(g_schema, CB_SETCURSEL, schemaIndex, 0);
  SetWindowTextW(g_page, std::to_wstring(settings.page_size).c_str());
  SendMessageW(g_punct, BM_SETCHECK, settings.ascii_punct ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_full, BM_SETCHECK, settings.full_shape ? BST_CHECKED : BST_UNCHECKED, 0);
  SetWindowTextW(g_font, std::to_wstring(settings.font_size).c_str());
  SendMessageW(g_vertical, BM_SETCHECK, settings.vertical ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_fuzzy, BM_SETCHECK, settings.fuzzy ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_theme, CB_SETCURSEL, settings.theme >= 0 && settings.theme <= 2 ? settings.theme : 0, 0);
  SendMessageW(g_fzh, BM_SETCHECK, settings.fuzzy_zh ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_fch, BM_SETCHECK, settings.fuzzy_ch ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_fsh, BM_SETCHECK, settings.fuzzy_sh ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_fnl, BM_SETCHECK, settings.fuzzy_nl ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_feng, BM_SETCHECK, settings.fuzzy_eng ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_fing, BM_SETCHECK, settings.fuzzy_ing ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_fang, BM_SETCHECK, settings.fuzzy_ang ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_trad, BM_SETCHECK, settings.output_traditional ? BST_CHECKED : BST_UNCHECKED, 0);
  SetWindowTextW(g_fontfamily, std::wstring(settings.font_family.begin(), settings.font_family.end()).c_str());
  SendMessageW(g_comment, BM_SETCHECK, settings.show_comment ? BST_CHECKED : BST_UNCHECKED, 0);
}
void SaveControls() {
  jianhuan::Settings settings;
  jianhuan::load_settings(UserDir(), settings);
  const int schemaSel = static_cast<int>(SendMessageW(g_schema, CB_GETCURSEL, 0, 0));
  settings.schema_id = kSchemaIds[schemaSel >= 0 && schemaSel < kSchemaCount ? schemaSel : 0];
  wchar_t buffer[16] = {};
  GetWindowTextW(g_page, buffer, 16);
  const int page = _wtoi(buffer);
  settings.page_size = page >= 1 && page <= 9 ? page : 5;
  settings.ascii_punct = SendMessageW(g_punct, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.full_shape = SendMessageW(g_full, BM_GETCHECK, 0, 0) == BST_CHECKED;
  GetWindowTextW(g_font, buffer, 16);
  const int fsz = _wtoi(buffer);
  settings.font_size = fsz >= 12 && fsz <= 40 ? fsz : 22;
  settings.vertical = SendMessageW(g_vertical, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy = SendMessageW(g_fuzzy, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.theme = static_cast<int>(SendMessageW(g_theme, CB_GETCURSEL, 0, 0));
  settings.fuzzy_zh = SendMessageW(g_fzh, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy_ch = SendMessageW(g_fch, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy_sh = SendMessageW(g_fsh, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy_nl = SendMessageW(g_fnl, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy_eng = SendMessageW(g_feng, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy_ing = SendMessageW(g_fing, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.fuzzy_ang = SendMessageW(g_fang, BM_GETCHECK, 0, 0) == BST_CHECKED;
  settings.output_traditional = SendMessageW(g_trad, BM_GETCHECK, 0, 0) == BST_CHECKED;
  wchar_t familyBuffer[64] = {};
  GetWindowTextW(g_fontfamily, familyBuffer, 64);
  if (familyBuffer[0]) {
    const int len = WideCharToMultiByte(CP_UTF8, 0, familyBuffer, -1, nullptr, 0, nullptr, nullptr);
    std::string family(len > 0 ? len : 0, '\0');
    if (len > 0) {
      WideCharToMultiByte(CP_UTF8, 0, familyBuffer, -1, family.data(), len, nullptr, nullptr);
      family.resize(len - 1);
    }
    settings.font_family = family;
  }
  settings.show_comment = SendMessageW(g_comment, BM_GETCHECK, 0, 0) == BST_CHECKED;
  jianhuan::save_settings(UserDir(), settings);
  PostMessageW(HWND_BROADCAST, RegisterWindowMessageW(L"JianhuanSettingsChanged"), 0, 0);
  MessageBoxW(nullptr, L"设置已保存，即时生效。", L"简焕设置", MB_OK | MB_ICONINFORMATION);
}
LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_COMMAND:
      if (LOWORD(wparam) == kIdSave) {
        SaveControls();
        return 0;
      }
      if (LOWORD(wparam) == kIdCancel) {
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}
}  // namespace

int wmain() {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  WNDCLASSW wc = {};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"JianhuanSettings";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  RegisterClassW(&wc);
  HWND hwnd = CreateWindowExW(0, L"JianhuanSettings", L"简焕输入法 设置",
                              WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                              0, 0, 420, 500, nullptr, nullptr, wc.hInstance, nullptr);
  HICON app_icon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
  SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(app_icon));
  SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(app_icon));
  HFONT font = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
  auto label = [&](const wchar_t* text, int x, int y, int w, int h) {
    HWND control = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, h,
                                   hwnd, nullptr, wc.hInstance, nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return control;
  };
  label(L"输入方案：", 20, 20, 90, 22);
  g_schema = CreateWindowExW(0, L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                             110, 18, 260, 120, hwnd, reinterpret_cast<HMENU>(kIdSchema), wc.hInstance, nullptr);
  for (int i = 0; i < kSchemaCount; i++) {
    SendMessageW(g_schema, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kSchemaNames[i]));
  }
  SendMessageW(g_schema, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  label(L"候选个数：", 20, 60, 90, 22);
  g_page = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | ES_NUMBER,
                           110, 58, 80, 24, hwnd, reinterpret_cast<HMENU>(kIdPageSize), wc.hInstance, nullptr);
  SendMessageW(g_page, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  g_punct = CreateWindowExW(0, L"BUTTON", L"中文输入时使用英文标点", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                            20, 100, 350, 24, hwnd, reinterpret_cast<HMENU>(kIdPunct), wc.hInstance, nullptr);
  SendMessageW(g_punct, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  g_full = CreateWindowExW(0, L"BUTTON", L"全角字符", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                           20, 132, 350, 24, hwnd, reinterpret_cast<HMENU>(kIdFull), wc.hInstance, nullptr);
  SendMessageW(g_full, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  label(L"候选字号：", 20, 168, 90, 22);
  g_font = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | ES_NUMBER,
                           110, 166, 80, 24, hwnd, reinterpret_cast<HMENU>(kIdFontSize), wc.hInstance, nullptr);
  SendMessageW(g_font, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  label(L"字体：", 200, 168, 50, 22);
  g_fontfamily = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE,
                                 250, 166, 150, 24, hwnd, reinterpret_cast<HMENU>(kIdFontFamily), wc.hInstance, nullptr);
  SendMessageW(g_fontfamily, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  g_vertical = CreateWindowExW(0, L"BUTTON", L"候选竖排", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                               20, 204, 160, 24, hwnd, reinterpret_cast<HMENU>(kIdVertical), wc.hInstance, nullptr);
  SendMessageW(g_vertical, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  g_fuzzy = CreateWindowExW(0, L"BUTTON", L"模糊音 (zh/z, n/l, en/eng...)", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                            20, 236, 350, 24, hwnd, reinterpret_cast<HMENU>(kIdFuzzy), wc.hInstance, nullptr);
  SendMessageW(g_fuzzy, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  label(L"候选主题：", 20, 268, 90, 22);
  g_theme = CreateWindowExW(0, L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                            110, 266, 260, 120, hwnd, reinterpret_cast<HMENU>(kIdTheme), wc.hInstance, nullptr);
  SendMessageW(g_theme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"默认（白底绿字紫框）"));
  SendMessageW(g_theme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"深色"));
  SendMessageW(g_theme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"蓝色"));
  SendMessageW(g_theme, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  g_fzh = CreateWindowExW(0, L"BUTTON", L"zh/z", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 20, 300, 70, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzyZh), wc.hInstance, nullptr);
  g_fch = CreateWindowExW(0, L"BUTTON", L"ch/c", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 95, 300, 70, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzyCh), wc.hInstance, nullptr);
  g_fsh = CreateWindowExW(0, L"BUTTON", L"sh/s", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 170, 300, 70, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzySh), wc.hInstance, nullptr);
  g_fnl = CreateWindowExW(0, L"BUTTON", L"n/l", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 245, 300, 70, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzyNl), wc.hInstance, nullptr);
  g_feng = CreateWindowExW(0, L"BUTTON", L"en/eng", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 20, 326, 90, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzyEng), wc.hInstance, nullptr);
  g_fing = CreateWindowExW(0, L"BUTTON", L"in/ing", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 115, 326, 90, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzyIng), wc.hInstance, nullptr);
  g_fang = CreateWindowExW(0, L"BUTTON", L"an/ang", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 210, 326, 90, 22, hwnd, reinterpret_cast<HMENU>(kIdFuzzyAng), wc.hInstance, nullptr);
  g_trad = CreateWindowExW(0, L"BUTTON", L"输出繁体字", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 20, 356, 160, 24, hwnd, reinterpret_cast<HMENU>(kIdTrad), wc.hInstance, nullptr);
  g_comment = CreateWindowExW(0, L"BUTTON", L"显示候选注释", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 200, 356, 180, 24, hwnd, reinterpret_cast<HMENU>(kIdComment), wc.hInstance, nullptr);
  for (HWND cb : {g_fzh, g_fch, g_fsh, g_fnl, g_feng, g_fing, g_fang, g_trad, g_comment}) SendMessageW(cb, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  HWND save = CreateWindowExW(0, L"BUTTON", L"保存", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                              200, 400, 80, 30, hwnd, reinterpret_cast<HMENU>(kIdSave), wc.hInstance, nullptr);
  SendMessageW(save, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  HWND cancel = CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                290, 400, 80, 30, hwnd, reinterpret_cast<HMENU>(kIdCancel), wc.hInstance, nullptr);
  SendMessageW(cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  LoadControls();
  RECT rect = {};
  GetWindowRect(hwnd, &rect);
  SetWindowPos(hwnd, nullptr,
               (GetSystemMetrics(SM_CXSCREEN) - (rect.right - rect.left)) / 2,
               (GetSystemMetrics(SM_CYSCREEN) - (rect.bottom - rect.top)) / 2,
               0, 0, SWP_NOSIZE | SWP_NOZORDER);
  ShowWindow(hwnd, SW_SHOW);
  UpdateWindow(hwnd);
  MSG msg = {};
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    if (!IsDialogMessageW(hwnd, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  DeleteObject(font);
  CoUninitialize();
  return 0;
}