#include "rose/util/assert.hpp"
#include "rose/util/string.hpp"

#include <optional>
#include <string>
#include <tuple>
#include <vector>

using namespace rose;

auto string_split_tests() -> void {
  const std::vector<std::tuple<std::string, char, std::vector<std::string>>> cases {
    {"foo", ',', {"foo"}},
    {"a,b,c", ',', {"a", "b", "c"}},
    {"0:", ':', {"0", ""}},
    {":0", ':', {"", "0"}},
    {"0::1", ':', {"0", "", "1"}},
    {":", ':', {"", ""}},
    {"", ':', {}},
  };

  for (const auto [input, delim, output] : cases)
    rose_assert(output == string_split(input, delim));
}

auto parse_int_tests() -> void {
  const std::vector<std::tuple<std::string, std::optional<int>>> cases {
    {"0", 0},
    {"123", 123},
    {"x", std::nullopt},
    {"89ab", std::nullopt},
    {"12345678901234567890", std::nullopt},
  };

  for (const auto [input, output] : cases)
    rose_assert(output == parse_int(input));
}

auto main() -> int {
  string_split_tests();
  parse_int_tests();
  return 0;
}
