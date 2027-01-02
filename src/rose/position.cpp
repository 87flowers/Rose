#include "rose/position.hpp"

#include "rose/bitboard.hpp"
#include "rose/board.hpp"
#include "rose/common.hpp"
#include "rose/eval/nnue/arch.hpp"
#include "rose/geometry.hpp"
#include "rose/move.hpp"
#include "rose/movegen.hpp"
#include "rose/rays.hpp"
#include "rose/square.hpp"
#include "rose/util/assert.hpp"
#include "rose/util/string.hpp"
#include "rose/viri.hpp"

#include <array>
#include <fmt/format.h>
#include <string_view>
#include <utility>

namespace rose {

  static inline auto backrank_ray(Square a, Square b) -> Bitboard {
    return a.raw > b.raw ? Bitboard {(a.to_bitboard().raw << 1) - b.to_bitboard().raw} : Bitboard {(b.to_bitboard().raw << 1) - a.to_bitboard().raw};
  }

  static inline auto is_castle_legal(const Position& pos, Square rook, i8 rook_dest, i8 king_dest) -> bool {
    const Color stm = pos.stm();
    const Square king = pos.king_sq(stm);

    const Bitboard empty = pos.board().empty_bitboard();
    const Bitboard danger = pos.attack_table(!stm).bitboard_any();
    const auto [_, pinned] = pos.pin_info();

    const Bitboard king_bb = king.to_bitboard();
    const Bitboard rook_bb = rook.to_bitboard();
    const Bitboard rook_ray = backrank_ray(rook, Square::from_file_and_rank(rook_dest, king.rank()));
    const Bitboard king_ray = backrank_ray(king, Square::from_file_and_rank(king_dest, king.rank()));

    const Bitboard clear = empty | king_bb | rook_bb;

    rose_assert(pos.board()[rook].ptype() == PieceType::r && pos.board()[rook].color() == stm);
    return ((~clear & rook_ray).is_empty() && ((~clear | danger) & king_ray).is_empty() && (rook_bb & pinned).is_empty());
  }

#if !defined(LPS2_ARCH_AVX512BASE) || !LPS2_ARCH_AVX512BASE || !defined(LPS2_PREFERS_BIT_MASK) || !LPS2_PREFERS_BIT_MASK
  template<class T, class U>
  static inline auto concat(U a, U b) -> T {
    return std::bit_cast<T>(std::array {a, b});
  }
#endif

  static inline auto expand_mask(m8x64 x) -> m16x64 {
#if LPS2_PREFERS_BIT_MASK
    return x.convert<u16>();
#else
    return concat<m16x64>(x.to_vector().zip_low(x.to_vector()), x.to_vector().zip_high(x.to_vector()));
#endif
  }

  static inline auto id_to_at(u8x64 ids) -> u16x64 {
    ids &= u8x64::splat(0xF);
#if LPS2_ARCH_AVX512BASE
    const m16x64 valid_ids = ids.nonzeros().convert<u16>();
    return valid_ids.mask(u16x64::splat(1) << ids.convert<u16>());
#else
    constexpr u8x16 lo_shift {{0x00, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}};
    constexpr u8x16 hi_shift {{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80}};
    const u8x64 bits_lo = ids.swizzle(lo_shift);
    const u8x64 bits_hi = ids.swizzle(hi_shift);
    return concat<u16x64>(bits_lo.zip_low(bits_hi), bits_lo.zip_high(bits_hi));
#endif
  }

  auto Position::add_attacks(Color color, Square sq, PieceId id, PieceType ptype) -> void {
    const auto [ray_coords, ray_valid] = geometry::superpiece_rays(sq);
    const u8x64 ray_places = ray_coords.swizzle(m_board.to_vector());
    const u8x64 iperm = geometry::superpiece_inverse_rays(sq);

    const m8x64 raymask = geometry::superpiece_attacks(ray_places, ray_valid);

    const m8x64 attacker_mask = raymask & geometry::attack_mask(color, ptype);
    const m8x64 add_mask = iperm.swizzle(attacker_mask).andnot(iperm.msb());

    m_attack_table[color.to_index()].raw |= expand_mask(add_mask).mask(u16x64::splat(id.to_piece_mask().raw));
  }

  auto Position::remove_attacks(Color color, PieceId id) -> void {
    m_attack_table[color.to_index()].raw &= u16x64::splat(~id.to_piece_mask().raw);
  }

  auto Position::toggle_sliders_single(Square sq) -> void {
    const auto [ray_coords, ray_valid] = geometry::superpiece_rays(sq);
    const u8x64 ray_places = ray_coords.swizzle(m_board.to_vector());
    const u8x64 iperm = geometry::superpiece_inverse_rays_flipped(sq);

    const m8x64 sliders = geometry::sliders_from_rays(ray_places);
    const m8x64 raymask = geometry::superpiece_attacks(ray_places, ray_valid);
    const m8x64 visible_sliders = raymask & sliders;

    u8x64 slider_ids = geometry::slider_broadcast(visible_sliders.mask(ray_places));
    slider_ids = geometry::flip_mask(raymask).mask(slider_ids);
    slider_ids = iperm.swizzle(slider_ids);

    const m16x64 color = slider_ids.msb().convert<u16>();

    const u16x64 bits = id_to_at(slider_ids);

    m_attack_table[0].raw ^= (~color).mask(bits);
    m_attack_table[1].raw ^= color.mask(bits);
  }

  template<bool update_sliders>
  auto Position::add_piece(Color color, Square sq, PieceId id, PieceType ptype) -> void {
    if constexpr (update_sliders)
      toggle_sliders_single(sq);
    add_attacks(color, sq, id, ptype);

    m_piece_list_sq[color.to_index()][id] = sq;
    m_piece_list_ptype[color.to_index()][id] = ptype;

    u8x64 board = m_board.to_vector();
    board = m8x64 {sq.to_bitboard().raw}.select(board, u8x64::splat(Place::make(color, ptype, id).raw));
    std::memcpy(m_board.mailbox.data(), &board, sizeof(board));
  }

  template<bool update_sliders>
  auto Position::remove_piece(Color color, Square sq, PieceId id) -> void {
    if constexpr (update_sliders)
      toggle_sliders_single(sq);
    remove_attacks(color, id);

    m_piece_list_sq[color.to_index()][id] = Square::invalid();
    m_piece_list_ptype[color.to_index()][id] = PieceType::none;
    if constexpr (update_sliders) {
      u8x64 board = m_board.to_vector();
      board = m8x64 {~sq.to_bitboard().raw}.mask(board);
      std::memcpy(m_board.mailbox.data(), &board, sizeof(board));
    }
  }

  template<bool is_capture>
  auto Position::move_piece(Color color, Square src_sq, Square dst_sq, PieceId id, PieceType src_ptype, PieceType dst_ptype) -> void {
    const auto [src_ray_coords, src_ray_valid] = geometry::superpiece_rays(src_sq);
    const auto [dst_ray_coords, dst_ray_valid] = geometry::superpiece_rays(dst_sq);

    u8x64 board = m_board.to_vector();
    const u8x64 src_ray_places = src_ray_coords.swizzle(board);
    board = m8x64 {~src_sq.to_bitboard().raw}.mask(board);
    const u8x64 dst_ray_places = dst_ray_coords.swizzle(board);
    board = m8x64 {dst_sq.to_bitboard().raw}.select(board, u8x64::splat(Place::make(color, dst_ptype, id).raw));
    std::memcpy(m_board.mailbox.data(), &board, sizeof(board));

    const u8x64 src_iperm = geometry::superpiece_inverse_rays_flipped(src_sq);
    const u8x64 dst_iperm = geometry::superpiece_inverse_rays_flipped(dst_sq);

    const m8x64 src_sliders = geometry::sliders_from_rays(src_ray_places);
    const m8x64 dst_sliders = geometry::sliders_from_rays(dst_ray_places);
    const m8x64 src_raymask = geometry::superpiece_attacks(src_ray_places, src_ray_valid);
    const m8x64 dst_raymask = geometry::superpiece_attacks(dst_ray_places, dst_ray_valid);
    const m8x64 src_visible_sliders = src_raymask & src_sliders;
    const m8x64 dst_visible_sliders = dst_raymask & dst_sliders;

    u8x64 src_slider_ids = geometry::slider_broadcast(src_visible_sliders.mask(is_capture ? src_ray_coords.swizzle(board) : src_ray_places));
    u8x64 dst_slider_ids = geometry::slider_broadcast(dst_visible_sliders.mask(dst_ray_places));
    src_slider_ids = geometry::flip_mask(src_raymask).mask(src_slider_ids);
    dst_slider_ids = geometry::flip_mask(dst_raymask).mask(dst_slider_ids);
    src_slider_ids = src_iperm.swizzle(src_slider_ids);
    dst_slider_ids = dst_iperm.swizzle(dst_slider_ids);

    const m16x64 src_color = expand_mask(src_slider_ids.msb());
    const m16x64 dst_color = expand_mask(dst_slider_ids.msb());

    const u16x64 src_bits = id_to_at(src_slider_ids);
    const u16x64 dst_bits = id_to_at(dst_slider_ids);

    const u16x64 id_bit = u16x64::splat(id.to_piece_mask().raw);
    const m8x64 dst_attack_mask = dst_raymask & geometry::attack_mask(color, dst_ptype);
    const m16x64 add_mask = expand_mask((~dst_iperm.msb() & dst_iperm.swizzle(geometry::flip_mask(dst_attack_mask))));

    if constexpr (is_capture) {
      m_attack_table[0].raw ^= (~src_color).mask(src_bits);
      m_attack_table[1].raw ^= src_color.mask(src_bits);
    } else {
      m_attack_table[0].raw ^= (~src_color).mask(src_bits) ^ (~dst_color).mask(dst_bits);
      m_attack_table[1].raw ^= src_color.mask(src_bits) ^ dst_color.mask(dst_bits);
    }

    const usize col = color.to_index();
    m_attack_table[col].raw = m_attack_table[col].raw.andnot(id_bit) | add_mask.mask(id_bit);
    m_piece_list_sq[col][id] = dst_sq;
    m_piece_list_ptype[col][id] = dst_ptype;
  }

  auto Position::startpos() -> Position {
    static const Position startpos = Position::parse("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1").value();
    return startpos;
  }

  static auto frc_backrank(usize index) -> std::array<PieceType, 8> {
    rose_assert(index < 960);
    std::array<PieceType, 8> rank {};

    const usize b1 = index % 4;
    index /= 4;
    const usize b2 = index % 4;
    index /= 4;
    const usize q = index % 6;
    index /= 6;

    constexpr std::array<std::array<usize, 2>, 10> knight_lut {{
      {{0, 0}},
      {{0, 1}},
      {{0, 2}},
      {{0, 3}},
      {{1, 1}},
      {{1, 2}},
      {{1, 3}},
      {{2, 2}},
      {{2, 3}},
      {{3, 3}},
    }};
    const auto [n1, n2] = knight_lut[index];

    // Insert ptype into place-th empty space
    const auto insert = [&](PieceType ptype, usize place) {
      for (usize i = 0, j = 0;; i++) {
        if (rank[i] == PieceType::none) {
          if (j == place) {
            rank[i] = ptype;
            break;
          }
          j++;
        }
      }
    };

    rank[b1 * 2 + 1] = PieceType::b;
    rank[b2 * 2 + 0] = PieceType::b;
    insert(PieceType::q, q);
    insert(PieceType::n, n1);
    insert(PieceType::n, n2);
    insert(PieceType::r, 0);
    insert(PieceType::k, 0);
    insert(PieceType::r, 0);

    return rank;
  }

  static auto rank_to_string(Color color, std::array<PieceType, 8> rank) -> std::string {
    std::string str;
    for (const PieceType ptype : rank)
      str += ptype.to_char(color);
    return str;
  }

  auto Position::frcstartpos(usize index) -> Position {
    const auto rank = frc_backrank(index);
    const auto black_rank = rank_to_string(Color::black, rank);
    const auto white_rank = rank_to_string(Color::white, rank);
    return Position::parse(black_rank + "/pppppppp/8/8/8/8/PPPPPPPP/" + white_rank + " w KQkq - 0 1").value();
  }

  auto Position::dfrcstartpos(usize index) -> Position {
    const auto black_rank = rank_to_string(Color::black, frc_backrank(index / 960));
    const auto white_rank = rank_to_string(Color::white, frc_backrank(index % 960));
    return Position::parse(black_rank + "/pppppppp/8/8/8/8/PPPPPPPP/" + white_rank + " w KQkq - 0 1").value();
  }

  auto Position::is_castle_aside_legal() const -> bool {
    return is_castle_legal(*this, m_rook_info.aside(m_stm), 3, 2);
  }

  auto Position::is_castle_hside_legal() const -> bool {
    return is_castle_legal(*this, m_rook_info.hside(m_stm), 5, 6);
  }

  auto Position::is_legal(Move m) const -> bool {
    if (m.is_none()) {
      return false;
    }

    const Square king = king_sq(m_stm);

    const Place src = m_board[m.from()];
    const Place dst = m_board[m.to()];

    const auto [at, pinned] = pin_info();

    const bool valid_attack = at[m.to().to_index()].is_set(src.id());

    if (src.is_empty() || src.color() != m_stm)
      return false;

    if (src.ptype() == PieceType::k) {
      if (m.flags() == MoveFlags::castle_aside && m.to() == m_rook_info.aside(m_stm) && is_castle_aside_legal())
        return true;
      if (m.flags() == MoveFlags::castle_hside && m.to() == m_rook_info.hside(m_stm) && is_castle_hside_legal())
        return true;

      const Bitboard danger = attack_table(!m_stm).bitboard_any();
      if (danger.read(m.to()))
        return false;
      for (const PieceId c : checkers())
        if (what_is(!m_stm, c).is_slider() && rays::king_invalid_destinations(king, where_is(!m_stm, c)).read(m.to()))
          return false;

      if (m.flags() == MoveFlags::cap_normal)
        return valid_attack && !dst.is_empty() && dst.color() != m_stm;
      if (m.flags() == MoveFlags::normal)
        return valid_attack && dst.is_empty();
      return false;
    }

    const PieceMask checker_ids = checkers();

    if (!checker_ids.is_empty()) {
      if (checker_ids.popcount() > 1)
        return false;

      const Square checker_sq = where_is(!m_stm, checker_ids.lsb());
      const PieceType checker_ptype = what_is(!m_stm, checker_ids.lsb());
      const Bitboard valid_destinations = checker_ptype == PieceType::n ? checker_sq.to_bitboard() : rays::calc_ray_to(king, checker_sq);

      if (m.is_enpassant() && checker_ptype != PieceType::p)
        return false;
      if (!m.is_enpassant() && !valid_destinations.read(m.to()))
        return false;
    }

    if (src.ptype() == PieceType::p) {
      if (m.is_castle())
        return false;
      if (m.is_promo() != (m.to().relative_rank(m_stm) == 7))
        return false;

      if (m.is_enpassant()) {
        if (m.from().rank() == king.rank()) {
          const Square ep_victim = Square::from_file_and_rank(m_enpassant.file(), m_stm == Color::white ? 4 : 3);
          const Bitboard potential_pinners =
            (m_board.bitboard_for<PieceType::r>(!m_stm) | m_board.bitboard_for<PieceType::q>(!m_stm)) & Bitboard::rank_mask(king.rank());
          const Bitboard occ = m_board.occupied_bitboard() ^ king.to_bitboard() ^ ep_victim.to_bitboard() ^ m.from().to_bitboard();
          for (const Square potential_pinner : potential_pinners)
            if ((rays::calc_ray_to(king, potential_pinner) & occ).popcount() == 1)
              return false;
        }
        return m.to() == m_enpassant && valid_attack;
      }

      const Bitboard pinned_quiet_pawns = pinned & ~Bitboard::file_mask(king.file());
      const i32 rank_delta = m.to().relative_rank(m_stm) - m.from().relative_rank(m_stm);
      const bool same_file = m.to().file() == m.from().file();

      if (m.is_double_push()) {
        const Square between {narrow_cast<u8>((m.from().raw + m.to().raw) >> 1)};
        return rank_delta == 2 && same_file && dst.is_empty() && m_board[between].is_empty() && m.from().relative_rank(m_stm) == 1 &&
               !pinned_quiet_pawns.read(m.from());
      }

      if (m.is_capture())
        return valid_attack && !dst.is_empty() && dst.color() != m_stm;
      return rank_delta == 1 && same_file && dst.is_empty() && !pinned_quiet_pawns.read(m.from());
    }

    if (m.flags() == MoveFlags::cap_normal)
      return valid_attack && !dst.is_empty() && dst.color() != m_stm;
    if (m.flags() == MoveFlags::normal)
      return valid_attack && dst.is_empty();

    return false;
  }

  auto Position::has_no_legal_moves_slow() const -> bool {
    const MoveList moves = generate_all_moves(*this);
    return moves.size() == 0;
  }

  template<eval::concepts::Observer Observer>
  auto Position::move(Move m, Observer observer) const -> Position {
    Position new_pos = *this;
    new_pos.m_valid_pin_info = false;
    new_pos.m_cached_pinned = {};
    new_pos.m_cached_masked_attack_table = {};

    new_pos.m_enpassant = Square::invalid();

    const Square from = m.from();
    const Square to = m.to();
    const Place src_place = m_board[from];
    const Place dest_place = m_board[to];
    const PieceId src_id = src_place.id();
    const PieceId dest_id = dest_place.id();

    if (src_place.ptype() == PieceType::k && !m.is_castle()) {
      observer.on_king_move(new_pos, m_stm, from, to);
    }

    const auto check_src_castling_rights = [&] {
      new_pos.m_rook_info.unset(m_stm, from);
      if (src_place.ptype() == PieceType::k) {
        new_pos.m_rook_info.clear(m_stm);
      }
    };

    const auto check_dest_castling_rights = [&] {
      new_pos.m_rook_info.unset(!m_stm, to);
    };

    const auto normal = [&] {
      new_pos.move_piece<false>(m_stm, from, to, src_id, src_place.ptype(), src_place.ptype());
      observer.on_move(*this, m_stm, src_place.ptype(), from, to);
      if (src_place.ptype() != PieceType::p) {
        new_pos.m_50mr++;
      } else {
        new_pos.m_50mr = 0;
      }
      check_src_castling_rights();
    };

    const auto cap_normal = [&] {
      new_pos.remove_piece<false>(!m_stm, to, dest_id);
      observer.on_remove(*this, !m_stm, dest_place.ptype(), to);
      new_pos.move_piece<true>(m_stm, from, to, src_id, src_place.ptype(), src_place.ptype());
      observer.on_move(*this, m_stm, src_place.ptype(), from, to);
      new_pos.m_50mr = 0;
      check_src_castling_rights();
      check_dest_castling_rights();
    };

    const auto promo = [&](auto ptype) {
      new_pos.move_piece<false>(m_stm, from, to, src_id, src_place.ptype(), decltype(ptype)::value);
      observer.on_promote(*this, m_stm, decltype(ptype)::value, from, to);
      new_pos.m_50mr = 0;
    };

    const auto cap_promo = [&](auto ptype) {
      new_pos.remove_piece<false>(!m_stm, to, dest_id);
      observer.on_remove(*this, !m_stm, dest_place.ptype(), to);
      new_pos.move_piece<true>(m_stm, from, to, src_id, src_place.ptype(), decltype(ptype)::value);
      observer.on_promote(*this, m_stm, decltype(ptype)::value, from, to);
      new_pos.m_50mr = 0;
      check_dest_castling_rights();
    };

    const auto double_push = [&] {
      new_pos.move_piece<false>(m_stm, from, to, src_id, src_place.ptype(), src_place.ptype());
      observer.on_move(*this, m_stm, src_place.ptype(), from, to);
      new_pos.m_50mr = 0;
      new_pos.m_enpassant = Square {narrow_cast<u8>((from.raw + to.raw) >> 1)};
    };

    const auto enpassant = [&] {
      const Square victim = Square::from_file_and_rank(to.file(), from.rank());
      const PieceId victim_id = m_board[victim].id();

      new_pos.remove_piece<true>(!m_stm, victim, victim_id);
      observer.on_remove(*this, !m_stm, PieceType::p, victim);
      new_pos.move_piece<false>(m_stm, from, to, src_id, src_place.ptype(), src_place.ptype());
      observer.on_move(*this, m_stm, src_place.ptype(), from, to);

      new_pos.m_50mr = 0;
    };

    const auto castle = [&](u8 king_dest_file, u8 rook_dest_file) {
      const Square king_dest {narrow_cast<u8>((from.raw & 0x38) | king_dest_file)};
      const Square rook_dest {narrow_cast<u8>((from.raw & 0x38) | rook_dest_file)};
      const Square king_src = m.from();
      const Square rook_src = m.to();
      const PieceId king_id = m_board[king_src].id();
      const PieceId rook_id = m_board[rook_src].id();

      observer.on_king_move(new_pos, m_stm, king_src, king_dest);

      new_pos.remove_piece<true>(m_stm, king_src, king_id);
      observer.on_remove(*this, m_stm, PieceType::k, king_src);
      new_pos.remove_piece<true>(m_stm, rook_src, rook_id);
      observer.on_remove(*this, m_stm, PieceType::r, rook_src);
      new_pos.add_piece<true>(m_stm, king_dest, king_id, PieceType::k);
      observer.on_add(*this, m_stm, PieceType::k, king_dest);
      new_pos.add_piece<true>(m_stm, rook_dest, rook_id, PieceType::r);
      observer.on_add(*this, m_stm, PieceType::r, rook_dest);

      new_pos.m_50mr++;
      new_pos.m_rook_info.clear(m_stm);
    };

#define MF(x) (static_cast<int>(MoveFlags::x) >> 12)
    switch (static_cast<int>(m.flags()) >> 12) {
    case MF(normal):
      normal();
      break;
    case MF(double_push):
      double_push();
      break;
    case MF(castle_aside):
      castle(2, 3);
      break;
    case MF(castle_hside):
      castle(6, 5);
      break;
    case MF(promo_n):
      promo(std::integral_constant<PieceType, PieceType::n> {});
      break;
    case MF(promo_b):
      promo(std::integral_constant<PieceType, PieceType::b> {});
      break;
    case MF(promo_r):
      promo(std::integral_constant<PieceType, PieceType::r> {});
      break;
    case MF(promo_q):
      promo(std::integral_constant<PieceType, PieceType::q> {});
      break;
    case MF(cap_normal):
      cap_normal();
      break;
    case MF(enpassant):
      enpassant();
      break;
    case MF(cap_promo_n):
      cap_promo(std::integral_constant<PieceType, PieceType::n> {});
      break;
    case MF(cap_promo_b):
      cap_promo(std::integral_constant<PieceType, PieceType::b> {});
      break;
    case MF(cap_promo_r):
      cap_promo(std::integral_constant<PieceType, PieceType::r> {});
      break;
    case MF(cap_promo_q):
      cap_promo(std::integral_constant<PieceType, PieceType::q> {});
      break;
    }
#undef MF

    new_pos.m_ply++;
    new_pos.m_since_null++;
    new_pos.m_stm = !m_stm;

    observer.on_finalize(new_pos);

    return new_pos;
  }

  template auto Position::move<eval::NullObserver>(Move m, eval::NullObserver observer) const -> Position;
#define rose_position_move_template(e, T)                                                                                                            \
  template auto Position::move<eval::nnue::T::Observer>(Move m, eval::nnue::T::Observer observer) const -> Position;
  rose_for_each_arch(rose_position_move_template);

  auto Position::null_move() const -> Position {
    Position new_pos = *this;
    new_pos.m_valid_pin_info = false;
    new_pos.m_cached_pinned = {};
    new_pos.m_cached_masked_attack_table = {};

    if (new_pos.m_enpassant.is_valid()) {
      new_pos.m_enpassant = Square::invalid();
    }

    new_pos.m_50mr++;
    new_pos.m_since_null = 0;

    new_pos.m_ply++;
    new_pos.m_stm = !m_stm;

    return new_pos;
  }

  auto Position::hashes_after(Hashes prev, Move m) const -> Hashes {
    Hashes new_hash = prev;
    RookInfo new_rook_info = m_rook_info;

    if (m_enpassant.is_valid()) {
      new_hash.toggle_enpassant(m_enpassant);
    }

    const Square from = m.from();
    const Square to = m.to();
    const Place src_place = m_board[from];
    const Place dest_place = m_board[to];

    const auto check_src_castling_rights = [&] {
      new_rook_info.unset(m_stm, from);
      if (src_place.ptype() == PieceType::k) {
        new_rook_info.clear(m_stm);
      }
    };

    const auto check_dest_castling_rights = [&] {
      new_rook_info.unset(!m_stm, to);
    };

    const auto normal = [&] {
      new_hash.toggle_piece(from, src_place);
      new_hash.toggle_piece(to, src_place);
      check_src_castling_rights();
    };

    const auto cap_normal = [&] {
      new_hash.toggle_piece(to, dest_place);
      new_hash.toggle_piece(from, src_place);
      new_hash.toggle_piece(to, src_place);
      check_src_castling_rights();
      check_dest_castling_rights();
    };

    const auto promo = [&](auto ptype) {
      new_hash.toggle_piece(from, src_place);
      new_hash.toggle_piece(to, m_stm, decltype(ptype)::value);
    };

    const auto cap_promo = [&](auto ptype) {
      new_hash.toggle_piece(to, dest_place);
      new_hash.toggle_piece(from, src_place);
      new_hash.toggle_piece(to, m_stm, decltype(ptype)::value);
      check_dest_castling_rights();
    };

    const auto double_push = [&] {
      new_hash.toggle_piece(from, src_place);
      new_hash.toggle_piece(to, src_place);

      const Square new_enpassant {narrow_cast<u8>((from.raw + to.raw) >> 1)};
      new_hash.toggle_enpassant(new_enpassant);
    };

    const auto enpassant = [&] {
      const Square victim = Square::from_file_and_rank(to.file(), from.rank());
      new_hash.toggle_piece(victim, !m_stm, PieceType::p);
      new_hash.toggle_piece(from, src_place);
      new_hash.toggle_piece(to, src_place);
    };

    const auto castle = [&](u8 king_dest_file, u8 rook_dest_file) {
      const Square king_dst {narrow_cast<u8>((from.raw & 0x38) | king_dest_file)};
      const Square rook_dst {narrow_cast<u8>((from.raw & 0x38) | rook_dest_file)};
      const Square king_src = m.from();
      const Square rook_src = m.to();

      new_hash.toggle_piece(king_src, m_stm, PieceType::k);
      new_hash.toggle_piece(king_dst, m_stm, PieceType::k);
      new_hash.toggle_piece(rook_src, m_stm, PieceType::r);
      new_hash.toggle_piece(rook_dst, m_stm, PieceType::r);

      new_rook_info.clear(m_stm);
    };

#define MF(x) (static_cast<int>(MoveFlags::x) >> 12)
    switch (static_cast<int>(m.flags()) >> 12) {
    case MF(normal):
      normal();
      break;
    case MF(double_push):
      double_push();
      break;
    case MF(castle_aside):
      castle(2, 3);
      break;
    case MF(castle_hside):
      castle(6, 5);
      break;
    case MF(promo_n):
      promo(std::integral_constant<PieceType, PieceType::n> {});
      break;
    case MF(promo_b):
      promo(std::integral_constant<PieceType, PieceType::b> {});
      break;
    case MF(promo_r):
      promo(std::integral_constant<PieceType, PieceType::r> {});
      break;
    case MF(promo_q):
      promo(std::integral_constant<PieceType, PieceType::q> {});
      break;
    case MF(cap_normal):
      cap_normal();
      break;
    case MF(enpassant):
      enpassant();
      break;
    case MF(cap_promo_n):
      cap_promo(std::integral_constant<PieceType, PieceType::n> {});
      break;
    case MF(cap_promo_b):
      cap_promo(std::integral_constant<PieceType, PieceType::b> {});
      break;
    case MF(cap_promo_r):
      cap_promo(std::integral_constant<PieceType, PieceType::r> {});
      break;
    case MF(cap_promo_q):
      cap_promo(std::integral_constant<PieceType, PieceType::q> {});
      break;
    }
#undef MF

    new_hash.toggle_castle(m_rook_info.to_index());
    new_hash.toggle_castle(new_rook_info.to_index());
    new_hash.toggle_stm();

    return new_hash;
  }

  auto Position::hashes_after_null_move(Hashes prev) const -> Hashes {
    Hashes new_hash = prev;

    if (m_enpassant.is_valid()) {
      new_hash.toggle_enpassant(m_enpassant);
    }

    new_hash.toggle_stm();

    return new_hash;
  }

  auto Position::calc_hashes_slow() const -> Hashes {
    Hashes result {};

    for (u8 i = 0; i < 64; i++) {
      const Square sq {i};
      result.toggle_piece(sq, m_board[sq]);
    }

    if (m_enpassant.is_valid())
      result.toggle_enpassant(m_enpassant);
    result.toggle_castle(m_rook_info.to_index());
    if (m_stm == Color::black)
      result.toggle_stm();

    return result;
  }

  auto Position::pin_info() const -> std::tuple<const std::array<PieceMask, 64>&, Bitboard> {
    if (!m_valid_pin_info) {
      m_valid_pin_info = true;
      std::tie(m_cached_masked_attack_table, m_cached_pinned) = calc_pin_info_slow();
    }
    return std::tie(m_cached_masked_attack_table, m_cached_pinned);
  }

  auto Position::calc_pin_info_slow() const -> std::tuple<std::array<PieceMask, 64>, Bitboard> {
    const Square sq = king_sq(m_stm);

    const auto [ray_coords, ray_valid_premask] = geometry::superpiece_rays(sq);
    const m8x64 ray_valid = ray_valid_premask & m8x64 {0xFEFEFEFEFEFEFEFE};
    const u8x64 ray_places = ray_coords.swizzle(m_board.to_vector());
    const u8x64 iperm = geometry::superpiece_inverse_rays(sq);

    const m8x64 blockers = ray_places.nonzeros();
    const m8x64 color = ray_places.msb();
    const m8x64 enemy = (color ^ m8x64 {m_stm.to_bitboard().raw}) & blockers;

    // Closest blockers
    const m8x64 potentially_pinned = blockers & geometry::superpiece_attacks(ray_places, ray_valid);

    // Find all enemy sliders with the correct attacks for the rays they're on
    const m8x64 maybe_attacking = enemy & geometry::sliders_from_rays(ray_places);
    // Second closest blockers
    const m8x64 not_closest = blockers.andnot(potentially_pinned);
    const m8x64 pin_raymasks = geometry::superpiece_attacks(not_closest.to_vector().convert<u8>(), ray_valid);
    const m8x64 potential_attackers = not_closest & pin_raymasks;
    // Second closest blockers that are of the correct type to be pinning attackers.
    const m8x64 attackers = maybe_attacking & potential_attackers;

    // A closest blocker is pinned if it has a valid pinning attacker.
    const m8x64 has_attacker = geometry::ray_fill(attackers);
    const m8x64 pinned = potentially_pinned.andnot(enemy) & has_attacker;

    // Translate to valid move rays
    const u8x64 nonmasked_pinned_ids = geometry::lane_broadcast(pinned.mask(ray_places));
    const u8x64 pinned_ids = pin_raymasks.mask(nonmasked_pinned_ids);
    const u8x64 board_layout = (~iperm.msb()).mask(iperm.swizzle(pinned_ids));

    // Convert from list of squares to piecemask
#if LPS2_FAST_COMPRESS
    const int pinned_count = pinned.popcount();
    const u8x16 pinned_coord = pinned.compress(ray_coords).extract_aligned<u8x16, 0>();
    const PieceMask piece_mask = geometry::find_set(pinned_coord, pinned_count, piece_list_sq(m_stm).to_vector());
#else
    const PieceMask piece_mask {
      static_cast<u16>((u64x8::splat(1) << (std::bit_cast<u64x8>(nonmasked_pinned_ids) & u64x8::splat(0xF))).reduce_or() & ~1)};
#endif

    // Generate attack table mask
    const u16x64 bits = id_to_at(board_layout);
    const u16x64 at_mask = u16x64::splat(~piece_mask.raw) | bits;

    const Bitboard pinned_bb {board_layout.nonzeros().to_bits()};

    return {Wordboard {m_attack_table[m_stm.to_index()].raw & at_mask}.to_mailbox(), pinned_bb};
  }

  auto Position::calc_attacks_slow() const -> std::array<Wordboard, 2> {
    std::array<std::array<PieceMask, 64>, 2> result {};
    for (int i = 0; i < 64; i++) {
      const Square sq {static_cast<u8>(i)};
      const auto [white, black] = calc_attacks_slow(sq);
      result[0][i] = white;
      result[1][i] = black;
    }
    return std::bit_cast<std::array<Wordboard, 2>>(result);
  }

  auto Position::calc_attacks_slow(Square sq) const -> std::array<PieceMask, 2> {
    const auto [ray_coords, ray_valid] = geometry::superpiece_rays(sq);
    const u8x64 ray_places = ray_coords.swizzle(m_board.to_vector());

    const m8x64 occupied = ray_places.nonzeros();
    const m8x64 color = ray_places.msb();

    const m8x64 visible = geometry::superpiece_attacks(ray_places, ray_valid) & occupied;

    const m8x64 attackers = geometry::attackers_from_rays(ray_places);
    const m8x64 white_attackers = ~color & visible & attackers;
    const m8x64 black_attackers = color & visible & attackers;

    const int white_attackers_count = white_attackers.popcount();
    const int black_attackers_count = black_attackers.popcount();
    const u8x16 white_attackers_coord = white_attackers.compress(ray_coords).extract_aligned<u8x16, 0>();
    const u8x16 black_attackers_coord = black_attackers.compress(ray_coords).extract_aligned<u8x16, 0>();
    return {
      geometry::find_set(white_attackers_coord, white_attackers_count, m_piece_list_sq[0].to_vector()),
      geometry::find_set(black_attackers_coord, black_attackers_count, m_piece_list_sq[1].to_vector()),
    };
  }

  auto Position::parse(std::string_view board_str,
                       std::string_view color_str,
                       std::string_view castle_str,
                       std::string_view enpassant_str,
                       std::string_view clock_50mr_str,
                       std::string_view fmc_str) -> std::expected<Position, ParseError> {
    Position result {};

    // Parse board
    {
      usize i = 0;
      std::array<u8, 2> id {{0x01, 0x01}};
      i8 file = 0, rank = 7;
      for (; !(rank == 0 && file == 8) && i < board_str.size(); i++) {
        const char ch = board_str[i];

        if (ch == '/') {
          if (file != 8 || rank <= 0)
            return std::unexpected(ParseError::invalid_char);
          file = 0;
          rank--;
          continue;
        }
        if (file >= 8)
          return std::unexpected(ParseError::invalid_board);

        const Square sq = Square::from_file_and_rank(file, rank);

        if (ch >= '1' and ch <= '8') {
          const usize spaces = ch - '0';
          if (file + spaces > 8)
            return std::unexpected(ParseError::invalid_char);
          file += spaces;
        } else if (ch == 'k' || ch == 'K') {
          const Color color = static_cast<Color::Underlying>(ch == 'k');
          const u8 current_id = 0x00;
          if (auto err = result.unsafe_put_piece(current_id, color, PieceType::k, sq))
            return std::unexpected(*err);
          file++;
        } else if (const auto p = PieceType::parse(ch); p) {
          const auto [pt, c] = *p;
          u8& current_id = id[c.to_index()];
          if (auto err = result.unsafe_put_piece(current_id, c, pt, sq))
            return std::unexpected(*err);
          file++;
          current_id++;
        } else {
          return std::unexpected(ParseError::invalid_char);
        }
      }
      if (!(rank == 0 && file == 8) || i != board_str.size())
        return std::unexpected(ParseError::invalid_length);
    }

    // Parse Color
    {
      if (color_str.size() != 1)
        return std::unexpected(ParseError::invalid_length);
      switch (color_str[0]) {
      case 'b':
        result.m_stm = Color::black;
        break;
      case 'w':
        result.m_stm = Color::white;
        break;
      default:
        return std::unexpected(ParseError::invalid_char);
      }
    }

    // Parse castling rights
    if (castle_str != "-") {
      for (const char ch : castle_str) {
        const auto castle_rights = [&](Color color, i8 rook_file) -> std::optional<ParseError> {
          const Square rook_sq = Square::from_file_and_rank(rook_file, color.to_back_rank());
          const Square king_sq = result.king_sq(color);
          const Place rook_place = result.m_board[rook_sq];
          if (rook_place.color() != color || rook_place.ptype() != PieceType::r || king_sq.rank() != color.to_back_rank())
            return ParseError::invalid_board;
          if (rook_file < king_sq.file())
            result.m_rook_info.set_aside(color, rook_sq);
          if (rook_file > king_sq.file())
            result.m_rook_info.set_hside(color, rook_sq);
          return std::nullopt;
        };
        const auto scan_for_rook = [&](Color color, int file, int direction) -> std::optional<ParseError> {
          while (true) {
            if (file < 0 || file > 7)
              return ParseError::invalid_board;
            const Square rook_sq = Square::from_file_and_rank(static_cast<u8>(file), color.to_back_rank());
            const Place place = result.m_board[rook_sq];
            if (place.color() == color && place.ptype() == PieceType::r)
              return castle_rights(color, file);
            if (place.color() == color && place.ptype() == PieceType::k)
              return ParseError::invalid_board;
            file += direction;
          }
        };
        if (ch >= 'A' && ch <= 'H') {
          if (const auto err = castle_rights(Color::white, ch - 'A'); err)
            return std::unexpected(*err);
        } else if (ch >= 'a' && ch <= 'h') {
          if (const auto err = castle_rights(Color::black, ch - 'a'); err)
            return std::unexpected(*err);
        } else if (ch == 'Q') {
          if (const auto err = scan_for_rook(Color::white, 0, +1); err)
            return std::unexpected(*err);
        } else if (ch == 'K') {
          if (const auto err = scan_for_rook(Color::white, 7, -1); err)
            return std::unexpected(*err);
        } else if (ch == 'q') {
          if (const auto err = scan_for_rook(Color::black, 0, +1); err)
            return std::unexpected(*err);
        } else if (ch == 'k') {
          if (const auto err = scan_for_rook(Color::black, 7, -1); err)
            return std::unexpected(*err);
        } else {
          return std::unexpected(ParseError::invalid_char);
        }
      }
    }

    // Parse enpassant square
    if (enpassant_str != "-") {
      const auto enpassant = Square::parse(enpassant_str);
      if (!enpassant)
        return std::unexpected(enpassant.error());
      result.m_enpassant = enpassant.value();
    }

    // Parse 50mr clock
    if (const auto clock_50mr = parse_u16(clock_50mr_str); clock_50mr && *clock_50mr <= 200) {
      result.m_50mr = *clock_50mr;
    } else {
      return std::unexpected(ParseError::out_of_range);
    }

    // Parse full move counter
    if (const auto fmc = parse_u16(fmc_str); fmc && *fmc != 0 && *fmc < 10000) {
      result.m_ply = (*fmc - 1) * 2 + static_cast<u16>(result.m_stm.to_index());
    } else {
      return std::unexpected(ParseError::out_of_range);
    }

    result.m_since_null = 0;
    result.m_attack_table = result.calc_attacks_slow();

    if (const auto err = result.verify())
      return std::unexpected(*err);

    return result;
  }

  auto Position::unpack(const viri::PackedBoard& packed) -> std::expected<Position, ParseError> {
    Position result {};

    // Parse board
    {
      const auto piece_list = packed.piece_list();
      std::array<u8, 2> id {{0x01, 0x01}};
      usize i = 0;
      rose_assert(packed.occupied.popcount() <= 32);
      for (const Square sq : packed.occupied) {
        const viri::Piece ch = piece_list[i++];
        const Color color = viri::piece_color(ch);
        const PieceType ptype = viri::piece_type(ch);
        if (ptype == PieceType::k) {
          const u8 current_id = 0x00;
          if (const auto err = result.unsafe_put_piece(current_id, color, PieceType::k, sq))
            return std::unexpected(*err);
        } else {
          u8& current_id = id[color.to_index()];
          if (const auto err = result.unsafe_put_piece(current_id, color, ptype, sq))
            return std::unexpected(*err);
          current_id++;
        }
      }
    }

    // Parse Color
    result.m_stm = packed.stm();

    // Parse castling rights
    {
      const auto piece_list = packed.piece_list();
      usize i = 0;
      for (const Square sq : packed.occupied) {
        const viri::Piece ch = piece_list[i++];
        const Color color = viri::piece_color(ch);
        if (ch == viri::Piece::white_unmoved_rook || ch == viri::Piece::black_unmoved_rook) {
          const Square rook_sq = sq;
          const Square king_sq = result.king_sq(color);
          if (rook_sq.rank() != king_sq.rank() || king_sq.rank() != color.to_back_rank())
            return std::unexpected(ParseError::invalid_board);
          if (rook_sq.file() < king_sq.file())
            result.m_rook_info.set_aside(color, rook_sq);
          if (rook_sq.file() > king_sq.file())
            result.m_rook_info.set_hside(color, rook_sq);
        }
      }
    }

    // Parse enpassant square
    result.m_enpassant = packed.ep();

    // Parse 50mr clock
    result.m_50mr = packed.fifty_move_clock;

    // Parse ply
    rose_assert(packed.full_move_counter > 0);
    result.m_ply = (packed.full_move_counter - 1) * 2 + static_cast<u16>(result.m_stm.to_index());

    result.m_since_null = 0;
    result.m_attack_table = result.calc_attacks_slow();

    assert(!result.verify().has_value());

    return result;
  }

  auto Position::verify() const -> std::optional<ParseError> {
    if (!king_sq(Color::white).is_valid() || !king_sq(Color::black).is_valid())
      return ParseError::invalid_board;
    if (!attack_table(stm()).read(king_sq(!stm())).is_empty())
      return ParseError::nstm_king_in_check;
    if (enpassant().is_valid()) {
      if (enpassant().rank() != (m_stm == Color::white ? 5 : 2))
        return ParseError::invalid_enpassant_field;
      if (!place_at(enpassant()).is_empty())
        return ParseError::invalid_enpassant_field;

      const Place ep_victim = place_at(enpassant_victim_sq());
      if (ep_victim.color() == m_stm || ep_victim.ptype() != PieceType::p)
        return ParseError::invalid_enpassant_field;

      // Having two checkers is impossible. There are two possibilities for having two checkers:
      //
      // 1. A geometrical impossibility (I cannot produce a FEN showing this because this is literally impossible.)
      //    A double pawn push causes check in one of two ways:
      //    a. The pushed pawn checks the king.
      //    b. The pushed pawn reveals a slider that checks the king.
      //    It is impossible for both of these to be true, as that requires the squares to be co-linear:
      //    1. The slider
      //    2. The source square of the pawn
      //    3. One of the two squares the pawn is threatening at its destination
      //       (i.e. the king square where it can be checked by the pawn)
      //    A simple look at the geometry of the board demonstrates that this is impossible (the attack rays of
      //    a queen placed at the pawn source square will never pass through either square the king needs to be in).
      //
      // 2. An invalid prior board position (An invalid FEN is k3r3/8/8/3p4/4K3/8/8/8 w - d6 0 1.)
      //    The king was already in check and we obtain a second check after moving the pawn.
      //    This is clearly invalid as the prior position was invalid (nstm was in check).
      if (checkers().popcount() >= 2)
        return ParseError::invalid_enpassant_field;

      if (is_in_check() && !what_is(!m_stm, checkers().lsb()).is_slider() && checkers().lsb() != ep_victim.id())
        return ParseError::invalid_enpassant_field;
    }
    return std::nullopt;
  }

  auto Position::dump() const -> void {
    fmt::print("fen: {}\n", to_string(MoveFormat::frc));
    // m_attack_table:
    for (int c : {0, 1}) {
      fmt::print("m_attack_table[{}]:\n", c);
      for (int r = 7; r >= 0; r--) {
        for (int f = 0; f < 8; f++) {
          const Square sq = Square::from_file_and_rank(f, r);
          fmt::print("{:04x} ", m_attack_table[c].read(sq).raw);
        }
        fmt::print("\n");
      }
    }
    // m_board:
    {
      fmt::print("m_board:\n");
      for (int r = 7; r >= 0; r--) {
        for (int f = 0; f < 8; f++) {
          const Square sq = Square::from_file_and_rank(f, r);
          fmt::print("{:02x}:{} ", (u8)m_board[sq].raw, m_board[sq]);
        }
        fmt::print("\n");
      }
    }
    // m_piece_list:
    for (int c : {0, 1}) {
      fmt::print("m_piece_list[{}]: ", c);
      for (u8 id = 0; id < 16; id++) {
        fmt::print("{}:{} ", m_piece_list_ptype[c][PieceId {id}], m_piece_list_sq[c][PieceId {id}]);
      }
      fmt::print("\n");
    }
    fmt::print("m_rook_info: {:08x}\n", m_rook_info.raw);
    fmt::print("m_50mr: {}\n", m_50mr);
    fmt::print("m_ply: {}\n", m_ply);
    fmt::print("m_enpassant: {}\n", m_enpassant);
    fmt::print("m_stm: {}\n", m_stm);
    // calc_pin_info:
    {
      const auto [at, pinned] = calc_pin_info_slow();
      fmt::print("pinned-masked m_attack_table:\n");
      for (int r = 7; r >= 0; r--) {
        for (int f = 0; f < 8; f++) {
          const Square sq = Square::from_file_and_rank(f, r);
          fmt::print("{:04x} ", at[sq.raw].raw);
        }
        fmt::print("\n");
      }
      fmt::print("pinned:\n");
      for (int r = 7; r >= 0; r--) {
        for (int f = 0; f < 8; f++) {
          const Square sq = Square::from_file_and_rank(f, r);
          fmt::print("{} ", pinned.read(sq) ? 1 : 0);
        }
        fmt::print("\n");
      }
    }
  }

  auto Position::to_string(MoveFormat format) const -> std::string {
    std::string result;

    int blanks = 0;
    const auto emit_blanks = [&] {
      if (blanks != 0) {
        fmt::format_to(std::back_inserter(result), "{}", blanks);
        blanks = 0;
      }
    };

    for (i8 rank = 7; rank >= 0; rank--) {
      for (i8 file = 0; file < 8; file++) {
        const Square sq = Square::from_file_and_rank(file, rank);
        const Place p = m_board[sq];
        if (p.is_empty()) {
          blanks++;
        } else {
          emit_blanks();
          fmt::format_to(std::back_inserter(result), "{}", p);
        }
      }
      emit_blanks();
      if (rank != 0) {
        fmt::format_to(std::back_inserter(result), "/");
      }
    }

    fmt::format_to(std::back_inserter(result), " {} ", m_stm);

    if (m_rook_info.is_clear()) {
      fmt::format_to(std::back_inserter(result), "-");
    }
    if (m_rook_info.hside(Color::white).is_valid()) {
      const bool is_classical = format == MoveFormat::classical && m_rook_info.hside(Color::white).file() == 7;
      fmt::format_to(std::back_inserter(result), "{}", is_classical ? 'K' : static_cast<char>('A' + m_rook_info.hside(Color::white).file()));
    }
    if (m_rook_info.aside(Color::white).is_valid()) {
      const bool is_classical = format == MoveFormat::classical && m_rook_info.aside(Color::white).file() == 0;
      fmt::format_to(std::back_inserter(result), "{}", is_classical ? 'Q' : static_cast<char>('A' + m_rook_info.aside(Color::white).file()));
    }
    if (m_rook_info.hside(Color::black).is_valid()) {
      const bool is_classical = format == MoveFormat::classical && m_rook_info.hside(Color::black).file() == 7;
      fmt::format_to(std::back_inserter(result), "{}", is_classical ? 'k' : static_cast<char>('a' + m_rook_info.hside(Color::black).file()));
    }
    if (m_rook_info.aside(Color::black).is_valid()) {
      const bool is_classical = format == MoveFormat::classical && m_rook_info.aside(Color::black).file() == 0;
      fmt::format_to(std::back_inserter(result), "{}", is_classical ? 'q' : static_cast<char>('a' + m_rook_info.aside(Color::black).file()));
    }

    if (m_enpassant.is_valid()) {
      fmt::format_to(std::back_inserter(result), " {} ", m_enpassant);
    } else {
      fmt::format_to(std::back_inserter(result), " - ");
    }

    fmt::format_to(std::back_inserter(result), "{} {}", m_50mr, full_move_counter());

    return result;
  }

  auto Position::to_viri(viri::GameResult result) const -> viri::PackedBoard {
    viri::PackedBoard packed;
    packed.occupied = board().occupied_bitboard();

    const auto pieces = [&] {
      std::array<viri::Piece, 32> pieces {};
      int i = 0;
      for (const Square sq : packed.occupied) {
        const Place p = place_at(sq);
        pieces[i++] = viri::to_piece(p.color(), p.ptype(), sq, m_rook_info);
      }
      return pieces;
    }();

    for (int i = 0; i < 16; i++) {
      packed.packed_piece_list[i] = std::to_underlying(pieces[i * 2]) | (std::to_underlying(pieces[i * 2 + 1]) << 4);
    }

    packed.stm_ep = stm().to_msb8() | (enpassant().is_valid() ? enpassant().raw : 64);
    packed.fifty_move_clock = fifty_move_clock();
    packed.full_move_counter = full_move_counter();
    packed.score = 0;
    packed.result = result;
    packed.padding = 0;

    return packed;
  }
}  // namespace rose
