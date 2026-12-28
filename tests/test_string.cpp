#include "rose/util/assert.hpp"
#include "rose/util/string.hpp"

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

auto main() -> int {
  string_split_tests();
  return 0;
}
