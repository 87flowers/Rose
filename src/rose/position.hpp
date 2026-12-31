#pragma once

#include "rose/bitboard.hpp"
#include "rose/board.hpp"
#include "rose/common.hpp"
#include "rose/eval/concepts.hpp"
#include "rose/eval/null_observer.hpp"
#include "rose/hash.hpp"
#include "rose/move.hpp"
#include "rose/rook_info.hpp"
#include "rose/square.hpp"
#include "rose/util/tokenizer.hpp"
#include "rose/viri.hpp"

#include <string>
#include <tuple>
#include <type_traits>

namespace rose {

  template<typename T>
  struct alignas(16) PieceList {
    std::array<T, 16> m {};

    static_assert(sizeof(T) == sizeof(u8));

    auto to_vector() const -> u8x16 {
      return u8x16::load(m.data());
    }

    template<PieceType... ptype>
    auto piece_mask_for() const -> PieceMask
      requires std::is_same_v<T, PieceType>
    {
      static_assert(sizeof...(ptype) > 0);
      if constexpr (sizeof...(ptype) == 1) {
        return PieceMask {to_vector().eq(u8x16::splat(ptype.raw...)).to_bits()};
      } else {
        constexpr u8 test_bits = (0 | ... | (1 << ptype.to_index()));
        constexpr u8x16 ptype_to_bits {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0, 0, 0, 0, 0, 0, 0, 0};
        return PieceMask {(to_vector().swizzle(ptype_to_bits) & u8x16::splat(test_bits)).nonzeros().to_bits()};
      }
    }

    template<PieceType... ptype>
    auto has_only() const -> bool {
      static_assert(((ptype != PieceType::none) && ...));
      return piece_mask_for<ptype...>() == ~piece_mask_for<PieceType::none>();
    }

    constexpr auto operator[](PieceId id) -> T& {
      return m[id.raw];
    }

    constexpr auto operator[](PieceId id) const -> T {
      return m[id.raw];
    }

    constexpr auto operator==(const PieceList& other) const -> bool {
      return m == other.m;
    }
  };

  struct Position {
  private:
    std::array<Wordboard, 2> m_attack_table {};
    Byteboard m_board {};
    std::array<PieceList<Square>, 2> m_piece_list_sq {};
    std::array<PieceList<PieceType>, 2> m_piece_list_ptype {};
    RookInfo m_rook_info {};
    u16 m_50mr {};
    u16 m_since_null {};
    u16 m_ply {};
    Square m_enpassant = Square::invalid();
    Color m_stm {};

    mutable std::array<PieceMask, 64> m_cached_masked_attack_table {};
    mutable Bitboard m_cached_pinned {};
    mutable bool m_valid_pin_info = false;

    // Used in parse and unpack only
    auto unsafe_put_piece(u8 id, Color c, PieceType pt, Square sq) -> std::optional<ParseError> {
      if (pt == PieceType::none)
        return ParseError::invalid_board;
      if (pt == PieceType::k && id != 0)
        return ParseError::invalid_board;
      if (pt != PieceType::k && id == 0)
        return ParseError::invalid_board;
      if (pt == PieceType::k && m_piece_list_sq[c.to_index()].m[id].is_valid())
        return ParseError::too_many_kings;
      if (pt == PieceType::p && (sq.rank() == 0 || sq.rank() == 7))
        return ParseError::invalid_board;
      if (id >= m_piece_list_sq[c.to_index()].m.size())
        return ParseError::too_many_pieces;

      m_board[sq] = Place::make(c, pt, id);
      m_piece_list_sq[c.to_index()].m[id] = sq;
      m_piece_list_ptype[c.to_index()].m[id] = pt;

      return std::nullopt;
    }

    auto add_attacks(Color color, Square sq, PieceId id, PieceType ptype) -> void;
    auto remove_attacks(Color color, PieceId id) -> void;
    auto toggle_sliders_single(Square sq) -> void;

    template<bool update_sliders>
    auto add_piece(Color color, Square sq, PieceId id, PieceType ptype) -> void;
    template<bool update_sliders>
    auto remove_piece(Color color, Square sq, PieceId id) -> void;
    template<bool is_capture>
    auto move_piece(Color color, Square src, Square dst, PieceId id, PieceType src_ptype, PieceType dst_ptype) -> void;

  public:
    static auto startpos() -> Position;
    static auto frcstartpos(usize index) -> Position;
    static auto dfrcstartpos(usize index) -> Position;

    constexpr Position() = default;

    constexpr auto board() const -> const Byteboard& {
      return m_board;
    }

    constexpr auto attack_table(Color color) const -> const Wordboard& {
      return m_attack_table[color.to_index()];
    }

    constexpr auto piece_list_sq(Color color) const -> PieceList<Square> {
      return m_piece_list_sq[color.to_index()];
    }

    constexpr auto piece_list_type(Color color) const -> PieceList<PieceType> {
      return m_piece_list_ptype[color.to_index()];
    }

    constexpr auto rook_info() const -> RookInfo {
      return m_rook_info;
    }

    constexpr auto fifty_move_clock() const -> u16 {
      return m_50mr;
    }

    constexpr auto ply_since_null() const -> u16 {
      return m_since_null;
    }

    constexpr auto full_move_counter() const -> u16 {
      return m_ply / 2 + 1;
    }

    constexpr auto enpassant() const -> Square {
      return m_enpassant;
    }

    constexpr auto stm() const -> Color {
      return m_stm;
    }

    auto king_sq(Color color) const -> Square {
      return m_piece_list_sq[color.to_index()][PieceId::king()];
    }

    auto enpassant_victim_sq() const -> Square {
      rose_assert(m_enpassant.is_valid());
      return Square::from_file_and_rank(m_enpassant.file(), m_stm == Color::white ? 4 : 3);
    }

    auto place_at(Square sq) const -> Place {
      rose_assert(sq.is_valid());
      return m_board.mailbox[sq.raw];
    }

    auto ptype_at(Square sq) const -> PieceType {
      return place_at(sq).ptype();
    }

    auto what_is(Color color, PieceId id) const -> PieceType {
      return m_piece_list_ptype[color.to_index()][id];
    }

    auto where_is(Color color, PieceId id) const -> Square {
      return m_piece_list_sq[color.to_index()][id];
    }

    template<PieceType... ptypes>
    auto piece_mask_for(Color color) const -> PieceMask {
      return piece_list_type(color).piece_mask_for<ptypes...>();
    }

    template<PieceType... ptypes>
    auto has_only(Color color) const -> bool {
      return piece_list_type(color).has_only<ptypes...>();
    }

    template<PieceType ptype>
    auto piece_count() const -> i32 {
      return piece_mask_for<ptype>(Color::white).popcount() + piece_mask_for<ptype>(Color::black).popcount();
    }

    auto piece_count(Color color) const -> i32 {
      return board().color_bitboard(color).popcount();
    }

    auto total_piece_count() const -> i32 {
      return board().occupied_bitboard().popcount();
    }

    template<PieceType ptype>
    auto bitboard_for(Color color) const -> Bitboard {
      return board().bitboard_for<ptype>(color);
    }

    template<PieceType ptype>
    auto bitboard_for() const -> Bitboard {
      return board().bitboard_for<ptype>();
    }

    auto checkers() const -> PieceMask {
      return attack_table(!m_stm).read(king_sq(m_stm));
    }

    auto is_in_check() const -> bool {
      return !checkers().is_empty();
    }

    auto is_castle_aside_legal() const -> bool;
    auto is_castle_hside_legal() const -> bool;
    auto is_legal(Move m) const -> bool;

    auto has_no_legal_moves_slow() const -> bool;

    template<eval::concepts::Observer Observer>
    auto move(Move m, Observer observer) const -> Position;
    auto null_move() const -> Position;

    auto move(Move m) const -> Position {
      return move(m, eval::NullObserver {});
    }

    auto hashes_after(Hashes prev, Move m) const -> Hashes;
    auto hashes_after_null_move(Hashes prev) const -> Hashes;
    auto calc_hashes_slow() const -> Hashes;

    auto pin_info() const -> std::tuple<const std::array<PieceMask, 64>&, Bitboard>;
    auto calc_pin_info_slow() const -> std::tuple<std::array<PieceMask, 64>, Bitboard>;

    auto calc_attacks_slow() const -> std::array<Wordboard, 2>;
    auto calc_attacks_slow(Square sq) const -> std::array<PieceMask, 2>;

    static auto parse(std::string_view str) -> std::expected<Position, ParseError> {
      Tokenizer it {str};
      const std::string_view board = it.next();
      const std::string_view color = it.next();
      const std::string_view castling = it.next();
      const std::string_view enpassant = it.next();
      const std::string_view clock_50mr = it.next();
      const std::string_view full_move_counter = it.next();
      if (!it.rest().empty())
        return std::unexpected(ParseError::invalid_length);
      return parse(board, color, castling, enpassant, clock_50mr, full_move_counter);
    }

    static auto parse(std::string_view board,
                      std::string_view color,
                      std::string_view castle,
                      std::string_view enpassant,
                      std::string_view clock_50mr,
                      std::string_view full_move_counter) -> std::expected<Position, ParseError>;

    static auto unpack(const viri::PackedBoard& packed) -> std::expected<Position, ParseError>;

    auto verify() const -> std::optional<ParseError>;

    auto dump() const -> void;

    auto to_string(MoveFormat format) const -> std::string;

    auto to_viri(viri::GameResult result) const -> viri::PackedBoard;

    constexpr auto operator==(const Position&) const -> bool = default;
  };

}  // namespace rose
