#include "rose/engine.hpp"

#include "rose/common.hpp"
#include "rose/engine_output.hpp"
#include "rose/engine_output_null.hpp"
#include "rose/eval/nnue/embedded.hpp"
#include "rose/game.hpp"
#include "rose/search.hpp"
#include "rose/tt.hpp"
#include "rose/util/assert.hpp"
#include "rose/util/time.hpp"

#include <memory>

namespace rose {

  Engine::Engine() :
      m_output(std::make_shared<EngineOutputNull>()),
      m_tt_size(tt::default_hash_size_mb) {
    set_thread_count(1);
  }

  Engine::~Engine() {
    if (m_shared) {
      m_shared->stop();
      m_shared->send_quit();
    }
  }

  auto Engine::reset() -> void {
    wait();

    m_shared->reset();
    for (const auto& search : m_searches)
      search->reset();
  }

  auto Engine::set_hash_size(int mb) -> void {
    rose_assert(mb > 0);

    wait();

    m_tt_size = mb;
    m_shared->transposition_table.hint_resize(static_cast<usize>(mb));
  }

  auto Engine::set_thread_count(int thread_count) -> void {
    rose_assert(thread_count > 0);

    // Wait not required due to send_quit below.

    if (m_shared) {
      m_shared->stop();
      m_shared->send_quit();
      m_searches.clear();
    }

    m_shared = std::make_unique<SearchShared>(thread_count, m_tt_size, m_output);

    for (int i = 0; i < thread_count; i++)
      m_searches.emplace_back(std::make_unique<Search<eval::nnue::EmbeddedArch::State>>(i, *m_shared, eval::nnue::embedded_network()));
    for (const auto& search : m_searches)
      search->launch();
  }

  auto Engine::set_output(std::shared_ptr<EngineOutput> output) -> void {
    wait();

    m_output = output;
    m_shared->output = output;
  }

  auto Engine::run_search(time::TimePoint start_time, const SearchLimit& limits, const Game& g) -> void {
    if (!m_shared->transposition_table.ensure_correct_size()) {
      m_shared->send_clear_hash();
      m_output->complain_about_tt_resize(time::Clock::now() - start_time);
    }
    m_shared->send_go(start_time, limits, g);
  }

  auto Engine::raw_eval(const Game& g) -> Score {
    m_shared->send_raw_eval(g);
    wait();
    return m_shared->final_score.load();
  }

  auto Engine::isready() -> void {
    m_shared->send_ping();
    if (!m_shared->transposition_table.ensure_correct_size())
      m_shared->send_clear_hash();
  }

  auto Engine::wait() -> void {
    m_shared->send_ping();
  }

  auto Engine::stop() -> void {
    m_shared->stop();
  }

}  // namespace rose
