#pragma once

#include <windows.h>
#include <msctf.h>
#include <cstdint>
#include "candidate_window.h"
#include "jianhuan/engine.h"

struct IUIAutomation;

class JianhuanTextService : public ITfTextInputProcessor,
                        public ITfKeyEventSink,
                        public ITfCompositionSink {
 public:
  JianhuanTextService(const JianhuanTextService&) = delete;
  JianhuanTextService& operator=(const JianhuanTextService&) = delete;
  JianhuanTextService();

  STDMETHODIMP QueryInterface(REFIID riid, void** object) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  STDMETHODIMP Activate(ITfThreadMgr* thread_mgr, TfClientId client_id) override;
  STDMETHODIMP Deactivate() override;

  STDMETHODIMP OnSetFocus(BOOL foreground) override;
  STDMETHODIMP OnTestKeyDown(ITfContext* context, WPARAM wparam, LPARAM lparam, BOOL* eaten) override;
  STDMETHODIMP OnKeyDown(ITfContext* context, WPARAM wparam, LPARAM lparam, BOOL* eaten) override;
  STDMETHODIMP OnTestKeyUp(ITfContext* context, WPARAM wparam, LPARAM lparam, BOOL* eaten) override;
  STDMETHODIMP OnKeyUp(ITfContext* context, WPARAM wparam, LPARAM lparam, BOOL* eaten) override;
  STDMETHODIMP OnPreservedKey(ITfContext* context, REFGUID guid, BOOL* eaten) override;

  STDMETHODIMP OnCompositionTerminated(TfEditCookie cookie, ITfComposition* composition) override;

  HRESULT HandleKey(TfEditCookie cookie, ITfContext* context, WPARAM wparam, LPARAM lparam);
  HRESULT HandleMouseSelect(TfEditCookie cookie, ITfContext* context, int index);
  HRESULT RefreshComposition(TfEditCookie cookie, ITfContext* context);
  HRESULT HandleDigitKey(TfEditCookie cookie, ITfContext* context, int keycode, int mask);
  HRESULT HandleSpaceKey(TfEditCookie cookie, ITfContext* context, int keycode, int mask);
  HRESULT HandleEdgeCharKey(TfEditCookie cookie, ITfContext* context, bool first);
  HRESULT HandleDefaultKey(TfEditCookie cookie, ITfContext* context, int keycode, int mask);
  HRESULT FinishKey(TfEditCookie cookie, ITfContext* context);

 private:
  ~JianhuanTextService();
  bool EnsureEngine();
  HRESULT UpdateComposition(TfEditCookie cookie, ITfContext* context, const jianhuan::Context& engine_context);
  HRESULT InsertText(TfEditCookie cookie, ITfContext* context, const std::string& text);
  void EndComposition(TfEditCookie cookie);
  void ShowCandidates(const jianhuan::Context& c, int x, int y);
  void OnCandidateClicked(int index);
  void OnCandidateWheel(bool backward);
  HRESULT CommitAndFinish(TfEditCookie cookie, ITfContext* context, const std::string& text, bool clear);
  void ToggleOnShiftTap();
  void OnShiftTimer();
  void OnExternalToggle();
  void OnSettingsChanged();
  void DebouncedToggle();
  void RefreshLangBarText();
  void SyncInputIndicator();
  static LRESULT CALLBACK ShiftTimerProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK ToggleWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  bool ShouldEatKey(WPARAM wparam) const;
  bool AsciiMode() const;
  bool IsPasswordField(ITfContext* context);

  LONG ref_ = 1;
  ITfThreadMgr* thread_mgr_ = nullptr;
  TfClientId client_id_ = 0;
  std::uint64_t session_ = 0;
  ITfComposition* composition_ = nullptr;
  ITfLangBarItemButton* langbar_item_ = nullptr;
  RECT last_rect_ = {};
  bool have_last_rect_ = false;
  CandidateWindow candidate_;
  bool composing_ = false;
  bool password_field_ = false;
  bool prev_ascii_punct_ = false;
  bool prev_ascii_mode_ = false;
  bool shift_down_ = false;
  bool shift_tap_ = false;
  HWND shift_timer_hwnd_ = nullptr;
  HWND toggle_hwnd_ = nullptr;
  UINT toggle_msg_ = 0;
  UINT settings_msg_ = 0;
  ULONGLONG last_toggle_tick_ = 0;
  int last_synced_ascii_ = -1;
  std::string app_exe_;
  IUIAutomation* uia_ = nullptr;
  HWND password_probe_hwnd_ = nullptr;
  bool password_probe_result_ = false;
};