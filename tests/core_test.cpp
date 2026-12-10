#include "jianhuan/engine.h"
#include "jianhuan/key_policy.h"

#include <cassert>
#include <filesystem>
#include <iostream>
#include <string>

#define CHECK(cond)                                                  \
  do {                                                               \
    if (!(cond)) {                                                   \
      std::cerr << "check failed: " #cond " (line " << __LINE__ << ")\n"; \
      return 1;                                                      \
    }                                                                \
  } while (0)

namespace {

bool has_candidate(const jianhuan::Context& context, const std::string& text) {
  for (const auto& candidate : context.candidates) {
    if (candidate.text == text) {
      return true;
    }
  }
  return false;
}

void type(jianhuan::Engine& engine, std::uint64_t session, const std::string& keys) {
  for (char c : keys) {
    engine.process_key(session, static_cast<unsigned char>(c), 0);
  }
}

}  // namespace

int main(int argc, char** argv) {
  using jianhuan::ShouldEatKeyPolicy;
  const bool eat = true;
  const bool pass = false;
  CHECK(ShouldEatKeyPolicy(false, false, false, 'A', true, false, false, 'a') == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, 'V', true, false, false, 'v') == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, 'C', true, false, false, 'c') == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, 'A', true, false, false, 'a') == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, 'A', false, false, false, 'a') == eat);
  CHECK(ShouldEatKeyPolicy(true, false, false, 'A', false, false, false, 'a') == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_SPACE, false, false, false, ' ') == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, VK_SPACE, false, false, false, ' ') == eat);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_BACK, false, false, false, 0xff08) == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, VK_BACK, false, false, false, 0xff08) == eat);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_LEFT, false, false, false, 0xff51) == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, VK_LEFT, false, false, false, 0xff51) == eat);
  CHECK(ShouldEatKeyPolicy(false, false, true, VK_OEM_COMMA, false, false, false, ',') == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_OEM_COMMA, false, false, false, ',') == eat);
  CHECK(ShouldEatKeyPolicy(false, true, false, VK_OEM_PLUS, false, false, false, '=') == eat);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_OEM_PLUS, false, false, false, '=') == pass);
  CHECK(ShouldEatKeyPolicy(false, true, true, VK_OEM_PLUS, false, false, false, '=') == eat);
  CHECK(ShouldEatKeyPolicy(false, true, true, VK_OEM_MINUS, false, false, false, '-') == eat);
  CHECK(ShouldEatKeyPolicy(false, true, false, VK_OEM_4, false, false, false, '[') == eat);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_OEM_4, false, false, false, '[') == pass);
  CHECK(ShouldEatKeyPolicy(false, true, true, VK_OEM_6, false, false, false, ']') == eat);
  CHECK(ShouldEatKeyPolicy(false, false, false, '5', false, false, false, '5') == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, '5', false, false, false, '5') == eat);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_F6, false, false, false, 0) == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, VK_F6, false, false, false, 0) == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, VK_INSERT, false, false, false, 0) == pass);
  CHECK(ShouldEatKeyPolicy(false, false, false, 'A', false, false, false, 'a', true) == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, 'A', false, false, false, 'a', true) == pass);
  CHECK(ShouldEatKeyPolicy(false, true, false, '3', false, false, false, '3', true) == pass);
  std::cerr << "key policy ok\n";

  if (argc < 2) {
    std::cerr << "usage: jianhuan_core_test <shared_data_dir>\n";
    return 1;
  }

  const std::string user_dir =
      (std::filesystem::temp_directory_path() / "jianhuan_core_test_user").string();
  std::error_code ec;
  std::filesystem::remove_all(user_dir, ec);

  auto& engine = jianhuan::Engine::instance();
  if (!engine.initialize(argv[1], user_dir)) {
    std::cerr << "initialize failed\n";
    return 1;
  }

  const std::uint64_t session = engine.create_session();
  if (session == 0) {
    std::cerr << "create_session failed\n";
    return 1;
  }

  if (!engine.select_schema(session, "jianhuan_pinyin")) {
    std::cerr << "select jianhuan_pinyin failed\n";
    return 1;
  }
  type(engine, session, "ni");
  jianhuan::Context context;
  if (!engine.get_context(session, context) || !has_candidate(context, "你")) {
    std::cerr << "full pinyin ni did not produce 你\n";
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "ni");
  engine.process_key(session, 0xff08, 0);
  if (!engine.get_context(session, context) || context.preedit != "n") {
    std::cerr << "Backspace did not edit composition\n";
    return 1;
  }
  engine.clear_composition(session);
  if (engine.process_key(session, 0xff08, 0)) {
    std::cerr << "Backspace should pass through without composition\n";
    return 1;
  }

  engine.set_option(session, "ascii_punct", false);
  engine.process_key(session, ',', 0);
  std::string commit;
  if (!engine.get_commit(session, commit) || commit != "，") {
    std::cerr << "Chinese punctuation failed\n";
    return 1;
  }
  engine.set_option(session, "ascii_punct", true);
  if (engine.process_key(session, ',', 0)) {
    std::cerr << "ASCII punctuation should pass through\n";
    return 1;
  }
  engine.set_option(session, "ascii_punct", false);

  engine.clear_composition(session);
  auto select_char = [&](const std::string& ch) {
    for (int page = 0; page < 10; ++page) {
      jianhuan::Context c;
      if (!engine.get_context(session, c)) return false;
      for (std::size_t i = 0; i < c.candidates.size(); ++i) {
        if (c.candidates[i].text == ch) {
          return engine.select_candidate_on_current_page(session, i);
        }
      }
      if (c.is_last_page) return false;
      engine.change_page(session, false);
    }
    return false;
  };
  type(engine, session, "jianhuan");
  select_char("简");
  std::string learnedJian;
  engine.get_commit(session, learnedJian);
  select_char("焕");
  std::string learnedHuan;
  engine.get_commit(session, learnedHuan);
  std::cerr << "learned commit: " << learnedJian << learnedHuan << "\n";
  engine.clear_composition(session);
  auto has_paged = [&](const std::string& ch) {
    for (int page = 0; page < 10; ++page) {
      jianhuan::Context c;
      if (!engine.get_context(session, c)) return false;
      for (const auto& cand : c.candidates) {
        if (cand.text == ch) return true;
      }
      if (c.is_last_page) return false;
      engine.change_page(session, false);
    }
    return false;
  };
  type(engine, session, "jianhuan");
  const bool learnedJianOk = has_paged("简");
  engine.clear_composition(session);
  type(engine, session, "huan");
  const bool learnedHuanOk = has_paged("焕");
  if (!learnedJianOk || !learnedHuanOk) {
    std::cerr << "user dictionary did not learn selected chars\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "haha");
  if (!engine.get_context(session, context) ||
      !has_candidate(context, std::string("\xF0\x9F\x98\x84"))) {
    std::cerr << "emoji candidate missing for haha\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "shi");
  jianhuan::Context page0;
  engine.get_context(session, page0);
  engine.change_page(session, false);
  jianhuan::Context page1;
  engine.get_context(session, page1);
  if (page1.page_no != page0.page_no + 1 || page1.candidates.empty()) {
    std::cerr << "paging regression failed\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "woganj");
  jianhuan::Context inj0;
  engine.get_context(session, inj0);
  engine.change_page(session, false);
  jianhuan::Context inj1;
  engine.get_context(session, inj1);
  if (inj1.page_no != inj0.page_no + 1 || inj1.candidates.empty() ||
      inj1.candidates[0].text == inj0.candidates[0].text) {
    std::cerr << "paging with prediction injection regression failed\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "zzzz");
  if (engine.raw_input(session) != "zzzz") {
    std::cerr << "raw input fallback regression failed\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "hello");
  if (!engine.get_context(session, context) || !has_candidate(context, "hello")) {
    std::cerr << "english word candidate regression failed\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "woganj");
  if (!engine.get_context(session, context) || context.candidates.empty() ||
      context.candidates[0].text != "我感觉") {
    std::cerr << "colloquial sentence regression failed (woganj top); candidates:";
    for (const auto& candidate : context.candidates) std::cerr << " " << candidate.text;
    std::cerr << "\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "xuqi");
  if (!engine.get_context(session, context) || !has_candidate(context, "续期")) {
    std::cerr << "colloquial word xuqi did not produce 续期\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "nvqi");
  engine.get_context(session, context);
  engine.select_candidate_on_current_page(session, 0);
  std::string segCommit;
  engine.get_commit(session, segCommit);
  engine.get_context(session, context);
  engine.select_candidate_on_current_page(session, 0);
  engine.get_commit(session, segCommit);
  engine.clear_composition(session);
  type(engine, session, "nvqi");
  if (!engine.get_context(session, context) || !has_candidate(context, "女其")) {
    std::cerr << "char-by-char composition did not learn 女其\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "henb");
  engine.get_context(session, context);
  std::size_t henIndex = 0;
  for (std::size_t i = 0; i < context.candidates.size(); i++) {
    if (context.candidates[i].text == "很") { henIndex = i; break; }
  }
  engine.select_candidate_on_current_page(session, henIndex);
  engine.get_context(session, context);
  if (context.preedit.rfind("很", 0) != 0 || context.candidates.empty()) {
    std::cerr << "segment remainder lost after selecting 很 from henb\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.select_candidate_on_current_page(session, 0);
  std::string henCommit;
  engine.get_commit(session, henCommit);
  CHECK(henCommit == "很不");
  engine.clear_composition(session);

  type(engine, session, "women");
  jianhuan::Context kank_ctx;
  engine.get_context(session, kank_ctx);
  std::size_t ni_idx = 0;
  for (std::size_t i = 0; i < kank_ctx.candidates.size(); i++) {
    if (kank_ctx.candidates[i].text == "我") { ni_idx = i; break; }
  }
  engine.select_candidate_on_current_page(session, ni_idx);
  std::string partial;
  engine.get_commit(session, partial);
  jianhuan::Context rem;
  engine.get_context(session, rem);
  const bool remainder_ok = (partial == "我" && rem.preedit == "men") ||
                            (partial.empty() && rem.preedit == "我men");
  if (!remainder_ok) {
    std::cerr << "partial-selection remainder regression failed (women -> 我 + men) got partial="
              << partial << " preedit=" << rem.preedit << "\n";
    engine.destroy_session(session);
    engine.shutdown();
    return 1;
  }
  engine.clear_composition(session);

  type(engine, session, "women");
  CHECK(engine.commit_edge_char(session, true));
  std::string edgeFirst;
  engine.get_commit(session, edgeFirst);
  CHECK(edgeFirst == "我");
  engine.clear_composition(session);
  type(engine, session, "women");
  CHECK(engine.commit_edge_char(session, false));
  std::string edgeLast;
  engine.get_commit(session, edgeLast);
  CHECK(edgeLast == "们");
  engine.clear_composition(session);

  engine.set_output_traditional(true);
  type(engine, session, "women");
  engine.select_candidate_on_current_page(session, 0);
  std::string tradCommit;
  engine.get_commit(session, tradCommit);
  CHECK(tradCommit == "我們");
  engine.set_output_traditional(false);
  engine.clear_composition(session);

  const struct { const char* schema; const char* code; } doubleCases[] = {
      {"jianhuan_double_pinyin", "vs"},   {"jianhuan_double_xiaohe", "vs"},
      {"jianhuan_double_ziranma", "vs"},  {"jianhuan_double_jiajia", "vs"},
  };
  for (const auto& doubleCase : doubleCases) {
    if (!engine.select_schema(session, doubleCase.schema)) {
      std::cerr << "select " << doubleCase.schema << " failed\n";
      return 1;
    }
    type(engine, session, doubleCase.code);
    if (!engine.get_context(session, context) || !has_candidate(context, "中")) {
      std::cerr << "double " << doubleCase.schema << " " << doubleCase.code << " did not produce 中\n";
      return 1;
    }
    engine.clear_composition(session);
  }

  engine.destroy_session(session);
  engine.shutdown();
  std::cout << "ok\n";
  return 0;
}