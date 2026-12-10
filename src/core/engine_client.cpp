#include <windows.h>

#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "jianhuan/engine.h"
#include "jianhuan/engine_protocol.h"

namespace jianhuan {

struct Engine::Impl {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  std::mutex mutex;
  std::string user_dir;
  std::unordered_map<std::uint64_t, std::uint64_t> sessions;
  std::uint64_t next_local = 1;
};

namespace {

std::wstring ServerPath() {
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&Engine::instance), &module);
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(module, path, MAX_PATH);
  return (std::filesystem::path(path).parent_path() / "jianhuan_server.exe").wstring();
}

bool ReadLine(HANDLE pipe, std::string& line) {
  line.clear();
  char c = 0;
  DWORD read = 0;
  while (ReadFile(pipe, &c, 1, &read, nullptr) && read == 1) {
    if (c == '\n') return true;
    line += c;
  }
  return false;
}

bool WriteLine(HANDLE pipe, const std::string& line) {
  const std::string out = line + "\n";
  DWORD written = 0;
  return WriteFile(pipe, out.data(), static_cast<DWORD>(out.size()), &written, nullptr) != FALSE;
}

std::uint64_t EnsureServerSession(Engine::Impl* impl, std::uint64_t local) {
  if (local == 0) return 0;
  const auto it = impl->sessions.find(local);
  if (it != impl->sessions.end()) return it->second;
  if (!WriteLine(impl->pipe, "create\t0")) return 0;
  std::string line;
  if (!ReadLine(impl->pipe, line)) return 0;
  const auto f = engine_protocol::SplitFields(line);
  if (f.size() < 2 || f[0] != "1") return 0;
  const std::uint64_t server = std::stoull(f[1]);
  impl->sessions[local] = server;
  return server;
}

}  // namespace

Engine& Engine::instance() {
  static Engine engine;
  return engine;
}
Engine::~Engine() {
  shutdown();
}
bool Engine::initialized() const {
  return impl_ && impl_->pipe != INVALID_HANDLE_VALUE;
}
std::string Engine::user_data_dir() const {
  return impl_ ? impl_->user_dir : std::string{};
}
void Engine::shutdown() {
  if (!impl_) return;
  if (impl_->pipe != INVALID_HANDLE_VALUE) {
    CloseHandle(impl_->pipe);
    impl_->pipe = INVALID_HANDLE_VALUE;
  }
}
bool Engine::Connect() {
  if (!impl_) impl_ = new Impl();
  if (impl_->pipe != INVALID_HANDLE_VALUE) return true;
  for (int attempt = 0; attempt < 2; attempt++) {
    HANDLE pipe = CreateFileW(engine_protocol::kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
      impl_->pipe = pipe;
      impl_->sessions.clear();
      return true;
    }
    if (attempt == 0) {
      const std::wstring server = ServerPath();
      STARTUPINFOW si = {};
      si.cb = sizeof(si);
      PROCESS_INFORMATION pi = {};
      if (CreateProcessW(server.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                         nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
      }
      for (int i = 0; i < 40; i++) {
        Sleep(50);
        pipe = CreateFileW(engine_protocol::kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
          impl_->pipe = pipe;
          impl_->sessions.clear();
          return true;
        }
      }
    }
  }
  return false;
}
std::vector<std::string> Engine::Request(const std::vector<std::string>& fields) {
  if (!impl_) impl_ = new Impl();
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!Connect()) return {"0"};
  auto f = fields;
  const bool sessionOp = f.size() > 1 && f[0] != "init" && f[0] != "create" &&
                         f[0] != "reload" && f[0] != "trad" && f[0] != "userdir";
  if (sessionOp) {
    const std::uint64_t server = EnsureServerSession(impl_, std::stoull(f[1]));
    if (server == 0) return {"0"};
    f[1] = std::to_string(server);
  }
  if (!WriteLine(impl_->pipe, engine_protocol::JoinFields(f))) {
    shutdown();
    return {"0"};
  }
  std::string line;
  if (!ReadLine(impl_->pipe, line)) {
    shutdown();
    return {"0"};
  }
  return engine_protocol::SplitFields(line);
}
bool Engine::initialize(const std::string& shared_data_dir, const std::string& user_data_dir) {
  const auto r = Request({"init", "0", shared_data_dir, user_data_dir});
  const bool ok = !r.empty() && r[0] == "1";
  if (ok && impl_) impl_->user_dir = user_data_dir;
  return ok;
}
std::uint64_t Engine::create_session() {
  const auto r = Request({"create", "0"});
  if (r.size() < 2 || r[0] != "1") return 0;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  const std::uint64_t local = impl_->next_local++;
  impl_->sessions[local] = std::stoull(r[1]);
  return local;
}
void Engine::destroy_session(std::uint64_t session) {
  Request({"destroy", std::to_string(session)});
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->sessions.erase(session);
}
bool Engine::process_key(std::uint64_t session, int keycode, int mask) {
  const auto r = Request({"key", std::to_string(session), std::to_string(keycode), std::to_string(mask)});
  return !r.empty() && r[0] == "1";
}
void Engine::clear_composition(std::uint64_t session) {
  Request({"clear", std::to_string(session)});
}
bool Engine::get_commit(std::uint64_t session, std::string& text) {
  text.clear();
  const auto r = Request({"commit", std::to_string(session)});
  if (r.empty() || r[0] != "1") return false;
  if (r.size() > 1) text = r[1];
  return true;
}
bool Engine::get_context(std::uint64_t session, Context& context) {
  context = Context{};
  const auto r = Request({"context", std::to_string(session)});
  if (r.size() < 7 || r[0] != "1") return false;
  context.preedit = r[1];
  context.page_no = std::stoi(r[2]);
  context.page_size = std::stoi(r[3]);
  context.is_last_page = r[4] == "1";
  context.highlighted = std::stoi(r[5]);
  const std::size_t n = std::stoull(r[6]);
  for (std::size_t i = 0; i < n; i++) {
    const std::size_t base = 7 + i * 2;
    if (base + 1 >= r.size()) break;
    context.candidates.push_back({r[base], r[base + 1]});
  }
  return true;
}
bool Engine::is_composing(std::uint64_t session) {
  const auto r = Request({"composing", std::to_string(session)});
  return !r.empty() && r[0] == "1";
}
std::string Engine::raw_input(std::uint64_t session) {
  const auto r = Request({"raw", std::to_string(session)});
  return r.size() > 1 ? r[1] : std::string{};
}
bool Engine::select_candidate_on_current_page(std::uint64_t session, std::size_t index) {
  const auto r = Request({"select", std::to_string(session), std::to_string(index)});
  return !r.empty() && r[0] == "1";
}
bool Engine::commit_edge_char(std::uint64_t session, bool first) {
  const auto r = Request({"edge", std::to_string(session), first ? "1" : "0"});
  return !r.empty() && r[0] == "1";
}
void Engine::set_navigate(bool value) {
  Request({"navigate", "0", value ? "1" : "0"});
}
bool Engine::change_page(std::uint64_t session, bool backward) {
  const auto r = Request({"page", std::to_string(session), backward ? "1" : "0"});
  return !r.empty() && r[0] == "1";
}
void Engine::set_option(std::uint64_t session, const std::string& option, bool value) {
  Request({"setopt", std::to_string(session), option, value ? "1" : "0"});
}
bool Engine::get_option(std::uint64_t session, const std::string& option) {
  const auto r = Request({"getopt", std::to_string(session), option});
  return r.size() > 1 && r[1] == "1";
}
bool Engine::select_schema(std::uint64_t session, const std::string& schema_id) {
  const auto r = Request({"schema", std::to_string(session), schema_id});
  return !r.empty() && r[0] == "1";
}
std::string Engine::current_schema(std::uint64_t session) {
  const auto r = Request({"curschema", std::to_string(session)});
  return r.size() > 1 ? r[1] : std::string{};
}
void Engine::reload_settings() {
  Request({"reload", "0"});
}
void Engine::set_output_traditional(bool value) {
  Request({"trad", value ? "1" : "0"});
}

}  // namespace jianhuan