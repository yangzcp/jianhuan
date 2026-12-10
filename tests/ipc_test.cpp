#include "jianhuan/engine.h"

#include <filesystem>
#include <iostream>
#include <string>

#define CHECK(cond)                                                  \
  do {                                                               \
    if (!(cond)) {                                                   \
      std::cerr << "ipc check failed: " #cond " (line " << __LINE__ << ")\n"; \
      return 1;                                                      \
    }                                                                \
  } while (0)

namespace {
void type(jianhuan::Engine& engine, std::uint64_t session, const std::string& keys) {
  for (char c : keys) engine.process_key(session, static_cast<unsigned char>(c), 0);
}
bool has_candidate(const jianhuan::Context& context, const std::string& text) {
  for (const auto& candidate : context.candidates) {
    if (candidate.text == text) return true;
  }
  return false;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: jianhuan_ipc_test <shared_data_dir>\n";
    return 1;
  }
  const std::string user_dir =
      (std::filesystem::temp_directory_path() / "jianhuan_ipc_test_user").string();
  std::error_code ec;
  std::filesystem::remove_all(user_dir, ec);

  auto& engine = jianhuan::Engine::instance();
  CHECK(engine.initialize(argv[1], user_dir));
  const std::uint64_t session = engine.create_session();
  CHECK(session != 0);
  CHECK(engine.select_schema(session, "jianhuan_pinyin"));

  type(engine, session, "ni");
  jianhuan::Context context;
  CHECK(engine.get_context(session, context));
  CHECK(has_candidate(context, "你"));
  engine.clear_composition(session);

  type(engine, session, "women");
  engine.get_context(session, context);
  std::size_t woIndex = 0;
  for (std::size_t i = 0; i < context.candidates.size(); i++) {
    if (context.candidates[i].text == "我") { woIndex = i; break; }
  }
  engine.select_candidate_on_current_page(session, woIndex);
  std::string partial;
  CHECK(!engine.get_commit(session, partial));
  CHECK(engine.get_context(session, context));
  CHECK(context.preedit.rfind("我", 0) == 0);
  engine.clear_composition(session);

  type(engine, session, "nihao");
  engine.get_context(session, context);
  engine.select_candidate_on_current_page(session, 0);
  std::string commit;
  CHECK(engine.get_commit(session, commit));
  CHECK(commit == "你好");

  engine.destroy_session(session);
  std::cout << "ipc ok\n";
  return 0;
}