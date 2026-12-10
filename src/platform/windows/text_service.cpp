#include "text_service.h"

#include <objbase.h>
#include <inputscope.h>
#include <uiautomation.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include "edit_session.h"
#include "guids.h"
#include "jianhuan/key_policy.h"
#include "jianhuan/settings.h"
#include "langbar.h"

extern LONG g_dll_ref;
std::uint64_t g_current_session = 0;

namespace {
void TsfLog(const std::wstring& message) {
  wchar_t appdata[MAX_PATH] = {};
  GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  const auto dir = std::filesystem::path(appdata) / "Jianhuan";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  std::wofstream log(dir / "tsf.log", std::ios::app);
  if (log.is_open()) {
    log << GetTickCount64() << L" " << message << L"\n";
  }
}
}  // namespace

namespace {
std::wstring ToWide(const std::string& text) {
  if (text.empty()) return {};
  const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring result(length, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), length);
  return result;
}
std::string ToUtf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string result(length, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), length, nullptr, nullptr);
  return result;
}
bool IsPunctToggle(WPARAM wparam) {
  return wparam == VK_OEM_PERIOD && (GetKeyState(VK_CONTROL) & 0x8000);
}
std::string ForegroundExeName() {
  const HWND fg = GetForegroundWindow();
  if (!fg) return {};
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  if (!pid) return {};
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return {};
  wchar_t path[MAX_PATH] = {};
  DWORD size = MAX_PATH;
  std::string name;
  if (QueryFullProcessImageNameW(process, 0, path, &size)) {
    const std::wstring full(path);
    const auto pos = full.find_last_of(L"/");
    std::wstring base = pos == std::wstring::npos ? full : full.substr(pos + 1);
    for (auto& c : base) c = towlower(c);
    name.assign(base.begin(), base.end());
  }
  CloseHandle(process);
  return name;
}

bool IsShiftVk(WPARAM wparam) {
  return wparam == VK_SHIFT || wparam == VK_LSHIFT || wparam == VK_RSHIFT;
}
bool MapKey(WPARAM wparam, int& keycode, int& mask) {
  const UINT vk = static_cast<UINT>(wparam);
  mask = 0;
  if (GetKeyState(VK_SHIFT) & 0x8000) mask |= 1;
  if (GetKeyState(VK_CONTROL) & 0x8000) mask |= 4;
  if (GetKeyState(VK_MENU) & 0x8000) mask |= 8;
  switch (vk) {
    case VK_BACK: keycode = 0xff08; return true;
    case VK_TAB: keycode = 0xff09; return true;
    case VK_RETURN: keycode = 0xff0d; return true;
    case VK_ESCAPE: keycode = 0xff1b; return true;
    case VK_SPACE: keycode = 0x20; return true;
    case VK_DELETE: keycode = 0xffff; return true;
    case VK_HOME: keycode = 0xff50; return true;
    case VK_LEFT: keycode = 0xff51; return true;
    case VK_UP: keycode = 0xff52; return true;
    case VK_RIGHT: keycode = 0xff53; return true;
    case VK_DOWN: keycode = 0xff54; return true;
    case VK_PRIOR: keycode = 0xff55; return true;
    case VK_NEXT: keycode = 0xff56; return true;
    case VK_END: keycode = 0xff57; return true;
    case VK_INSERT: keycode = 0xff63; return true;
    default: break;
  }
  const UINT mapped = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR);
  if (mapped == 0) {
    return false;
  }
  wchar_t ch = static_cast<wchar_t>(mapped & 0x7fff);
  if (ch >= L'A' && ch <= L'Z') {
    ch = static_cast<wchar_t>(ch - L'A' + L'a');
  }
  keycode = static_cast<int>(ch);
  return keycode >= 0x20 && keycode <= 0x7e;
}
}  // namespace

JianhuanTextService::JianhuanTextService() {
  InterlockedIncrement(&g_dll_ref);
}

JianhuanTextService::~JianhuanTextService() {
  if (composition_) {
    composition_->Release();
  }
  if (thread_mgr_) {
    thread_mgr_->Release();
  }
  if (uia_) {
    uia_->Release();
  }
  InterlockedDecrement(&g_dll_ref);
}

STDMETHODIMP JianhuanTextService::QueryInterface(REFIID riid, void** object) {
  if (!object) return E_POINTER;
  *object = nullptr;
  if (riid == IID_IUnknown || riid == IID_ITfTextInputProcessor) {
    *object = static_cast<ITfTextInputProcessor*>(this);
  } else if (riid == IID_ITfKeyEventSink) {
    *object = static_cast<ITfKeyEventSink*>(this);
  } else if (riid == IID_ITfCompositionSink) {
    *object = static_cast<ITfCompositionSink*>(this);
  } else {
    return E_NOINTERFACE;
  }
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) JianhuanTextService::AddRef() {
  return InterlockedIncrement(&ref_);
}

STDMETHODIMP_(ULONG) JianhuanTextService::Release() {
  const LONG value = InterlockedDecrement(&ref_);
  if (value == 0) {
    delete this;
  }
  return value;
}

bool JianhuanTextService::EnsureEngine() {
  auto& engine = jianhuan::Engine::instance();
  if (engine.initialized()) {
    return true;
  }
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&g_dll_ref), &module);
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(module, path, MAX_PATH);
  const std::filesystem::path dll_path(path);
  std::filesystem::path data_dir = dll_path.parent_path() / "data";
  std::ifstream pointer(dll_path.parent_path() / "active_data.txt");
  if (pointer.is_open()) {
    std::string name;
    std::getline(pointer, name);
    if (!name.empty()) {
      data_dir = dll_path.parent_path() / name;
    }
  }
  const std::string shared_dir = data_dir.string();
  wchar_t appdata[MAX_PATH] = {};
  GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  const std::string user_dir = (std::filesystem::path(appdata) / "Jianhuan").string();
  return engine.initialize(shared_dir, user_dir);
}

STDMETHODIMP JianhuanTextService::Activate(ITfThreadMgr* thread_mgr, TfClientId client_id) {
  if (!thread_mgr) return E_INVALIDARG;
  thread_mgr_ = thread_mgr;
  thread_mgr_->AddRef();
  client_id_ = client_id;
  if (!EnsureEngine()) {
    return E_FAIL;
  }
  session_ = jianhuan::Engine::instance().create_session();
  if (session_ == 0) {
    return E_FAIL;
  }
  jianhuan::Settings settings;
  jianhuan::load_settings(jianhuan::Engine::instance().user_data_dir(), settings);
  jianhuan::Engine::instance().select_schema(session_, settings.schema_id);
  app_exe_ = ForegroundExeName();
  const auto appIt = settings.app_ascii.find(app_exe_);
  const bool startAscii = appIt != settings.app_ascii.end() ? appIt->second : settings.ascii_mode;
  jianhuan::Engine::instance().set_option(session_, "ascii_mode", startAscii);
  jianhuan::Engine::instance().set_option(session_, "full_shape", settings.full_shape);
  jianhuan::Engine::instance().set_option(session_, "ascii_punct", settings.ascii_punct);
  if (!shift_timer_hwnd_) {
    WNDCLASSW twc = {};
    twc.lpfnWndProc = ShiftTimerProc;
    twc.hInstance = GetModuleHandleW(nullptr);
    twc.lpszClassName = L"JianhuanShiftTimer";
    RegisterClassW(&twc);
    shift_timer_hwnd_ = CreateWindowExW(0, twc.lpszClassName, L"", 0, 0, 0, 0, 0,
                                        HWND_MESSAGE, nullptr, twc.hInstance, this);
  }
  toggle_msg_ = RegisterWindowMessageW(L"JianhuanToggleAscii");
  settings_msg_ = RegisterWindowMessageW(L"JianhuanSettingsChanged");
  if (!toggle_hwnd_) {
    WNDCLASSW gwc = {};
    gwc.lpfnWndProc = ToggleWndProc;
    gwc.hInstance = GetModuleHandleW(nullptr);
    gwc.lpszClassName = L"JianhuanToggleWnd";
    RegisterClassW(&gwc);
    toggle_hwnd_ = CreateWindowExW(0, gwc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0,
                                   nullptr, nullptr, gwc.hInstance, this);
  }
  SyncInputIndicator();
  g_current_session = session_;
  TsfLog(L"Activate session=" + std::to_wstring(session_) + L" schema=" +
         std::wstring(settings.schema_id.begin(), settings.schema_id.end()));
  ITfLangBarItemMgr* langbar_mgr = nullptr;
  if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&langbar_mgr)))) {
    langbar_item_ = new (std::nothrow) JianhuanLangBarItem();
    if (langbar_item_) {
      langbar_mgr->AddItem(langbar_item_);
    }
    langbar_mgr->Release();
  }
  ITfKeystrokeMgr* keystroke = nullptr;
  if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&keystroke)))) {
    keystroke->AdviseKeyEventSink(client_id_, this, TRUE);
    keystroke->Release();
  }
  candidate_.SetClickHandler([this](int index) { OnCandidateClicked(index); });
  candidate_.SetWheelHandler([this](bool backward) { OnCandidateWheel(backward); });
  return S_OK;
}

STDMETHODIMP JianhuanTextService::Deactivate() {
  TsfLog(L"Deactivate");
  if (shift_timer_hwnd_) {
    KillTimer(shift_timer_hwnd_, 1);
    DestroyWindow(shift_timer_hwnd_);
    shift_timer_hwnd_ = nullptr;
  }
  if (toggle_hwnd_) {
    DestroyWindow(toggle_hwnd_);
    toggle_hwnd_ = nullptr;
  }
  if (thread_mgr_) {
    ITfKeystrokeMgr* keystroke = nullptr;
    if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&keystroke)))) {
      keystroke->UnadviseKeyEventSink(client_id_);
      keystroke->Release();
    }
    if (langbar_item_) {
      ITfLangBarItemMgr* langbar_mgr = nullptr;
      if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&langbar_mgr)))) {
        langbar_mgr->RemoveItem(langbar_item_);
        langbar_mgr->Release();
      }
      langbar_item_->Release();
      langbar_item_ = nullptr;
    }
  }
  g_current_session = 0;
  if (session_) {
    jianhuan::Settings settings;
    jianhuan::load_settings(jianhuan::Engine::instance().user_data_dir(), settings);
    settings.ascii_mode = AsciiMode();
    settings.schema_id = jianhuan::Engine::instance().current_schema(session_);
    jianhuan::save_settings(jianhuan::Engine::instance().user_data_dir(), settings);
    jianhuan::Engine::instance().destroy_session(session_);
    session_ = 0;
  }
  candidate_.SetClickHandler(nullptr);
  candidate_.SetWheelHandler(nullptr);
  candidate_.Hide();
  composing_ = false;
  return S_OK;
}

STDMETHODIMP JianhuanTextService::OnSetFocus(BOOL) {
  return S_OK;
}

bool JianhuanTextService::AsciiMode() const {
  return jianhuan::Engine::instance().get_option(session_, "ascii_mode");
}

bool JianhuanTextService::ShouldEatKey(WPARAM wparam) const {
  const UINT vk = static_cast<UINT>(wparam);
  int keycode = 0;
  int mask = 0;
  MapKey(wparam, keycode, mask);
  return jianhuan::ShouldEatKeyPolicy(
      AsciiMode(), jianhuan::Engine::instance().is_composing(session_),
      jianhuan::Engine::instance().get_option(session_, "ascii_punct"),
      vk,
      (GetKeyState(VK_CONTROL) & 0x8000) != 0,
      (GetKeyState(VK_MENU) & 0x8000) != 0,
      (GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0,
      keycode,
      (GetKeyState(VK_SHIFT) & 0x8000) != 0);
}

bool JianhuanTextService::IsPasswordField(ITfContext* context) {
  if (context) {
    ITfInputScope* scope = nullptr;
    if (SUCCEEDED(context->QueryInterface(__uuidof(ITfInputScope), reinterpret_cast<void**>(&scope))) && scope) {
      InputScope* list = nullptr;
      UINT count = 0;
      bool found = false;
      if (SUCCEEDED(scope->GetInputScopes(&list, &count)) && list) {
        for (UINT i = 0; i < count; ++i) {
          if (list[i] == IS_PASSWORD) { found = true; break; }
        }
        CoTaskMemFree(list);
      }
      scope->Release();
      if (found) return true;
    }
  }
  const HWND focus = GetFocus();
  if (focus) {
    wchar_t cls[64] = {};
    GetClassNameW(focus, cls, 64);
    if (wcsstr(cls, L"Edit")) {
      if (GetWindowLongW(focus, GWL_STYLE) & ES_PASSWORD) return true;
      if (SendMessageW(focus, EM_GETPASSWORDCHAR, 0, 0) != 0) return true;
    }
    if (focus == password_probe_hwnd_) return password_probe_result_;
    password_probe_hwnd_ = focus;
    password_probe_result_ = false;
    if (!uia_) {
      CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia_));
    }
    if (uia_) {
      IUIAutomationElement* elem = nullptr;
      if (SUCCEEDED(uia_->GetFocusedElement(&elem)) && elem) {
        BOOL is_password = FALSE;
        if (SUCCEEDED(elem->get_CurrentIsPassword(&is_password))) {
          password_probe_result_ = is_password != FALSE;
        }
        elem->Release();
      }
    }
    return password_probe_result_;
  }
  return false;
}

STDMETHODIMP JianhuanTextService::OnTestKeyDown(ITfContext* context, WPARAM wparam, LPARAM, BOOL* eaten) {
  if (!eaten) return E_INVALIDARG;
  if (IsShiftVk(wparam)) {
    shift_down_ = true;
    shift_tap_ = true;
    if (shift_timer_hwnd_) SetTimer(shift_timer_hwnd_, 1, 120, nullptr);
  } else if (shift_down_) {
    // Some apps (Chromium/Electron) never deliver Shift keyup to the TSF sink.
    // Detect a lone tap here: Shift already released and no other key pressed
    // while it was down.
    if (shift_tap_ && !(GetAsyncKeyState(VK_SHIFT) & 0x8000)) {
      ToggleOnShiftTap();
    }
    shift_down_ = false;
    shift_tap_ = false;
  }
  const bool password = IsPasswordField(context);
  if (password != password_field_) {
    password_field_ = password;
    auto& engine = jianhuan::Engine::instance();
    if (password) {
      prev_ascii_punct_ = engine.get_option(session_, "ascii_punct");
      prev_ascii_mode_ = engine.get_option(session_, "ascii_mode");
      engine.set_option(session_, "ascii_mode", true);
      engine.set_option(session_, "ascii_punct", true);
    } else {
      engine.set_option(session_, "ascii_mode", prev_ascii_mode_);
      engine.set_option(session_, "ascii_punct", prev_ascii_punct_);
    }
    SyncInputIndicator();
  }
  if (password_field_) {
    *eaten = FALSE;
    return S_OK;
  }
  *eaten = (!AsciiMode() && IsPunctToggle(wparam)) || ShouldEatKey(wparam) ? TRUE : FALSE;
  TsfLog(L"TestKeyDown vk=" + std::to_wstring(wparam) + L" eaten=" + std::to_wstring(*eaten));
  return *eaten ? S_OK : S_FALSE;
}

STDMETHODIMP JianhuanTextService::OnKeyDown(ITfContext* context, WPARAM wparam, LPARAM lparam, BOOL* eaten) {
  if (!eaten) return E_INVALIDARG;
  // password_field_ was resolved by OnTestKeyDown for this same keystroke.
  if (password_field_) {
    *eaten = FALSE;
    if (composing_ || composition_) {
      jianhuan::Engine::instance().clear_composition(session_);
      candidate_.Hide();
      composing_ = false;
      auto* refresh = new (std::nothrow) JianhuanEditSession(this, context, 0, 0);
      if (refresh) {
        HRESULT hr = S_OK;
        context->RequestEditSession(client_id_, refresh, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
        refresh->Release();
      }
    }
    return S_OK;
  }
  *eaten = (!AsciiMode() && IsPunctToggle(wparam)) || ShouldEatKey(wparam) ? TRUE : FALSE;
  if (!*eaten || !context) {
    return S_OK;
  }
  if (!AsciiMode() && IsPunctToggle(wparam)) {
    auto& engine = jianhuan::Engine::instance();
    const bool value = !engine.get_option(session_, "ascii_punct");
    engine.set_option(session_, "ascii_punct", value);
    jianhuan::Settings settings;
    jianhuan::load_settings(engine.user_data_dir(), settings);
    settings.ascii_punct = value;
    jianhuan::save_settings(engine.user_data_dir(), settings);
    return S_OK;
  }
  if (!AsciiMode() && jianhuan::Engine::instance().is_composing(session_) &&
      (wparam == VK_OEM_PLUS || wparam == VK_OEM_MINUS || wparam == VK_ADD || wparam == VK_SUBTRACT)) {
    const bool backward = (wparam == VK_OEM_MINUS || wparam == VK_SUBTRACT);
    auto& engine = jianhuan::Engine::instance();
    engine.change_page(session_, backward);
    jianhuan::Context c;
    if (engine.get_context(session_, c) && have_last_rect_) {
      ShowCandidates(c, last_rect_.left, last_rect_.bottom);
    }
    return S_OK;
  }
  auto* session = new (std::nothrow) JianhuanEditSession(this, context, wparam, lparam);
  if (!session) return E_OUTOFMEMORY;
  HRESULT hr = S_OK;
  context->RequestEditSession(client_id_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
  session->Release();
  TsfLog(L"KeyDown vk=" + std::to_wstring(wparam) + L" edit_hr=" + std::to_wstring((long)hr));
  return *eaten ? S_OK : S_FALSE;
}

STDMETHODIMP JianhuanTextService::OnTestKeyUp(ITfContext*, WPARAM wparam, LPARAM, BOOL* eaten) {
  if (!eaten) return E_INVALIDARG;
  if (IsShiftVk(wparam)) {
    ToggleOnShiftTap();
    TsfLog(L"KeyUp shift tap_done ascii=" + std::to_wstring(AsciiMode()));
  }
  *eaten = FALSE;
  return S_OK;
}

STDMETHODIMP JianhuanTextService::OnKeyUp(ITfContext*, WPARAM wparam, LPARAM, BOOL* eaten) {
  if (!eaten) return E_INVALIDARG;
  if (IsShiftVk(wparam)) {
    ToggleOnShiftTap();
  }
  *eaten = FALSE;
  return S_OK;
}

void JianhuanTextService::ToggleOnShiftTap() {
  if (shift_tap_) DebouncedToggle();
  shift_down_ = false;
  shift_tap_ = false;
  if (shift_timer_hwnd_) KillTimer(shift_timer_hwnd_, 1);
}

void JianhuanTextService::DebouncedToggle() {
  if (session_ == 0 || password_field_) return;
  if (jianhuan::Engine::instance().is_composing(session_)) return;
  const ULONGLONG now = GetTickCount64();
  if (now - last_toggle_tick_ < 300) return;
  last_toggle_tick_ = now;
  auto& engine = jianhuan::Engine::instance();
  const bool value = !engine.get_option(session_, "ascii_mode");
  engine.set_option(session_, "ascii_mode", value);
  jianhuan::Settings settings;
  jianhuan::load_settings(engine.user_data_dir(), settings);
  settings.ascii_mode = value;
  if (!app_exe_.empty()) settings.app_ascii[app_exe_] = value;
  jianhuan::save_settings(engine.user_data_dir(), settings);
  RefreshLangBarText();
  SyncInputIndicator();
}

void JianhuanTextService::RefreshLangBarText() {
  if (!thread_mgr_ || !langbar_item_) return;
  ITfLangBarItemMgr* mgr = nullptr;
  if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&mgr))) && mgr) {
    mgr->RemoveItem(langbar_item_);
    mgr->AddItem(langbar_item_);
    mgr->Release();
  }
}

void JianhuanTextService::SyncInputIndicator() {
  if (!thread_mgr_ || session_ == 0) return;
  const int cur = AsciiMode() ? 1 : 0;
  if (cur == last_synced_ascii_) return;
  last_synced_ascii_ = cur;
  ITfCompartmentMgr* mgr = nullptr;
  if (FAILED(thread_mgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&mgr))) || !mgr) {
    return;
  }
  ITfCompartment* comp = nullptr;
  if (SUCCEEDED(mgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &comp)) && comp) {
    VARIANT v = {};
    v.vt = VT_I4;
    v.lVal = AsciiMode() ? 0 : 1;
    comp->SetValue(client_id_, &v);
    comp->Release();
  }
  mgr->Release();
}

void JianhuanTextService::OnExternalToggle() {
  const HWND fg = GetForegroundWindow();
  if (!fg) return;
  if (GetWindowThreadProcessId(fg, nullptr) != GetCurrentThreadId()) return;
  DebouncedToggle();
}

void JianhuanTextService::OnSettingsChanged() {
  if (session_ == 0) return;
  auto& engine = jianhuan::Engine::instance();
  engine.reload_settings();
  jianhuan::Settings settings;
  jianhuan::load_settings(engine.user_data_dir(), settings);
  engine.set_option(session_, "full_shape", settings.full_shape);
  engine.set_option(session_, "ascii_punct", settings.ascii_punct);
  const auto appIt = settings.app_ascii.find(app_exe_);
  engine.set_option(session_, "ascii_mode",
                    appIt != settings.app_ascii.end() ? appIt->second : settings.ascii_mode);
  if (!engine.is_composing(session_)) {
    engine.select_schema(session_, settings.schema_id);
  }
  RefreshLangBarText();
  SyncInputIndicator();
  if (engine.is_composing(session_)) {
    jianhuan::Context c;
    if (engine.get_context(session_, c) && have_last_rect_) {
      ShowCandidates(c, last_rect_.left, last_rect_.bottom);
    }
  }
}

LRESULT CALLBACK JianhuanTextService::ToggleWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) {
    const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }
  auto* self = reinterpret_cast<JianhuanTextService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self && self->toggle_msg_ && message == self->toggle_msg_) {
    self->OnExternalToggle();
    return 0;
  }
  if (self && self->settings_msg_ && message == self->settings_msg_) {
    self->OnSettingsChanged();
    return 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

void JianhuanTextService::OnShiftTimer() {
  if (!shift_tap_) {
    if (shift_timer_hwnd_) KillTimer(shift_timer_hwnd_, 1);
    return;
  }
  // Shift released with no intervening key => lone tap; toggle now without
  // waiting for the next keystroke (works even in apps that drop Shift keyup).
  if (!(GetAsyncKeyState(VK_SHIFT) & 0x8000)) {
    ToggleOnShiftTap();
  }
}

LRESULT CALLBACK JianhuanTextService::ShiftTimerProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) {
    const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }
  if (message == WM_TIMER) {
    auto* self = reinterpret_cast<JianhuanTextService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) self->OnShiftTimer();
    return 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

STDMETHODIMP JianhuanTextService::OnPreservedKey(ITfContext*, REFGUID, BOOL* eaten) {
  if (eaten) *eaten = FALSE;
  return S_OK;
}

STDMETHODIMP JianhuanTextService::OnCompositionTerminated(TfEditCookie, ITfComposition* composition) {
  if (composition_ == composition) {
    composition_->Release();
    composition_ = nullptr;
  }
  candidate_.Hide();
  composing_ = false;
  return S_OK;
}

HRESULT JianhuanTextService::HandleKey(TfEditCookie cookie, ITfContext* context, WPARAM wparam, LPARAM) {
  TsfLog(L"HandleKey vk=" + std::to_wstring(wparam));
  if (!context || session_ == 0) return E_FAIL;
  if (wparam == 0) return RefreshComposition(cookie, context);
  int keycode = 0;
  int mask = 0;
  if (!MapKey(wparam, keycode, mask)) return S_FALSE;
  if (keycode >= '1' && keycode <= '9') return HandleDigitKey(cookie, context, keycode, mask);
  if (keycode == 0x20) return HandleSpaceKey(cookie, context, keycode, mask);
  if (keycode == '[' || keycode == ']') return HandleEdgeCharKey(cookie, context, keycode == '[');
  return HandleDefaultKey(cookie, context, keycode, mask);
}

HRESULT JianhuanTextService::RefreshComposition(TfEditCookie cookie, ITfContext* context) {
  jianhuan::Context engine_context;
  if (jianhuan::Engine::instance().get_context(session_, engine_context)) {
    UpdateComposition(cookie, context, engine_context);
  }
  return S_OK;
}

HRESULT JianhuanTextService::HandleDigitKey(TfEditCookie cookie, ITfContext* context, int keycode, int mask) {
  auto& engine = jianhuan::Engine::instance();
  jianhuan::Context c;
  engine.get_context(session_, c);
  const std::string raw = engine.raw_input(session_);
  const int disp = keycode - '1';
  const int n = static_cast<int>(c.candidates.size());
  if (!raw.empty() && disp == n) return CommitAndFinish(cookie, context, raw, true);
  if (disp < n) {
    engine.select_candidate_on_current_page(session_, static_cast<std::size_t>(disp));
  } else {
    engine.process_key(session_, keycode, mask);
  }
  return FinishKey(cookie, context);
}

HRESULT JianhuanTextService::HandleSpaceKey(TfEditCookie cookie, ITfContext* context, int keycode, int mask) {
  auto& engine = jianhuan::Engine::instance();
  jianhuan::Context c;
  engine.get_context(session_, c);
  const std::string raw = engine.raw_input(session_);
  if (!c.candidates.empty()) {
    const int hi = c.highlighted < 0 ? 0 : c.highlighted;
    engine.select_candidate_on_current_page(session_, static_cast<std::size_t>(hi));
  } else if (!raw.empty()) {
    return CommitAndFinish(cookie, context, raw, true);
  } else {
    engine.process_key(session_, keycode, mask);
  }
  return FinishKey(cookie, context);
}

HRESULT JianhuanTextService::HandleEdgeCharKey(TfEditCookie cookie, ITfContext* context, bool first) {
  auto& engine = jianhuan::Engine::instance();
  if (engine.is_composing(session_) && engine.commit_edge_char(session_, first)) {
    return FinishKey(cookie, context);
  }
  return RefreshComposition(cookie, context);
}

HRESULT JianhuanTextService::HandleDefaultKey(TfEditCookie cookie, ITfContext* context, int keycode, int mask) {
  if (keycode >= 0xff51 && keycode <= 0xff54) {
    jianhuan::Engine::instance().set_navigate(true);
  }
  jianhuan::Engine::instance().process_key(session_, keycode, mask);
  return FinishKey(cookie, context);
}

HRESULT JianhuanTextService::FinishKey(TfEditCookie cookie, ITfContext* context) {
  auto& engine = jianhuan::Engine::instance();
  std::string commit;
  if (engine.get_commit(session_, commit)) CommitAndFinish(cookie, context, commit, false);
  return RefreshComposition(cookie, context);
}

HRESULT JianhuanTextService::InsertText(TfEditCookie cookie, ITfContext* context, const std::string& text) {
  TF_SELECTION selection = {};
  ULONG count = 0;
  if (FAILED(context->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &count)) || count == 0) {
    return E_FAIL;
  }
  const std::wstring wide = ToWide(text);
  const HRESULT hr = selection.range->SetText(cookie, 0, wide.c_str(), static_cast<LONG>(wide.size()));
  selection.range->Release();
  return hr;
}

void JianhuanTextService::EndComposition(TfEditCookie cookie) {
  if (composition_) {
    composition_->EndComposition(cookie);
    composition_->Release();
    composition_ = nullptr;
  }
}

HRESULT JianhuanTextService::UpdateComposition(TfEditCookie cookie, ITfContext* context, const jianhuan::Context& engine_context) {
  if (engine_context.preedit.empty()) {
    EndComposition(cookie);
    candidate_.Hide();
    composing_ = false;
    return S_OK;
  }
  composing_ = true;
  if (!composition_) {
    ITfContextOwnerCompositionServices* services = nullptr;
    if (FAILED(context->QueryInterface(IID_ITfContextOwnerCompositionServices, reinterpret_cast<void**>(&services)))) {
      return E_FAIL;
    }
    TF_SELECTION selection = {};
    ULONG count = 0;
    ITfRange* start_range = nullptr;
    if (SUCCEEDED(context->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &count)) && count > 0) {
      start_range = selection.range;
    }
    services->StartComposition(cookie, start_range, this, &composition_);
    if (start_range) {
      start_range->Release();
    }
    services->Release();
  }
  if (!composition_) {
    return E_FAIL;
  }
  ITfRange* range = nullptr;
  if (FAILED(composition_->GetRange(&range)) || !range) {
    return E_FAIL;
  }
  const std::wstring preedit = ToWide(engine_context.preedit);
  range->SetText(cookie, 0, preedit.c_str(), static_cast<LONG>(preedit.size()));
  RECT rect = {};
  BOOL clipped = FALSE;
  bool have_rect = false;
  ITfContextView* view = nullptr;
  if (SUCCEEDED(context->GetActiveView(&view)) && view) {
    if (SUCCEEDED(view->GetTextExt(cookie, range, &rect, &clipped))) {
      have_rect = true;
    }
    view->Release();
  }
  if (!have_rect) {
    POINT cursor = {};
    GetCursorPos(&cursor);
    rect = {cursor.x, cursor.y, cursor.x, cursor.y + 20};
  }
  last_rect_ = rect;
  have_last_rect_ = true;
  SyncInputIndicator();
  ShowCandidates(engine_context, rect.left, rect.bottom);
  TsfLog(L"Show candidates=" + std::to_wstring(engine_context.candidates.size()) + L" preedit_len=" +
         std::to_wstring(engine_context.preedit.size()));
  range->Release();
  return S_OK;
}

void JianhuanTextService::ShowCandidates(const jianhuan::Context& c, int x, int y) {
  std::vector<std::string> items;
  std::vector<std::string> comments;
  items.reserve(c.candidates.size() + 1);
  comments.reserve(c.candidates.size() + 1);
  for (const auto& candidate : c.candidates) {
    items.push_back(candidate.text);
    comments.push_back(candidate.comment);
  }
  const std::string raw = jianhuan::Engine::instance().raw_input(session_);
  if (!raw.empty() &&
      std::find(items.begin(), items.end(), raw) == items.end()) {
    items.push_back(raw);
    comments.push_back("");
  }
  candidate_.Show(x, y, items, c.highlighted, c.page_no, c.is_last_page, comments);
}

void JianhuanTextService::OnCandidateClicked(int index) {
  if (session_ == 0 || !composing_ || !thread_mgr_) return;
  ITfDocumentMgr* doc = nullptr;
  if (FAILED(thread_mgr_->GetFocus(&doc)) || !doc) return;
  ITfContext* context = nullptr;
  if (FAILED(doc->GetTop(&context)) || !context) {
    doc->Release();
    return;
  }
  auto* session = new (std::nothrow) JianhuanEditSession(this, context, index);
  if (session) {
    HRESULT hr = S_OK;
    context->RequestEditSession(client_id_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    session->Release();
  }
  context->Release();
  doc->Release();
}

void JianhuanTextService::OnCandidateWheel(bool backward) {
  if (session_ == 0 || !composing_) return;
  auto& engine = jianhuan::Engine::instance();
  engine.change_page(session_, backward);
  jianhuan::Context c;
  if (engine.get_context(session_, c) && have_last_rect_) {
    ShowCandidates(c, last_rect_.left, last_rect_.bottom);
  }
}

HRESULT JianhuanTextService::HandleMouseSelect(TfEditCookie cookie, ITfContext* context, int index) {
  if (!context || session_ == 0) return E_FAIL;
  auto& engine = jianhuan::Engine::instance();
  jianhuan::Context c;
  engine.get_context(session_, c);
  const std::string raw = engine.raw_input(session_);
  const int n = static_cast<int>(c.candidates.size());
  if (!raw.empty() && index == n) return CommitAndFinish(cookie, context, raw, true);
  if (index >= 0 && index < n) {
    engine.select_candidate_on_current_page(session_, static_cast<std::size_t>(index));
  }
  return FinishKey(cookie, context);
}

HRESULT JianhuanTextService::CommitAndFinish(TfEditCookie cookie, ITfContext* context,
                                             const std::string& text, bool clear) {
  InsertText(cookie, context, text);
  if (clear) jianhuan::Engine::instance().clear_composition(session_);
  EndComposition(cookie);
  candidate_.Hide();
  composing_ = false;
  return S_OK;
}

HRESULT CreateTextServiceInstance(REFIID riid, void** object) {
  if (!object) return E_POINTER;
  *object = nullptr;
  auto* service = new (std::nothrow) JianhuanTextService();
  if (!service) return E_OUTOFMEMORY;
  const HRESULT hr = service->QueryInterface(riid, object);
  service->Release();
  return hr;
}