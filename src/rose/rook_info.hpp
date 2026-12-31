#pragma once

#include "rose/common.hpp"
#include "rose/square.hpp"

namespace rose {

  struct RookInfo {
    u32 raw = 0x80808080;

    constexpr auto half(Color color) const -> u16 {
      return static_cast<u16>(raw >> (color.to_index() * 16));
    }

    constexpr auto aside(Color color) const -> Square {
      return Square {static_cast<u8>(half(color))};
    }

    constexpr auto hside(Color color) const -> Square {
      return Square {static_cast<u8>(half(color) >> 8)};
    }

    constexpr auto set_aside(Color color, Square sq) -> void {
      rose_assert(sq.is_valid());
      raw &= ~(static_cast<u32>(0x00FF) << (color.to_index() * 16));
      raw |= static_cast<u32>(sq.raw) << (color.to_index() * 16);
    }

    constexpr auto set_hside(Color color, Square sq) -> void {
      rose_assert(sq.is_valid());
      raw &= ~(static_cast<u32>(0xFF00) << (color.to_index() * 16));
      raw |= static_cast<u32>(sq.raw) << (color.to_index() * 16 + 8);
    }

    constexpr auto clear(Color color) -> void {
      raw |= static_cast<u32>(0x8080) << (color.to_index() * 16);
    }

    constexpr auto to_vector() const -> u8x16 {
#if LPS2_ARCH_SSE4_2
      return u8x16 {_mm_cvtsi32_si128(std::bit_cast<int>(raw))};
#else
      u8x16 result {};
      std::memcpy(&result, &raw, sizeof(u32));
      return result;
#endif
    }

    constexpr auto unset(Color color, Square sq) -> void {
      rose_assert(sq.is_valid());
      const u8x16 x = to_vector();
      const m8x16 mask = x.eq(u8x16::splat(sq.raw));
      const u8x16 y = mask.select(x, u8x16::splat(0x80));
#if LPS2_ARCH_SSE4_2
      raw = std::bit_cast<u32>(_mm_cvtsi128_si32(y.raw));
#else
      raw = y.extract_aligned<u32, 0>();
#endif
    }

    constexpr auto has(Square sq) const -> bool {
      rose_assert(sq.is_valid());
      return to_vector().eq(u8x16::splat(sq.raw)).to_bits() & 0b1111;
    }

    constexpr auto is_clear() const -> bool {
      return to_index() == 0;
    }

    constexpr auto to_index() const -> usize {
#if LPS2_ARCH_AVX2
      return _pext_u32(~raw, 0x80808080);
#else
      return ((~raw & 0x80808080) * 0x00204081) >> 28;
#endif
    }

    constexpr auto operator==(const RookInfo&) const -> bool = default;
  };

}  // namespace rose
