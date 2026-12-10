#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "jianhuan/engine.h"
#include "jianhuan/engine_protocol.h"

namespace {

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

std::string BoolField(bool value) {
  return value ? "1" : "0";
}

std::string HandleRequest(const std::string& line) {
  using namespace jianhuan;
  const auto f = engine_protocol::SplitFields(line);
  if (f.empty()) return "0";
  const std::string& cmd = f[0];
  auto& engine = Engine::instance();
  const std::uint64_t session = f.size() > 1 ? std::stoull(f[1]) : 0;
  if (cmd == "init") {
    return BoolField(engine.initialized());
  }
  if (cmd == "create") return "1\t" + std::to_string(engine.create_session());
  if (cmd == "destroy") {
    engine.destroy_session(session);
    return "1";
  }
  if (cmd == "key") {
    if (f.size() < 4) return "0";
    return BoolField(engine.process_key(session, std::stoi(f[2]), std::stoi(f[3])));
  }
  if (cmd == "clear") {
    engine.clear_composition(session);
    return "1";
  }
  if (cmd == "commit") {
    std::string text;
    if (!engine.get_commit(session, text)) return "0";
    return "1\t" + engine_protocol::EscapeField(text);
  }
  if (cmd == "context") {
    Context ctx;
    if (!engine.get_context(session, ctx)) return "0";
    std::vector<std::string> out = {"1", engine_protocol::EscapeField(ctx.preedit),
                                    std::to_string(ctx.page_no), std::to_string(ctx.page_size),
                                    BoolField(ctx.is_last_page), std::to_string(ctx.highlighted),
                                    std::to_string(ctx.candidates.size())};
    for (const auto& candidate : ctx.candidates) {
      out.push_back(engine_protocol::EscapeField(candidate.text));
      out.push_back(engine_protocol::EscapeField(candidate.comment));
    }
    return engine_protocol::JoinFields(out);
  }
  if (cmd == "composing") return BoolField(engine.is_composing(session));
  if (cmd == "raw") return "1\t" + engine_protocol::EscapeField(engine.raw_input(session));
  if (cmd == "select") {
    if (f.size() < 3) return "0";
    return BoolField(engine.select_candidate_on_current_page(session, std::stoull(f[2])));
  }
  if (cmd == "navigate") {
    if (f.size() < 3) return "0";
    engine.set_navigate(f[2] == "1");
    return "1";
  }
  if (cmd == "page") {
    if (f.size() < 3) return "0";
    return BoolField(engine.change_page(session, f[2] == "1"));
  }
  if (cmd == "setopt") {
    if (f.size() < 4) return "0";
    engine.set_option(session, f[2], f[3] == "1");
    return "1";
  }
  if (cmd == "getopt") {
    if (f.size() < 3) return "0";
    return "1\t" + BoolField(engine.get_option(session, f[2]));
  }
  if (cmd == "schema") {
    if (f.size() < 3) return "0";
    return BoolField(engine.select_schema(session, f[2]));
  }
  if (cmd == "curschema") return "1\t" + engine_protocol::EscapeField(engine.current_schema(session));
  if (cmd == "reload") {
    engine.reload_settings();
    return "1";
  }
  if (cmd == "trad") {
    if (f.size() < 2) return "0";
    engine.set_output_traditional(f[1] == "1");
    return "1";
  }
  if (cmd == "edge") {
    if (f.size() < 3) return "0";
    return BoolField(engine.commit_edge_char(session, f[2] == "1"));
  }
  if (cmd == "userdir") return "1\t" + engine_protocol::EscapeField(engine.user_data_dir());
  return "0";
}

void ServeClient(HANDLE pipe) {
  std::string line;
  while (ReadLine(pipe, line)) {
    if (!WriteLine(pipe, HandleRequest(line))) break;
  }
  FlushFileBuffers(pipe);
  DisconnectNamedPipe(pipe);
  CloseHandle(pipe);
}

}  // namespace

int wmain() {
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"JianhuanEngineServerSingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
  // The server owns one canonical engine state for the whole user; client-supplied
  // directories are ignored so a test client cannot poison live sessions.
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::filesystem::path exe_dir = std::filesystem::path(exe).parent_path();
  std::filesystem::path data_dir = exe_dir / "data";
  std::ifstream pointer(exe_dir / "active_data.txt");
  if (pointer.is_open()) {
    std::string name;
    std::getline(pointer, name);
    if (!name.empty()) data_dir = exe_dir / name;
  }
  wchar_t appdata[MAX_PATH] = {};
  GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  const std::string user_dir = (std::filesystem::path(appdata) / "Jianhuan").string();
  if (!std::filesystem::exists(data_dir)) {
    data_dir = exe_dir.parent_path() / "data";
  }
  if (!jianhuan::Engine::instance().initialize(data_dir.string(), user_dir)) return 1;
  for (;;) {
    HANDLE pipe = CreateNamedPipeW(jianhuan::engine_protocol::kPipeName,
                                   PIPE_ACCESS_DUPLEX,
                                   PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                   PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return 1;
    const BOOL connected = ConnectNamedPipe(pipe, nullptr) ? TRUE
                                                         : (GetLastError() == ERROR_PIPE_CONNECTED);
    if (!connected) {
      CloseHandle(pipe);
      continue;
    }
    std::thread(ServeClient, pipe).detach();
  }
}