#include "rose/move.hpp"
#include "rose/position.hpp"
#include "rose/util/assert.hpp"

#include <fmt/format.h>
#include <string_view>
#include <tuple>
#include <vector>

using namespace rose;

auto castling() -> void {
  const std::vector<std::tuple<std::string_view, std::string_view, MoveFormat, bool>> cases {{
    {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1", MoveFormat::classical, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1c1", MoveFormat::classical, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1c2", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g2", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R w - - 0 1", "e1c1", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R w - - 0 1", "e1g1", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R w Kq - 0 1", "e1c1", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R w Kq - 0 1", "e1g1", MoveFormat::classical, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R w Qk - 0 1", "e1c1", MoveFormat::classical, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R w Qk - 0 1", "e1g1", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", "e8g8", MoveFormat::classical, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", "e8c8", MoveFormat::classical, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", "e8c7", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R b - - 0 1", "e8c8", MoveFormat::classical, false},
    {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1h1", MoveFormat::frc, true},
    {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1a1", MoveFormat::frc, true},
    {"r2k3r/8/8/8/8/8/8/R2K3R w KQkq - 0 1", "d1h1", MoveFormat::frc, true},
    {"r2k3r/8/8/8/8/8/8/R2K3R w KQkq - 0 1", "d1a1", MoveFormat::frc, true},
    {"r2k3r/8/8/8/8/8/8/R2K3R b KQkq - 0 1", "d8h8", MoveFormat::frc, true},
    {"r2k3r/8/8/8/8/8/8/R2K3R b KQkq - 0 1", "d8a8", MoveFormat::frc, true},
  }};

  for (const auto [fen, move, format, expected_legal] : cases) {
    fmt::print("{} {}\n", fen, move);

    const Position position = Position::parse(fen).value();
    const auto m = Move::parse(move, format, position);
    rose_assert(m);
    rose_assert(position.is_legal(*m) == expected_legal);
  }
}

auto main() -> int {
  castling();
  return 0;
}
