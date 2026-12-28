#pragma once

#include "rose/common.hpp"
#include "rose/engine_output.hpp"
#include "rose/move.hpp"
#include "rose/score.hpp"

#include <chrono>
#include <cstdio>
#include <fmt/format.h>

namespace rose {

  template<class Interface>
  struct EngineOutputXboard : public EngineOutput {
  private:
    MoveFormat format;
    Interface& interface;

  public:
    EngineOutputXboard(Interface& interface, MoveFormat format) :
        interface(interface),
        format(format) {
    }

    virtual ~EngineOutputXboard() = default;

    auto info(EngineOutput::Info args) -> void override {
      const auto time_cs = time::cast<time::Centiseconds>(args.time);
      fmt::print("{} {} {} {}\t{}\n",
                 args.depth,
                 score::xboard_format(args.score),
                 time_cs.count(),  // centiseconds
                 args.nodes,
                 args.pv.to_string(format));
      std::fflush(stdout);
    }

    auto bestmove(Move m) -> void override {
      if (m.is_some())
        interface.xboard_engine_moved(m);
      fmt::print("move {}\n", m.to_string(format));
      std::fflush(stdout);
    }

    auto complain_about_tt_resize(time::Duration lost_time) -> void override {
      fmt::print("# No new before go; {} ms lost to memory initialization\n", time::cast<std::chrono::milliseconds>(lost_time).count());
      std::fflush(stdout);
    }
  };

}  // namespace rose
