#include "rose/search.hpp"

#include "rose/common.hpp"
#include "rose/dbg.hpp"
#include "rose/engine_output.hpp"
#include "rose/eval/nnue/arch.hpp"
#include "rose/game.hpp"
#include "rose/limits.hpp"
#include "rose/move_picker.hpp"
#include "rose/movegen.hpp"
#include "rose/node_type.hpp"
#include "rose/score.hpp"
#include "rose/search_control.hpp"
#include "rose/see.hpp"
#include "rose/tt.hpp"
#include "rose/tune.hpp"
#include "rose/util/assert.hpp"
#include "rose/util/defer.hpp"
#include "rose/util/time.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <fmt/format.h>
#include <thread>
#include <variant>

namespace rose {

  auto SearchShared::reset() -> void {
    for (SearchStats& stat : stats)
      stat.reset();
    transposition_table.ensure_correct_size();
    send_clear_hash();
  }

  auto SearchShared::send_ping() -> void {
    engine_message = EngineMessage::ping;
    idle_barrier.arrive_and_wait();
    started_barrier.arrive_and_wait();
  }

  auto SearchShared::send_quit() -> void {
    engine_message = EngineMessage::quit;
    idle_barrier.arrive_and_wait();
  }

  auto SearchShared::send_clear_hash() -> void {
    engine_message = EngineMessage::clear_hash;
    idle_barrier.arrive_and_wait();
    started_barrier.arrive_and_wait();
  }

  auto SearchShared::send_go(time::TimePoint start_time, const SearchLimit& limits, const Game& g) -> void {
    search_start_time = start_time;
    search_main_limits = limits;
    search_game = &g;
    engine_message = EngineMessage::go;
    idle_barrier.arrive_and_wait();
    started_barrier.arrive_and_wait();
    search_game = nullptr;
  }

  auto SearchShared::send_raw_eval(const Game& g) -> void {
    search_game = &g;
    engine_message = EngineMessage::raw_eval;
    idle_barrier.arrive_and_wait();
    started_barrier.arrive_and_wait();
    search_game = nullptr;
  }

  auto SearchShared::stop() -> void {
    stopping = true;
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::reset() -> void {
    m_sd.reset();
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::launch() -> void {
    rose_assert(!m_thread.joinable());
    m_thread = std::jthread([this] {
      this->thread_main();
    });
  }

  auto calc_time(const SearchLimit& limits, Color stm) -> std::tuple<time::Duration, time::Duration> {
    constexpr time::Milliseconds margin_ms {100};
    constexpr time::Milliseconds zero_ms {0};

    const auto remaining_time = stm == Color::white ? limits.wtime : limits.btime;
    const auto increment = stm == Color::white ? limits.winc : limits.binc;

    const time::Milliseconds remaining_time_ms {remaining_time.value_or(0)};
    const time::Milliseconds increment_ms {increment.value_or(0)};
    const int movestogo = limits.movestogo.value_or(16_z);

    time::Milliseconds safe_remaining_ms = std::max(remaining_time_ms - margin_ms, zero_ms);

    if (limits.movetime) [[unlikely]] {
      const time::Milliseconds movetime_ms {*limits.movetime};
      if (!remaining_time && !increment)
        return {movetime_ms, movetime_ms};
      safe_remaining_ms = std::min(safe_remaining_ms, movetime_ms);
    }

    const auto hard_limit = std::min<time::Milliseconds>(safe_remaining_ms / movestogo * 8_z + increment_ms * 777_z / 1024, safe_remaining_ms);
    const auto soft_limit = std::min<time::Milliseconds>(safe_remaining_ms / movestogo + increment_ms * 768_z / 1024, safe_remaining_ms);

    return {hard_limit, soft_limit};
  }

  auto calc_ctrl(time::TimePoint start_time, const SearchLimit& limits, Color stm) -> controls::Any {
    if (limits.has_time && !limits.has_other) {
      controls::Time ctrl;

      ctrl.start_time = start_time;
      std::tie(ctrl.hard_time, ctrl.soft_time) = calc_time(limits, stm);

      return ctrl;
    } else if (limits.has_time || limits.has_other) {
      controls::All ctrl;

      ctrl.start_time = start_time;
      if (limits.has_time)
        std::tie(ctrl.hard_time, ctrl.soft_time) = calc_time(limits, stm);
      ctrl.hard_nodes = limits.hard_nodes;
      ctrl.soft_nodes = limits.soft_nodes;
      ctrl.depth = limits.depth;

      return ctrl;
    } else {
      return controls::None {start_time};
    }
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::thread_main() -> void {
    while (true) {
      m_shared.idle_barrier.arrive_and_wait();

      switch (m_shared.engine_message) {
      case EngineMessage::ping:
        m_shared.started_barrier.arrive_and_wait();
        break;

      case EngineMessage::quit:
        return;

      case EngineMessage::clear_hash:
        m_shared.transposition_table.clear_shard(m_id, m_shared.thread_count);
        m_shared.started_barrier.arrive_and_wait();
        break;

      case EngineMessage::go: {
        const Game& g = *m_shared.search_game;

        m_root = g.position();
        m_move_stack = g.move_stack();
        m_hash_stack = g.hash_stack();
        m_hash_waterline = std::max<usize>(1, m_hash_stack.size()) - 1;

        rose_assert(m_hash_stack.back() == m_root.calc_hashes_slow());

        const auto ctrl = is_main_thread() ? calc_ctrl(m_shared.search_start_time, m_shared.search_main_limits, m_root.stm()) :
                                             controls::None {.start_time = m_shared.search_start_time};

        m_shared.stopping = false;
        stats().reset();

        if (is_main_thread())
          m_shared.transposition_table.increment_age();

        (void)m_shared.started_barrier.arrive();

        std::visit(
          [this](const auto& ctrl) {
            this->search_root(ctrl);
          },
          ctrl);
      } break;

      case EngineMessage::raw_eval:
        if (is_main_thread()) {
          const Game& g = *m_shared.search_game;
          m_evaluation.reset(g.position());
          const Score eval = m_evaluation.evaluate(g.position());
          m_shared.final_score.store(eval);
        }
        (void)m_shared.started_barrier.arrive();
        break;
      }
    }
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::emergency_move(Line& pv) -> Score {
    // If we didn't complete depth 1 we have to scrounge up a move.

    // Try the TT first
    const auto tte = tt_load();
    if (m_root.is_legal(tte.move)) {
      pv.write(tte.move);
      return tte.score;
    }

    // Otherwise, rely on our move ordering to pick a move.
    MovePicker moves {m_sd, m_root, &m_search_stack[search_stack_offset], Move::none()};
    pv.write(moves.next());
    return 0;
  }

  template<eval::concepts::State Evaluation>
  template<typename Controls>
  auto Search<Evaluation>::search_root(const Controls& ctrl) -> void {
    Line last_pv {};
    Score last_score = score::none;
    i32 last_depth = -1;
    i32 last_seldepth = -1;

    const auto print_info = [&, this]() {
      m_shared.output->info(EngineOutput::Info {
        .depth = last_depth,
        .seldepth = last_seldepth,
        .score = last_score,
        .time = ctrl.elapsed(),
        .nodes = m_shared.total_nodes(),
        .pv = last_pv,
      });
    };

    m_evaluation.reset(m_root);

    m_root_moves.clear();
    for (const Move mv : generate_all_moves(m_root)) {
      m_root_moves.push_back(RootMove {
        .move = mv,
        .nodes = 0,
      });
    }

    if (m_root_moves.empty()) {
      last_pv.clear();
      last_score = m_root.is_in_check() ? score::mated(0) : 0;
      last_depth = 0;
      last_seldepth = 0;
    } else {
      i32 pv_last_unstable = 0;
      i32 score_last_unstable = 0;
      f64 best_move_changes = 0.0;

      for (i32 depth = 1; depth < max_depth; depth++) {
        m_seldepth = 0;

        Line pv {};
        Score alpha = -score::infinity;
        Score beta = score::infinity;
        Score delta = 18_z;
        Score score = score::none;

        if (depth >= 4) {
          alpha = last_score - delta;
          beta = last_score + delta;
        }

        i32 aspiration_reduction = 0;

        while (true) {
          m_search_stack = {};
          pv.clear();
          m_nmr_ply = std::nullopt;
          m_in_null_move_search = false;
          m_iid_iteration = 0;

          const i32 aspiration_depth = std::max(1, depth - aspiration_reduction);
          SearchStack* ss = &m_search_stack[search_stack_offset];
          score = search<NodeType::pv, true>(ctrl, m_root, pv, alpha, beta, ss, 0, aspiration_depth);

          if (score <= alpha) {
            aspiration_reduction = 0;
            beta = (alpha + beta) / 2;
            alpha = std::max(score - delta, -score::infinity);
          } else if (score >= beta) {
            aspiration_reduction = std::min(aspiration_reduction + 1, 3);
            beta = std::min(score + delta, score::infinity);
          } else {
            break;
          }

          delta += delta;

          if (m_shared.stopping)
            break;
        }

        if (m_shared.stopping)
          break;

        if (last_pv.first_move() != pv.first_move())
          pv_last_unstable = depth;
        if (std::abs(last_score - score) >= 30_z)
          score_last_unstable = depth;

        if (last_depth >= 1 && last_pv.first_move() != pv.first_move())
          best_move_changes += 1.0;

        last_score = score;
        last_pv = pv;
        last_depth = depth;
        last_seldepth = m_seldepth;

        if (is_main_thread()) {
          const f64 best_move_nodes = find_root_move(pv.first_move()).nodes;
          const f64 total_nodes = stats().nodes.load(std::memory_order_relaxed);

          const i32 pv_stability = depth - pv_last_unstable;
          const i32 score_stability = depth - score_last_unstable;

          const f64 best_move_instability = 1.0 + 2.2634_z * best_move_changes / static_cast<f64>(m_shared.thread_count);

          const f32 time_multiplier = std::max(2.0023_z - 1.6810_z * best_move_nodes / total_nodes, 0.5119_z) *
                                      std::max(1.0 - pv_stability * 0.0520_z, 0.6688_z) * std::max(1.0 - score_stability * 0.0471_z, 0.6960_z) *
                                      best_move_instability;

          best_move_changes *= 0.5;

          if (ctrl.check_soft_termination(stats(), depth, time_multiplier))
            break;
          print_info();
        }
      }
    }

    m_shared.stop();

    if (is_main_thread()) {
      if (last_pv.pv.empty() && !m_root_moves.empty()) {
        last_score = emergency_move(last_pv);
        last_depth = 0;
      }

      print_info();
      m_shared.output->bestmove(last_pv.pv.empty() ? Move::none() : last_pv.pv[0]);
    }
  }

  template<eval::concepts::State Evaluation>
  template<NodeType expected, bool is_root, typename Controls>
  auto
    Search<Evaluation>::search(const Controls& ctrl, const Position& position, Line& pv, Score alpha, Score beta, SearchStack* ss, i32 ply, i32 depth)
      -> Score {
    if (depth <= 0)
      return qsearch<expected>(ctrl, position, pv, alpha, beta, ss, ply);

    stats().nodes.fetch_add(1, std::memory_order_relaxed);
    if (!is_root && is_main_thread() && ctrl.check_hard_termination(stats())) [[unlikely]] {
      m_shared.stop();
      return 0;
    }

    m_seldepth = std::max(m_seldepth, ply + 1);

    ss->best_move = Move::none();

    // Draw Detection
    if (!is_root) {
      if (const auto score = draw::is_fifty_move_draw(position, ply))
        return *score;

      if (draw::is_repetition(position, m_hash_stack, m_hash_waterline))
        return 0;

      if (draw::is_insufficient_material(position, m_hash_stack.back()))
        return 0;
    }

    if (ply >= max_depth)
      return eval(position);

    // Mate distance pruning
    if (!is_root) {
      alpha = std::max(alpha, score::mated(ply));
      beta = std::min(beta, score::mating(ply + 1));
      if (alpha >= beta)
        return alpha;
    }

    const bool excluded = ss->excluded.is_some();
    const bool is_in_check = position.is_in_check();
    const Color stm = position.stm();
    const Bitboard enemy_threatened = position.attack_table(!stm).bitboard_any();

    const tt::LookupResult tte = tt_load();
    Move hint_move = tte.move;

    // Transposition Table Cutoffs
    if (expected != NodeType::pv && !excluded && tte.is_some() && tte.depth >= depth && [&] {
          switch (tte.bound.raw) {
          case NodeType::none:
            return false;
          case NodeType::cut:
            return tte.score >= beta;
          case NodeType::pv:
            return true;
          case NodeType::all:
            return tte.score <= alpha;
          }
        }()) {
      return tte.score;
    }

    const Score raw_static_eval = [&, this] {
      if (is_in_check)
        return score::none;
      if (ss->raw_static_eval != score::none)
        return ss->raw_static_eval;
      if (tte.is_some() && tte.raw_eval != score::none)
        return tte.raw_eval;
      return eval(position);
    }();
    ss->raw_static_eval = raw_static_eval;

    const auto [correction, static_eval] = [&, this] -> std::tuple<std::optional<i32>, Score> {
      if (is_in_check)
        return {std::nullopt, score::none};

      const i32 correction = eval_correction(position);
      const Score static_eval = correct_eval(position, raw_static_eval, correction);
      return {correction, static_eval};
    }();
    ss->static_eval = static_eval;

    const bool improving = is_in_check                       ? false :
                           ss[-2].static_eval != score::none ? static_eval > ss[-2].static_eval :
                           ss[-4].static_eval != score::none ? static_eval > ss[-4].static_eval :
                                                               false;

    if (expected != NodeType::pv && !is_in_check && !excluded) {
      // Hindsight extension
      if (depth <= 20 && ss[-1].reduction >= 4 && ss[-1].static_eval != score::none && static_eval <= -ss[-1].static_eval) {
        depth++;
      }

      // Reverse Futility Pruning
      if (depth <= 15 && static_eval - 60_z * depth - 4_z * depth * depth >= beta) {
        return static_eval;
      }

      // Razoring
      if (depth <= 4 && static_eval + 525_z * depth < alpha) {
        const Score razor_score = qsearch<expected.narrow()>(ctrl, position, pv, alpha, beta, ss, ply);
        if (razor_score <= alpha) {
          return razor_score;
        }
      }

      // Null move reductions
      const bool only_pawns = position.has_only<PieceType::k, PieceType::p>(stm);
      if (depth >= 4 && !m_in_null_move_search && m_nmr_ply != ply && !only_pawns && ss[-1].move.is_some() && static_eval >= beta) {
        const i32 reduction = (5008_z + depth * 344_z + improving * 733_z) / 1024;

        const Position null_position = make_null_move(ss, position);
        m_in_null_move_search = true;
        const Score null_score = -search<expected.next()>(ctrl, null_position, pv, -beta, -beta + 1, ss + 1, ply + 1, depth - reduction);
        m_in_null_move_search = false;
        unmake_move(ss);

        if (m_shared.stopping)
          return 0;

        if (null_score >= beta) {
          if (m_nmr_ply.has_value()) {
            return null_score;
          } else {
            const i32 reduced_depth = std::min(std::max(tte.depth + 1, depth / 2), depth - reduction);
            m_nmr_ply = ply;
            const Score score = search<expected>(ctrl, position, pv, alpha, beta, ss, ply, reduced_depth);
            m_nmr_ply = std::nullopt;
            if (score >= beta)
              return score;
          }
        }
      }
    }

    // TT Probcut
    const Score probcut_beta = beta + 389_z;
    if (!is_root && expected == NodeType::all && tte.bound == NodeType::cut && !excluded && hint_move.is_noisy() && tte.depth >= depth - 3 &&
        tte.score >= probcut_beta && !score::is_theoretical(beta) && !score::is_theoretical(tte.score)) {
      return probcut_beta;
    }

    // Internal iterative deepening
    if (!is_root && expected == NodeType::pv && depth >= 8 && hint_move.is_none() && !excluded) {
      const i32 iid_depth = (801_z * depth - 1597_z) / 1024;

      m_iid_iteration++;
      search<NodeType::pv>(ctrl, position, pv, alpha, beta, ss, ply, iid_depth);
      m_iid_iteration--;

      hint_move = ss->best_move;

      const auto iid_tte = tt_load();
      if (m_iid_iteration > 0 && iid_tte.depth >= depth)
        return iid_tte.score;
    }

    // Internal iterative reductions
    if (!is_root && expected.is_pv_or_cut() && depth >= 5 && hint_move.is_none() && !excluded) {
      depth--;
    }

    // Hint move legality check
    if (!position.is_legal(hint_move)) {
      hint_move = Move::none();
    }

    // Singular Extensions
    i32 extension = 0;
    if (!is_root && depth >= 7 && hint_move.is_some() && !excluded && tte.depth >= depth - 3 && tte.bound.is_pv_or_cut()) {
      const Score singular_beta = std::max(score::min_score, tte.score - 2 * depth);
      const i32 singular_depth = depth / 2;

      ss->excluded = hint_move;
      const Score singular_score = search<expected.narrow()>(ctrl, position, pv, singular_beta - 1, singular_beta, ss, ply, singular_depth);
      ss->excluded = Move::none();

      // Multicut
      if (singular_score >= singular_beta && singular_beta >= beta) {
        return singular_beta;
      }

      if (singular_score < singular_beta) {
        // Single extension
        extension = 1;
        // Double extension
        extension += expected != NodeType::pv && singular_score <= singular_beta - 20_z;
        // Triple extension
        extension += expected != NodeType::pv && singular_score <= singular_beta - 131_z;
      }
      // Negative extension
      else if (expected == NodeType::cut) {
        extension = -2;
      } else if (tte.score <= alpha) {
        extension = -1;
      }
    }

    MovePicker moves {m_sd, position, ss, hint_move};

    MoveList fail_low_quiets;
    MoveList fail_low_noisies;

    Score best_score = score::none;
    Move best_move = Move::none();
    NodeType actual_node_type = NodeType::all;
    u32 searched_moves = 0;

    ss->best_move = Move::none();

    for (Move mv = moves.next(); mv.is_some(); mv = moves.next()) {
      if (mv == ss->excluded)
        continue;

      const i32 history = [&] {
        const PieceType ptype = position.ptype_at(mv.from());

        i32 history = 0;
        if (!mv.is_noisy()) {
          history += m_sd.quiet_history.get(stm, enemy_threatened, mv);
          for (i32 i : {1, 2})
            if (ss[-i].conthist)
              history += ss[-i].conthist->get(stm, ptype, mv);
        }
        return history;
      }();

      if (!score::is_loss(best_score) && !is_in_check && !is_root) {
        // Late Move Pruning
        if (!mv.is_noisy() && searched_moves >= i64 {4484_z + 1005_z * depth * depth} *
                                                  (552_z + 531_z * improving + 362_z * (expected == NodeType::pv)) / (1024 * 1024)) {
          moves.skip_quiet();
          continue;
        }

        // Futility Pruning
        if (!mv.is_noisy() && depth <= 6 && std::abs(alpha) < 2000 && static_eval + 287_z + depth * 101_z <= alpha) {
          moves.skip_quiet();
          continue;
        }

        // History Pruning
        if (!mv.is_noisy() && depth <= 4 && history < -1022_z * depth * depth) {
          moves.skip_quiet();
          continue;
        }

        // Quiet SEE Pruning
        if (!mv.is_noisy() && depth <= 11 && !see::see(position, mv, 34_z - 45_z * depth - 38_z * history / 1024)) {
          continue;
        }

        // Noisy SEE Pruning
        if (mv.is_noisy() && depth <= 11 && !see::see(position, mv, -78_z * depth)) {
          continue;
        }
      }

      searched_moves++;

      const u64 nodes_before_move = stats().nodes.load(std::memory_order_relaxed);

      const Position child_position = make_move(ss, position, mv);
      rose_defer {
        unmake_move(ss);
      };

      const i32 new_depth = depth + (mv == hint_move ? extension : 0) - 1;
      Line child_pv {};
      Score score = score::none;

      // Late Move Reductions
      if (depth >= 3 && searched_moves > 2) {
        const i32 log2_depth = std::bit_width(static_cast<u32>(depth)) - 1;
        const i32 log2_searched_moves = std::bit_width(static_cast<u32>(searched_moves)) - 1;

        i32 reduction;

        if (mv.is_noisy()) {
          reduction = 1032_z + 170_z * log2_depth * log2_searched_moves;
        } else {
          reduction = 2290_z + 186_z * log2_depth * log2_searched_moves;
        }
        reduction -= 967_z * (expected == NodeType::pv);
        reduction -= 146_z * history / 1024;
        reduction += 961_z * (expected == NodeType::cut);
        reduction -= 871_z * child_position.is_in_check();

        const i32 lmr_depth = std::min(std::max(new_depth - reduction / 1024, 0), new_depth) + (expected == NodeType::pv);

        ss->reduction = new_depth - lmr_depth;
        score = -search<expected.next()>(ctrl, child_position, child_pv, -alpha - 1, -alpha, ss + 1, ply + 1, lmr_depth);
        ss->reduction = 0;

        if (score > alpha && lmr_depth < new_depth) {
          i32 research_depth = new_depth;
          if (!is_root) {
            research_depth += score > best_score + 64_z;
          }

          score = -search<expected.next()>(ctrl, child_position, child_pv, -alpha - 1, -alpha, ss + 1, ply + 1, research_depth);

          // Post-LMR continuation history update
          if (!mv.is_noisy() && (score <= alpha || score >= beta)) {
            const i32 cont_bonus = std::min(168_z * depth - 70_z, 1522_z);
            const i32 cont_malus = std::min(78_z * depth - 27_z, 1131_z);

            for (i32 i : conthists_indexes)
              if (ss[-i].conthist)
                ss[-i].conthist->update(stm, position.ptype_at(mv.from()), mv, score <= alpha ? -cont_malus : cont_bonus);
          }
        }
      }
      // PVS Scout Search
      else if (expected != NodeType::pv || searched_moves > 1) {
        score = -search<expected.next()>(ctrl, child_position, child_pv, -alpha - 1, -alpha, ss + 1, ply + 1, new_depth);
      }
      // PVS Full Window Search
      if (expected == NodeType::pv && (searched_moves == 1 || score > alpha)) {
        score = -search<NodeType::pv>(ctrl, child_position, child_pv, -beta, -alpha, ss + 1, ply + 1, new_depth);
      }

      if (m_shared.stopping)
        return 0;

      if (is_root) {
        RootMove& root_move = find_root_move(mv);

        const u64 move_nodes = stats().nodes.load(std::memory_order_relaxed) - nodes_before_move;
        root_move.nodes += move_nodes;
      }

      if (score > best_score) {
        best_score = score;

        if (score > alpha) {
          actual_node_type = NodeType::pv;
          alpha = score;
          ss->best_move = best_move = mv;

          if constexpr (expected == NodeType::pv)
            pv.write(mv, std::move(child_pv));

          if (score >= beta) {
            actual_node_type = NodeType::cut;
            break;
          }
        }
      }

      if (mv != best_move) {
        if (mv.is_noisy()) {
          fail_low_noisies.push_back(mv);
        } else {
          fail_low_quiets.push_back(mv);
        }
      }
    }

    if (best_score == score::none) {
      if (excluded)
        return score::min_score;
      return position.is_in_check() ? score::mated(ply) : 0;
    }

    if (best_move.is_some()) {
      const i32 noisy_bonus = std::min(150_z * depth - 72_z, 1622_z);
      const i32 noisy_malus = std::min(67_z * depth - 26_z, 902_z);

      const i32 quiet_bonus = std::min(143_z * depth - 91_z, 1674_z);
      const i32 quiet_malus = std::min(86_z * depth - 27_z, 930_z);

      const i32 cont_bonus = std::min(118_z * depth - 72_z, 1531_z);
      const i32 cont_malus = std::min(107_z * depth - 34_z, 1088_z);

      if (best_move.is_noisy()) {
        m_sd.noisy_history.update(stm, position.ptype_at(best_move.from()), best_move, noisy_bonus);
        for (const Move noisy : fail_low_noisies) {
          m_sd.noisy_history.update(stm, position.ptype_at(noisy.from()), noisy, -noisy_malus);
        }
      } else {
        m_sd.quiet_history.update(stm, enemy_threatened, best_move, quiet_bonus);
        for (i32 i : conthists_indexes)
          if (ss[-i].conthist)
            ss[-i].conthist->update(stm, position.ptype_at(best_move.from()), best_move, cont_bonus);
        for (const Move quiet : fail_low_quiets) {
          m_sd.quiet_history.update(stm, enemy_threatened, quiet, -quiet_malus);
          for (i32 i : conthists_indexes)
            if (ss[-i].conthist)
              ss[-i].conthist->update(stm, position.ptype_at(quiet.from()), quiet, -cont_malus);
        }
      }
    }

    if (!excluded) {
      if (!is_in_check && !best_move.is_noisy() && [&] {
            switch (actual_node_type.raw) {
            case NodeType::pv:
              return true;
            case NodeType::all:
              return best_score < static_eval;
            case NodeType::cut:
              return best_score > static_eval;
            case NodeType::none:
              return false;
            }
          }()) {
        const i32 bonus = std::clamp((best_score - static_eval) * depth * 256_z / 1024, -2048_z, 1024_z);
        m_sd.pawn_correction_history.update(stm, m_hash_stack.back().pawn(), bonus);
        m_sd.non_pawn_correction_history[Color::white].update(stm, m_hash_stack.back().non_pawn(Color::white), bonus);
        m_sd.non_pawn_correction_history[Color::black].update(stm, m_hash_stack.back().non_pawn(Color::black), bonus);
        m_sd.continuation_correction_history.update(stm, sequence_hash(2), bonus);
        m_sd.continuation_correction_history.update(stm, move_hash(1) ^ move_hash(3), bonus);
      }

      tt_store(tt::LookupResult {
        .depth = depth,
        .bound = actual_node_type,
        .score = best_score,
        .raw_eval = raw_static_eval,
        .move = best_move,
      });
    }

    return best_score;
  }

  template<eval::concepts::State Evaluation>
  template<NodeType leaf_expected, typename Controls>
  auto Search<Evaluation>::qsearch(const Controls& ctrl, const Position& position, Line& pv, Score alpha, Score beta, SearchStack* ss, i32 ply)
    -> Score {
    stats().nodes.fetch_add(1, std::memory_order_relaxed);
    if (is_main_thread() && ctrl.check_hard_termination(stats())) [[unlikely]] {
      m_shared.stop();
      return 0;
    }

    ss->best_move = Move::none();

    // Draw Detection
    {
      if (const auto score = draw::is_fifty_move_draw(position, ply))
        return *score;

      if (draw::is_repetition(position, m_hash_stack, m_hash_waterline))
        return 0;

      if (draw::is_insufficient_material(position, m_hash_stack.back()))
        return 0;
    }

    if (ply >= max_depth)
      return eval(position);

    // Mate distance pruning
    {
      alpha = std::max(alpha, score::mated(ply));
      beta = std::min(beta, score::mating(ply + 1));
      if (alpha >= beta)
        return alpha;
    }

    const bool is_in_check = position.is_in_check();
    const Color stm = position.stm();

    const tt::LookupResult tte = tt_load();

    // Transposition Table Cutoffs
    if (leaf_expected != NodeType::pv && tte.is_some() && [&] {
          switch (tte.bound.raw) {
          case NodeType::none:
            return false;
          case NodeType::cut:
            return tte.score >= beta;
          case NodeType::pv:
            return true;
          case NodeType::all:
            return tte.score <= alpha;
          }
        }()) {
      return tte.score;
    }

    const Score raw_static_eval = [&, this] {
      if (is_in_check)
        return score::none;
      if (ss->raw_static_eval != score::none)
        return ss->raw_static_eval;
      if (tte.is_some() && tte.raw_eval != score::none)
        return tte.raw_eval;
      return eval(position);
    }();
    ss->raw_static_eval = raw_static_eval;

    const auto [correction, static_eval] = [&, this] -> std::tuple<std::optional<i32>, Score> {
      if (is_in_check)
        return {std::nullopt, score::none};

      const i32 correction = eval_correction(position);
      const Score static_eval = correct_eval(position, raw_static_eval, correction);
      return {correction, static_eval};
    }();
    ss->static_eval = static_eval;

    Score best_score = is_in_check ? score::mated(ply) : static_eval;

    // Standpat
    if (best_score >= beta) {
      return best_score;
    }
    alpha = std::max(alpha, best_score);

    MovePicker moves {m_sd, position, ss, Move::none()};
    if (!is_in_check)
      moves.skip_quiet();

    Move best_move = Move::none();
    NodeType actual_node_type = NodeType::all;

    ss->best_move = Move::none();

    for (Move mv = moves.next(); mv.is_some(); mv = moves.next()) {
      if (!score::is_loss(best_score) && !is_in_check) {
        // QS SEE Pruning
        if (!see::see(position, mv, 0))
          continue;

        // QS Futility Pruning
        const Score futility = static_eval + 182_z;
        if (futility <= alpha && !see::see(position, mv, 1)) {
          best_score = std::max(best_score, futility);
          continue;
        }
      }

      const Position child_position = make_move(ss, position, mv);
      rose_defer {
        unmake_move(ss);
      };

      Line child_pv {};
      const Score score = -qsearch<leaf_expected>(ctrl, child_position, child_pv, -beta, -alpha, ss + 1, ply + 1);

      if (m_shared.stopping)
        return 0;

      if (score > best_score) {
        best_score = score;

        if (score > alpha) {
          actual_node_type = NodeType::pv;
          alpha = score;
          ss->best_move = best_move = mv;
          if constexpr (leaf_expected == NodeType::pv)
            pv.write(mv, std::move(child_pv));

          if (score >= beta) {
            actual_node_type = NodeType::cut;
            break;
          }
        }
      }

      // Limit evasions
      if (is_in_check && !score::is_loss(best_score))
        moves.skip_quiet();
    }

    tt_store(tt::LookupResult {
      .depth = 0,
      .bound = actual_node_type,
      .score = best_score,
      .raw_eval = raw_static_eval,
      .move = best_move,
    });

    return best_score;
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::eval(const Position& position) -> Score {
    const Score base_eval = m_evaluation.evaluate(position);
    const i32 phase = 16_z * position.piece_count<PieceType::n>() + 18_z * position.piece_count<PieceType::b>() +
                      24_z * position.piece_count<PieceType::r>() + 33_z * position.piece_count<PieceType::q>();
    return base_eval * (906_z + phase) / 1024;
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::eval_correction(const Position& position) -> i32 {
    return m_sd.pawn_correction_history.get(position.stm(), m_hash_stack.back().pawn()) +
           m_sd.non_pawn_correction_history[Color::white].get(position.stm(), m_hash_stack.back().non_pawn(Color::white)) +
           m_sd.non_pawn_correction_history[Color::black].get(position.stm(), m_hash_stack.back().non_pawn(Color::black)) +
           m_sd.continuation_correction_history.get(position.stm(), sequence_hash(2)) +
           m_sd.continuation_correction_history.get(position.stm(), move_hash(1) ^ move_hash(3));
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::correct_eval(const Position& position, Score raw_static_eval, i32 correction) -> Score {
    return score::clamp_normal(raw_static_eval + correction * 16_z / 1024);
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::move_hash(i32 offset) -> u64 {
    rose_assert(offset > 0);
    const usize index0 = std::max<i32>(static_cast<i32>(m_hash_stack.size()) - 1 - offset, 0);
    const usize index1 = std::max<i32>(static_cast<i32>(m_hash_stack.size()) - offset, 0);
    return m_hash_stack[index0].full() ^ m_hash_stack[index1].full();
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::sequence_hash(i32 offset) -> u64 {
    const usize index = std::max<i32>(static_cast<i32>(m_hash_stack.size()) - 1 - offset, 0);
    return m_hash_stack[index].full() ^ m_hash_stack.back().full();
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::tt_load() -> tt::LookupResult {
    rose_assert(m_hash_stack.size() > m_hash_waterline);
    const i32 ply = static_cast<i32>(m_hash_stack.size() - 1 - m_hash_waterline);
    return m_shared.transposition_table.load(m_hash_stack.back().full(), ply);
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::tt_store(tt::LookupResult lr) -> void {
    rose_assert(m_hash_stack.size() > m_hash_waterline);
    const i32 ply = static_cast<i32>(m_hash_stack.size() - 1 - m_hash_waterline);
    m_shared.transposition_table.store(m_hash_stack.back().full(), ply, lr);
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::make_move(SearchStack* ss, const Position& position, Move mv) -> Position {
    m_evaluation.push();
    m_hash_stack.push_back(position.hashes_after(m_hash_stack.back(), mv));
    m_shared.transposition_table.prefetch(m_hash_stack.back().full());
    const Position child_position = position.move(mv, m_evaluation.observer());
    ss->move = mv;
    ss->conthist = m_sd.continuation_history.get_subtable(!child_position.stm(), child_position.ptype_at(mv.to()), mv);
    ss[1].raw_static_eval = score::none;
    ss[1].static_eval = score::none;
    return child_position;
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::make_null_move(SearchStack* ss, const Position& position) -> Position {
    m_evaluation.push();
    m_hash_stack.push_back(position.hashes_after_null_move(m_hash_stack.back()));
    m_shared.transposition_table.prefetch(m_hash_stack.back().full());
    const Position child_position = position.null_move();
    ss->move = Move::none();
    ss->conthist = nullptr;
    ss[1].raw_static_eval = score::none;
    ss[1].static_eval = score::none;
    return child_position;
  }

  template<eval::concepts::State Evaluation>
  auto Search<Evaluation>::unmake_move(SearchStack* ss) -> void {
    m_evaluation.pop();
    m_hash_stack.pop_back();
    ss->move = Move::none();
    ss->conthist = nullptr;
    ss[1].raw_static_eval = score::none;
    ss[1].static_eval = score::none;
  }

#define rose_search_template(e, T) template struct Search<eval::nnue::T::State>;
  rose_for_each_arch(rose_search_template);

}  // namespace rose
