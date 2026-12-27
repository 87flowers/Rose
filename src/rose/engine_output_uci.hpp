#pragma once

#include "rose/common.hpp"
#include "rose/engine_output.hpp"
#include "rose/move.hpp"
#include "rose/score.hpp"

#include <chrono>
#include <cstdio>
#include <fmt/format.h>

namespace rose {

  struct EngineOutputUci : public EngineOutput {
  private:
    MoveFormat format;

  public:
    EngineOutputUci(MoveFormat format) :
        format(format) {
    }

    virtual ~EngineOutputUci() = default;

    auto info(EngineOutput::Info args) -> void override {
      const auto time_ms = time::cast<time::Milliseconds>(args.time);
      const u64 nps = time::nps<u64>(args.nodes, args.time);
      fmt::print("info depth {} seldepth {} score {} time {} nodes {} nps {} pv {}\n",
                 args.depth,
                 args.seldepth,
                 score::uci_format(args.score),
                 time_ms.count(),
                 args.nodes,
                 nps,
                 args.pv.to_string(format));
      std::fflush(stdout);
    }

    auto bestmove(Move m) -> void override {
      fmt::print("bestmove {}\n", m.to_string(format));
      std::fflush(stdout);
    }

    auto complain_about_tt_resize(time::Duration lost_time) -> void override {
      fmt::print("info string No isready or ucinewgame before go; {} ms lost to Hash initialization\n",
                 time::cast<std::chrono::milliseconds>(lost_time).count());
      std::fflush(stdout);
    }
  };

}  // namespace rose
