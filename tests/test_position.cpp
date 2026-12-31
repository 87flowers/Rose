#include "rose/common.hpp"
#include "rose/position.hpp"
#include "rose/util/assert.hpp"
#include "rose/viri.hpp"

#include <fmt/format.h>
#include <string_view>
#include <tuple>
#include <vector>

using namespace rose;

auto roundtrip_classical() -> void {
  const std::vector<std::string_view> cases {{
    "7r/3r1p1p/6p1/1p6/2B5/5PP1/1Q5P/1K1k4 b - - 0 38",
    "r3k2r/pp1bnpbp/1q3np1/3p4/3N1P2/1PP1Q2P/P1B3P1/RNB1K2R b KQkq - 5 15",
    "8/5p2/1kn1r1n1/1p1pP3/6K1/8/4R3/5R2 b - - 9 60",
    "rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3",
    "r1bR1bnr/4p3/n4p2/1p1P3k/1p1pP2P/N7/P7/R1BQKBNR b KQ e3 0 17",
    "k7/8/8/3pP3/4K3/8/8/8 w - d6 0 1",
    "4k3/8/8/3p4/8/8/8/4K3 w - d6 0 1",
  }};
  for (std::string_view fen : cases) {
    const Position position = Position::parse(fen).value();
    const std::string result = position.to_string(MoveFormat::classical);
    rose_assert(result == fen, "{} != {}", fen, result);
  }
}

auto roundtrip_dfrc() -> void {
  const std::vector<std::string_view> cases {{
    "2r1kr2/8/8/8/8/8/8/1R2K1R1 w GBfc - 0 1",
    "rkr5/8/8/8/8/8/8/5RKR w HFca - 0 1",
    "2r3kr/8/8/8/8/8/8/2KRR3 w h - 3 2",
    "5rkr/8/8/8/8/8/8/RKR5 w CAhf - 0 1",
    "3rkr2/8/8/8/8/8/8/R3K2R w HAfd - 0 1",
    "4k3/8/8/8/8/8/8/4KR2 w F - 0 1",
    "4kr2/8/8/8/8/8/8/4K3 w f - 0 1",
    "4k3/8/8/8/8/8/8/2R1K3 w C - 0 1",
    "2r1k3/8/8/8/8/8/8/4K3 w c - 0 1",
  }};
  for (std::string_view fen : cases) {
    const Position position = Position::parse(fen).value();
    const std::string result = position.to_string(MoveFormat::frc);
    rose_assert(result == fen, "{} != {}", fen, result);
  }
}

auto frc_index() -> void {
  const std::vector<std::tuple<usize, std::string_view>> cases {{
    {0, "bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w HFhf - 0 1"},
    {3, "bqnnrkrb/pppppppp/8/8/8/8/PPPPPPPP/BQNNRKRB w GEge - 0 1"},
    {193, "bqnbrknr/pppppppp/8/8/8/8/PPPPPPPP/BQNBRKNR w HEhe - 0 1"},
    {329, "nrqbbkrn/pppppppp/8/8/8/8/PPPPPPPP/NRQBBKRN w GBgb - 0 1"},
    {480, "bbqrnknr/pppppppp/8/8/8/8/PPPPPPPP/BBQRNKNR w HDhd - 0 1"},
    {863, "rknrnqbb/pppppppp/8/8/8/8/PPPPPPPP/RKNRNQBB w DAda - 0 1"},
    {959, "rkrnnqbb/pppppppp/8/8/8/8/PPPPPPPP/RKRNNQBB w CAca - 0 1"},
  }};
  for (auto [index, fen] : cases) {
    const Position position = Position::frcstartpos(index);
    const std::string result = position.to_string(MoveFormat::frc);
    rose_assert(result == fen, "{} != {}", fen, result);
  }
}

auto roundtrip_viri() -> void {
  const std::vector<std::string_view> cases {{
    "7r/3r1p1p/6p1/1p6/2B5/5PP1/1Q5P/1K1k4 b - - 0 38",
    "r3k2r/pp1bnpbp/1q3np1/3p4/3N1P2/1PP1Q2P/P1B3P1/RNB1K2R b HAha - 5 15",
    "8/5p2/1kn1r1n1/1p1pP3/6K1/8/4R3/5R2 b - - 9 60",
    "rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w HAha f6 0 3",
    "2r1kr2/8/8/8/8/8/8/1R2K1R1 w GBfc - 0 1",
    "rkr5/8/8/8/8/8/8/5RKR w HFca - 0 1",
    "2r3kr/8/8/8/8/8/8/2KRR3 w h - 3 2",
    "5rkr/8/8/8/8/8/8/RKR5 w CAhf - 0 1",
    "3rkr2/8/8/8/8/8/8/R3K2R w HAfd - 0 1",
    "4k3/8/8/8/8/8/8/4KR2 w F - 0 1",
    "4kr2/8/8/8/8/8/8/4K3 w f - 0 1",
    "4k3/8/8/8/8/8/8/2R1K3 w C - 0 1",
    "2r1k3/8/8/8/8/8/8/4K3 w c - 0 1",
    "bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w HFhf - 0 1",
    "bqnnrkrb/pppppppp/8/8/8/8/PPPPPPPP/BQNNRKRB w GEge - 0 1",
    "bqnbrknr/pppppppp/8/8/8/8/PPPPPPPP/BQNBRKNR w HEhe - 0 1",
    "nrqbbkrn/pppppppp/8/8/8/8/PPPPPPPP/NRQBBKRN w GBgb - 0 1",
    "bbqrnknr/pppppppp/8/8/8/8/PPPPPPPP/BBQRNKNR w HDhd - 0 1",
    "rknrnqbb/pppppppp/8/8/8/8/PPPPPPPP/RKNRNQBB w DAda - 0 1",
    "rkrnnqbb/pppppppp/8/8/8/8/PPPPPPPP/RKRNNQBB w CAca - 0 1",
  }};
  for (std::string_view fen : cases) {
    const Position position = Position::parse(fen).value();
    const viri::PackedBoard packed = position.to_viri(viri::GameResult::draw);
    const Position unpacked = Position::unpack(packed).value();
    const std::string result = unpacked.to_string(MoveFormat::frc);
    rose_assert(result == fen, "{} != {}", fen, result);
  }
}

auto invalid_fens() -> void {
  const std::vector<std::tuple<std::string_view, ParseError>> cases {{
    {"4k3/8/3P4/3pP3/8/8/8/4K3 w - d6 0 1", ParseError::invalid_enpassant_field},
    {"4k3/8/8/8/8/8/3P4/4K3 w - e3 0 1", ParseError::invalid_enpassant_field},
    {"4k3/8/8/3P4/8/8/8/4K3 w - e6 0 1", ParseError::invalid_enpassant_field},
    {"k7/8/8/3p2Pp/4K3/8/8/8 w - h6 0 1", ParseError::invalid_enpassant_field},
    {"P7/7k/8/8/8/8/8/K7 w - - 0 1", ParseError::invalid_board},
    {"r4rk1/1Bp1qppp/2np1n2/1pb1p1B1/4P1b1/P1NP1N2/1PP1QPPP/R4RK1 b - b6 1 11", ParseError::invalid_enpassant_field},
    {"8/8/8/8/8/8/8/K7 w - - 0 1", ParseError::invalid_board},
    {"k3r3/8/8/3p4/4K3/8/8/8 w - d6 0 1", ParseError::invalid_enpassant_field},
    {"rnbqkbnr//pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", ParseError::invalid_char},
    {"8K/7k/8/8/8/8/8/8 w - - 0 1", ParseError::invalid_board},
  }};
  for (const auto [fen, err] : cases) {
    const auto result = Position::parse(fen);
    rose_assert(result == std::unexpected(err), "?? {}", fen);
  }
}

auto main() -> int {
  roundtrip_classical();
  roundtrip_dfrc();
  frc_index();
  roundtrip_viri();
  invalid_fens();
  return 0;
}
