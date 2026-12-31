#pragma once

#include "rose/bitboard.hpp"
#include "rose/common.hpp"
#include "rose/rook_info.hpp"
#include "rose/square.hpp"
#include "rose/util/assert.hpp"

#include <utility>

// viriformat encoding / decoding
namespace rose::viri {

  enum class Piece {
    white_pawn = 0,
    white_knight = 1,
    white_bishop = 2,
    white_rook = 3,
    white_queen = 4,
    white_king = 5,
    white_unmoved_rook = 6,
    black_pawn = 8 + 0,
    black_knight = 8 + 1,
    black_bishop = 8 + 2,
    black_rook = 8 + 3,
    black_queen = 8 + 4,
    black_king = 8 + 5,
    black_unmoved_rook = 8 + 6,
  };

  inline auto piece_color(Piece p) -> Color {
    return static_cast<Color::Underlying>(static_cast<u8>(p) >> 3);
  }

  inline auto piece_type(Piece p) -> PieceType {
    switch (p) {
    case Piece::white_pawn:
    case Piece::black_pawn:
      return PieceType::p;
    case Piece::white_knight:
    case Piece::black_knight:
      return PieceType::n;
    case Piece::white_bishop:
    case Piece::black_bishop:
      return PieceType::b;
    case Piece::white_rook:
    case Piece::black_rook:
      return PieceType::r;
    case Piece::white_queen:
    case Piece::black_queen:
      return PieceType::q;
    case Piece::white_king:
    case Piece::black_king:
      return PieceType::k;
    case Piece::white_unmoved_rook:
    case Piece::black_unmoved_rook:
      return PieceType::r;
    }
    return PieceType::none;
  }

  inline auto to_piece(Color c, PieceType pt, Square sq, const RookInfo& rook_info) -> Piece {
    u8 underlying = [&] {
      switch (pt.raw) {
      case PieceType::p:
        return 0;
      case PieceType::n:
        return 1;
      case PieceType::b:
        return 2;
      case PieceType::r:
        return rook_info.has(sq) ? 6 : 3;
      case PieceType::q:
        return 4;
      case PieceType::k:
        return 5;
      default:
        rose_assert(false, "invalid piece type {}", pt);
        return 0;
      }
    }();

    if (c == Color::black)
      underlying |= 8;

    return static_cast<Piece>(underlying);
  }

  enum class GameResult : u8 {
    black_win = 0,
    draw = 1,
    white_win = 2,
  };

  struct PackedBoard {
    Bitboard occupied;
    std::array<u8, 16> packed_piece_list;
    u8 stm_ep;
    u8 fifty_move_clock;
    u16 full_move_counter;
    i16 score;
    GameResult result;
    u8 padding;

    auto piece_list() const -> std::array<Piece, 32> {
      std::array<Piece, 32> piece_list;
      for (usize i = 0; i < 32; i += 2) {
        piece_list[i + 0] = static_cast<Piece>((packed_piece_list[i / 2] >> 0) & 0xF);
        piece_list[i + 1] = static_cast<Piece>((packed_piece_list[i / 2] >> 4) & 0xF);
      }
      return piece_list;
    }

    auto stm() const -> Color {
      return static_cast<Color::Underlying>(stm_ep >> 7);
    }

    auto ep() const -> Square {
      const auto index = narrow_cast<u8>(stm_ep & 0x7F);
      rose_assert(index <= 64);
      if (index == 64)
        return Square::invalid();
      return Square {index};
    }
  };

  static_assert(sizeof(PackedBoard) == 32 * sizeof(u8));

  enum class MoveType {
    normal = 0,
    en_passant = 1,
    castling = 2,
    promotion = 3,
  };

  struct Move {
    u16 raw;

    static auto make(Square from, Square to, std::optional<PieceType> ptype, MoveType mt) -> Move {
      rose_assert(!ptype || ptype->is_valid_promo());
      return {static_cast<u16>(static_cast<u16>(from.raw) | static_cast<u16>(to.raw) << 6 |
                               static_cast<u16>(ptype
                                                  .transform([](PieceType pt) {
                                                    return pt.raw - PieceType::n;
                                                  })
                                                  .value_or(0))
                                 << 12 |
                               static_cast<u16>(mt) << 14)};
    }

    auto from() const -> Square {
      return Square {narrow_cast<u8>(raw & 0x3F)};
    }

    auto to() const -> Square {
      return Square {narrow_cast<u8>((raw >> 6) & 0x3F)};
    }

    auto ptype() const -> PieceType {
      return static_cast<PieceType::Underlying>(((raw >> 12) & 0x3) + PieceType::n);
    }

    auto type() const -> MoveType {
      return static_cast<MoveType>((raw >> 14) & 0x3);
    }
  };

  static_assert(sizeof(Move) == sizeof(u16));

}  // namespace rose::viri
