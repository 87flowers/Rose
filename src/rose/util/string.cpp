#include "rose/util/string.hpp"

#include "rose/common.hpp"

#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace rose {

  auto string_split(std::string text, char delim) -> std::vector<std::string> {
    if (text.empty())
      return {};

    std::vector<std::string> v;
    usize i = 0;

    while (true) {
      const auto j = text.find(delim, i);
      if (j == std::string::npos) {
        v.push_back(text.substr(i));
        break;
      }
      v.push_back(text.substr(i, j - i));
      i = j + 1;
    }

    return v;
  }

  template<typename Int>
  auto parse_integer(std::string_view str) -> std::optional<Int> {
    bool negate = false;
    Int result = 0;
    usize i = 0;

    if (str.size() == 0)
      return std::nullopt;

    if (str[0] == '-') {
      if (!std::is_signed_v<Int> || str.size() == 1)
        return std::nullopt;
      negate = true;
      i = 1;
    }

    for (; i < str.size(); i++) {
      if (str[i] < '0' || str[i] > '9')
        return std::nullopt;
      if (__builtin_mul_overflow(result, static_cast<Int>(10), &result))
        return std::nullopt;
      if (__builtin_add_overflow(result, static_cast<Int>(str[i] - '0'), &result))
        return std::nullopt;
    }

    if constexpr (std::is_signed_v<Int>) {
      return negate ? -result : result;
    } else {
      return result;
    }
  }

  auto parse_int(std::string_view str) -> std::optional<int> {
    return parse_integer<int>(str);
  }

  auto parse_u16(std::string_view str) -> std::optional<u16> {
    return parse_integer<u16>(str);
  }

  auto parse_u32(std::string_view str) -> std::optional<u32> {
    return parse_integer<u32>(str);
  }

  auto parse_u64(std::string_view str) -> std::optional<u64> {
    return parse_integer<u64>(str);
  }

  auto parse_i32(std::string_view str) -> std::optional<i32> {
    return parse_integer<i32>(str);
  }

  auto parse_usize(std::string_view str) -> std::optional<usize> {
    return parse_integer<usize>(str);
  }

  auto parse_f64(std::string_view str) -> std::optional<f64> {
    f64 result;
    const auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), result);
    if (ec != std::errc {} || ptr != str.data() + str.size())
      return std::nullopt;
    return result;
  }

}  // namespace rose
