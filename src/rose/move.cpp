#include "rose/move.hpp"

#include "rose/common.hpp"
#include "rose/position.hpp"
#include "rose/square.hpp"
#include "rose/viri.hpp"

#include <cmath>
#include <expected>
#include <string_view>

namespace rose {

  auto Move::parse(std::string_view str, MoveFormat format, const Position& context) -> std::expected<Move, ParseError> {
    if (str.size() != 4 && str.size() != 5)
      return std::unexpected(ParseError::invalid_length);

    const auto from = Square::parse(str.substr(0, 2));
    if (!from)
      return std::unexpected(from.error());

    const auto to = Square::parse(str.substr(2, 2));
    if (!to)
      return std::unexpected(to.error());

    if (str.size() == 4)
      return parse(*from, *to, std::nullopt, format, context);

    const auto promo = PieceType::parse(str[4]);
    if (!promo)
      return std::unexpected(ParseError::invalid_char);

    return parse(*from, *to, std::get<PieceType>(*promo), format, context);
  }

  auto Move::parse(viri::Move vm, const Position& context) -> std::expected<Move, ParseError> {
    const auto result = vm.type() == viri::MoveType::promotion ? parse(vm.from(), vm.to(), vm.ptype(), MoveFormat::frc, context) :
                                                                 parse(vm.from(), vm.to(), std::nullopt, MoveFormat::frc, context);

    if (!result)
      return std::unexpected(result.error());

    switch (vm.type()) {
    case viri::MoveType::normal:
      if (result->flags() != MoveFlags::normal && result->flags() != MoveFlags::double_push && result->flags() != MoveFlags::cap_normal)
        return std::unexpected(ParseError::inconsistency);
      return result;
    case viri::MoveType::castling:
      if (!result->is_castle())
        return std::unexpected(ParseError::inconsistency);
      return result;
    case viri::MoveType::promotion:
      if (!result->is_promo())
        return std::unexpected(ParseError::inconsistency);
      return result;
    case viri::MoveType::en_passant:
      if (!result->is_enpassant())
        return std::unexpected(ParseError::inconsistency);
      return result;
    }
  }

  auto Move::parse(Square from, Square to, std::optional<PieceType> promo, MoveFormat format, const Position& context)
    -> std::expected<Move, ParseError> {
    const bool classical = format == MoveFormat::classical;

    if (promo && !promo->is_valid_promo())
      return std::unexpected(ParseError::invalid_char);

    const Color stm = context.stm();

    const Place src_place = context.board()[from];
    const Place dest_place = context.board()[to];

    const PieceType ptype = src_place.ptype();
    const bool capture = !dest_place.is_empty();

    if (src_place.color() != stm)
      return std::unexpected(ParseError::color_violation);

    if (!promo.has_value()) {
      if (ptype == PieceType::p) {
        if (context.enpassant() == to)
          return make(from, to, MoveFlags::enpassant);
        if (std::abs(from.raw - to.raw) == 16)
          return make(from, to, MoveFlags::double_push);
      }
      if (ptype == PieceType::k && to.rank() == stm.to_back_rank() && from.rank() == stm.to_back_rank()) {
        if (to == context.rook_info().aside(stm))
          return make(from, to, MoveFlags::castle_aside);
        if (to == context.rook_info().hside(stm))
          return make(from, to, MoveFlags::castle_hside);
        if (classical && from.file() == 4 && to.file() == 2 && context.rook_info().aside(stm).is_valid())
          return make(from, context.rook_info().aside(stm), MoveFlags::castle_aside);
        if (classical && from.file() == 4 && to.file() == 6 && context.rook_info().hside(stm).is_valid())
          return make(from, context.rook_info().hside(stm), MoveFlags::castle_hside);
      }
      return make(from, to, capture ? MoveFlags::cap_normal : MoveFlags::normal);
    }

    // This check needs to be here because castling = king captures rook.
    if (capture && dest_place.color() == stm)
      return std::unexpected(ParseError::color_violation);

    const auto mf = [&]() -> std::expected<MoveFlags, ParseError> {
      switch (promo.value().raw) {
      case PieceType::n:
        return capture ? MoveFlags::cap_promo_n : MoveFlags::promo_n;
      case PieceType::b:
        return capture ? MoveFlags::cap_promo_b : MoveFlags::promo_b;
      case PieceType::r:
        return capture ? MoveFlags::cap_promo_r : MoveFlags::promo_r;
      case PieceType::q:
        return capture ? MoveFlags::cap_promo_q : MoveFlags::promo_q;
      default:
        return std::unexpected(ParseError::invalid_char);
      }
    }();
    if (!mf)
      return std::unexpected(mf.error());
    return make(from, to, mf.value());
  }

}  // namespace rose
