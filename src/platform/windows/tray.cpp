#include <windows.h>
#include <shellapi.h>

#include <filesystem>
#include <string>
#include <vector>
#include "jianhuan/settings.h"

namespace {
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr wchar_t kClassName[] = L"JianhuanTrayWindow";
constexpr UINT kCmdSettings = 1;
constexpr UINT kCmdPinyin = 2;
constexpr UINT kCmdDouble = 3;
constexpr UINT kCmdPunct = 4;
constexpr UINT kCmdFull = 5;
constexpr UINT kCmdAbout = 6;
constexpr UINT kCmdExit = 7;
constexpr UINT kCmdAscii = 8;
constexpr UINT kClipBase = 200;
std::vector<std::wstring> g_clipboard;
std::string UserDir() {
  wchar_t appdata[MAX_PATH] = {};
  GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  return (std::filesystem::path(appdata) / "Jianhuan").string();
}
std::wstring ExeDir() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path().wstring();
}
void OpenSettings() {
  const auto exe = std::filesystem::path(ExeDir()) / "jianhuan_settings.exe";
  ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
void ShowMenu(HWND hwnd) {
  jianhuan::Settings settings;
  jianhuan::load_settings(UserDir(), settings);
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kCmdSettings, L"个性化设置…");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING | (settings.schema_id == "jianhuan_pinyin" ? MF_CHECKED : 0), kCmdPinyin, L"全拼");
  AppendMenuW(menu, MF_STRING | (settings.schema_id == "jianhuan_double_pinyin" ? MF_CHECKED : 0), kCmdDouble, L"双拼");
  AppendMenuW(menu, MF_STRING | (settings.ascii_punct ? MF_CHECKED : 0), kCmdPunct, L"英文标点");
  AppendMenuW(menu, MF_STRING | (settings.full_shape ? MF_CHECKED : 0), kCmdFull, L"全角");
  AppendMenuW(menu, MF_STRING | (settings.ascii_mode ? MF_CHECKED : 0), kCmdAscii, L"英文模式");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  if (!g_clipboard.empty()) {
    HMENU clip = CreatePopupMenu();
    for (std::size_t i = 0; i < g_clipboard.size(); i++) {
      std::wstring label = g_clipboard[i];
      if (label.size() > 24) label = label.substr(0, 24) + L"…";
      AppendMenuW(clip, MF_STRING, kClipBase + static_cast<UINT>(i), label.c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(clip), L"剪贴板历史");
  }
  AppendMenuW(menu, MF_STRING, kCmdAbout, L"关于简焕");
  AppendMenuW(menu, MF_STRING, kCmdExit, L"退出托盘");
  POINT pt = {};
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd);
  const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
  DestroyMenu(menu);
  if (cmd == 0) return;
  if (cmd >= kClipBase && cmd < kClipBase + g_clipboard.size()) {
    const std::wstring& entry = g_clipboard[cmd - kClipBase];
    if (OpenClipboard(hwnd)) {
      EmptyClipboard();
      HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (entry.size() + 1) * sizeof(wchar_t));
      if (mem) {
        wchar_t* dest = static_cast<wchar_t*>(GlobalLock(mem));
        wcscpy_s(dest, entry.size() + 1, entry.c_str());
        GlobalUnlock(mem);
        SetClipboardData(CF_UNICODETEXT, mem);
      }
      CloseClipboard();
    }
    return;
  }
  if (cmd == kCmdSettings) {
    OpenSettings();
    return;
  }
  if (cmd == kCmdAbout) {
    MessageBoxW(hwnd, L"简焕输入法\n本地离线 · 可闭源商用", L"关于简焕", MB_OK | MB_ICONINFORMATION);
    return;
  }
  if (cmd == kCmdExit) {
    DestroyWindow(hwnd);
    return;
  }
  if (cmd == kCmdPinyin) settings.schema_id = "jianhuan_pinyin";
  if (cmd == kCmdDouble) settings.schema_id = "jianhuan_double_pinyin";
  if (cmd == kCmdPunct) settings.ascii_punct = !settings.ascii_punct;
  if (cmd == kCmdFull) settings.full_shape = !settings.full_shape;
  if (cmd == kCmdAscii) settings.ascii_mode = !settings.ascii_mode;
  jianhuan::save_settings(UserDir(), settings);
}
HHOOK g_hook = nullptr;
UINT g_toggle_msg = 0;
bool g_shift_down = false;
bool g_shift_tap = false;
LRESULT CALLBACK KeyboardHook(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HC_ACTION) {
    const auto* k = reinterpret_cast<KBDLLHOOKSTRUCT*>(lparam);
    const bool down = !(k->flags & LLKHF_UP);
    const bool shift = (k->vkCode == VK_SHIFT || k->vkCode == VK_LSHIFT || k->vkCode == VK_RSHIFT);
    if (down) {
      if (shift) {
        g_shift_down = true;
        g_shift_tap = true;
      } else if (g_shift_down) {
        g_shift_tap = false;
      }
    } else if (shift) {
      // Lone Shift tap: notify the foreground app's TSF instance to toggle.
      if (g_shift_tap && g_toggle_msg) {
        PostMessageW(HWND_BROADCAST, g_toggle_msg, 0, 0);
      }
      g_shift_down = false;
      g_shift_tap = false;
    }
  }
  return CallNextHookEx(g_hook, code, wparam, lparam);
}
void RefreshTip(HWND hwnd) {
  jianhuan::Settings settings;
  jianhuan::load_settings(UserDir(), settings);
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd;
  nid.uID = 1;
  nid.uFlags = NIF_TIP;
  wcscpy_s(nid.szTip, settings.ascii_mode ? L"简焕英" : L"简焕中");
  Shell_NotifyIconW(NIM_MODIFY, &nid);
}
LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_CLIPBOARDUPDATE) {
    if (OpenClipboard(hwnd)) {
      HANDLE data = GetClipboardData(CF_UNICODETEXT);
      if (data) {
        const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(data));
        if (text && *text) {
          std::wstring entry(text);
          if (entry.size() > 200) entry.resize(200);
          if (g_clipboard.empty() || g_clipboard.front() != entry) {
            g_clipboard.insert(g_clipboard.begin(), entry);
            if (g_clipboard.size() > 8) g_clipboard.resize(8);
          }
        }
        GlobalUnlock(data);
      }
      CloseClipboard();
    }
    return 0;
  }
  if (message == WM_TIMER) {
    RefreshTip(hwnd);
    return 0;
  }
  if (message == kTrayMessage) {
    if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) {
      ShowMenu(hwnd);
      return 0;
    }
    if (lparam == WM_LBUTTONUP) {
      OpenSettings();
      return 0;
    }
  }
  if (message == WM_DESTROY) {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    if (g_hook) {
      UnhookWindowsHookEx(g_hook);
      g_hook = nullptr;
    }
    RemoveClipboardFormatListener(hwnd);
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}
}  // namespace

int wmain() {
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"JianhuanTraySingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    return 0;
  }
  WNDCLASSW wc = {};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = kClassName;
  wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
  RegisterClassW(&wc);
  HWND hwnd = CreateWindowExW(0, kClassName, L"JianhuanTray", WS_OVERLAPPED, 0, 0, 0, 0,
                              nullptr, nullptr, wc.hInstance, nullptr);
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd;
  nid.uID = 1;
  nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  nid.uCallbackMessage = kTrayMessage;
  nid.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
  wcscpy_s(nid.szTip, L"简焕输入法");
  Shell_NotifyIconW(NIM_ADD, &nid);
  RefreshTip(hwnd);
  SetTimer(hwnd, 1, 1000, nullptr);
  AddClipboardFormatListener(hwnd);
  g_toggle_msg = RegisterWindowMessageW(L"JianhuanToggleAscii");
  g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHook, GetModuleHandleW(nullptr), 0);
  MSG msg = {};
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  ReleaseMutex(mutex);
  CloseHandle(mutex);
  return 0;
}