#pragma once

#include "rose/common.hpp"

#include <string_view>

namespace rose {

  // clang-format off
#define rose_define_tunable_marker(postfix)                                                                                                          \
  constexpr auto operator""##postfix(unsigned long long value) -> i32 {                                                                              \
    return static_cast<i32>(value);                                                                                                                  \
  }                                                                                                                                                  \
                                                                                                                                                     \
  constexpr auto operator""##postfix(long double value) -> f64 {                                                                                     \
    return static_cast<f64>(value);                                                                                                                  \
  }
  // clang-format on

  rose_define_tunable_marker(_z);

}  // namespace rose

namespace rose::tune {

  // clang-format off
#define for_each_rose_tunable(x) \
x(f64, search06, 2.2, 0, 4.4, 0.22, 0.002) \
x(f64, search07, 2.0, 0, 4.0, 0.2, 0.002) \
x(f64, search08, 1.5, 0, 3.0, 0.15, 0.002) \
x(f64, search09, 0.5, 0, 1.0, 0.05, 0.002) \
x(f64, search10, 0.05116902193882232, 0, 0.10233804387764, 0.0051169021938822, 0.002) \
x(f64, search11, 0.592028611604442, 0, 1.1840572232089, 0.059202861160444, 0.002) \
x(f64, search12, 0.04828987665300888, 0, 0.096579753306018, 0.0048289876653009, 0.002) \
x(f64, search13, 0.667434450591335, 0, 1.3348689011827, 0.066743445059134, 0.002) \
x(i32, mp00, -163, -326, 0, 16.3, 0.002) \
x(i32, mp01, 9480, 0, 18960, 948.0, 0.002) \
x(i32, mp02, 103, 0, 206, 10.3, 0.002) \
x(i32, mp03, 280, 0, 560, 28.0, 0.002) \
x(i32, mp04, 355, 0, 710, 35.5, 0.002) \
x(i32, mp05, 474, 0, 948, 47.4, 0.002) \
x(i32, mp06, 1009, 0, 2018, 100.9, 0.002) \
x(i32, search00, 16, 0, 32, 1.6, 0.002) \
x(i32, search01, 7, 0, 14, 0.7, 0.002) \
x(i32, search02, 768, 0, 1536, 76.8, 0.002) \
x(i32, search03, 768, 0, 1536, 76.8, 0.002) \
x(i32, search04, 17, 0, 34, 1.7, 0.002) \
x(i32, search05, 28, 0, 56, 2.8, 0.002) \
x(i32, search14, 59, 0, 118, 5.9, 0.002) \
x(i32, search15, 4, 0, 8, 0.4, 0.002) \
x(i32, search16, 548, 0, 1096, 54.8, 0.002) \
x(i32, search17, 4754, 0, 9508, 475.4, 0.002) \
x(i32, search18, 344, 0, 688, 34.4, 0.002) \
x(i32, search19, 768, 0, 1536, 76.8, 0.002) \
x(i32, search20, 420, 0, 840, 42.0, 0.002) \
x(i32, search21, 794, 0, 1588, 79.4, 0.002) \
x(i32, search22, 1525, 0, 3050, 152.5, 0.002) \
x(i32, search23, 21, 0, 42, 2.1, 0.002) \
x(i32, search24, 131, 0, 262, 13.1, 0.002) \
x(i32, search25, 4415, 0, 8830, 441.5, 0.002) \
x(i32, search26, 953, 0, 1906, 95.3, 0.002) \
x(i32, search27, 526, 0, 1052, 52.6, 0.002) \
x(i32, search28, 550, 0, 1100, 55.0, 0.002) \
x(i32, search29, 356, 0, 712, 35.6, 0.002) \
x(i32, search30, 267, 0, 534, 26.7, 0.002) \
x(i32, search31, 104, 0, 208, 10.4, 0.002) \
x(i32, search32, -1007, -2014, 0, 100.7, 0.002) \
x(i32, search33, 32, 0, 64, 3.2, 0.002) \
x(i32, search34, 49, 0, 98, 4.9, 0.002) \
x(i32, search35, 34, 0, 68, 3.4, 0.002) \
x(i32, search36, -73, -146, 0, 7.3, 0.002) \
x(i32, search37, 1021, 0, 2042, 102.1, 0.002) \
x(i32, search38, 180, 0, 360, 18.0, 0.002) \
x(i32, search39, 2255, 0, 4510, 225.5, 0.002) \
x(i32, search40, 214, 0, 428, 21.4, 0.002) \
x(i32, search41, 970, 0, 1940, 97.0, 0.002) \
x(i32, search42, 132, 0, 264, 13.2, 0.002) \
x(i32, search43, 937, 0, 1874, 93.7, 0.002) \
x(i32, search44, 844, 0, 1688, 84.4, 0.002) \
x(i32, search45, 163, 0, 326, 16.3, 0.002) \
x(i32, search46, 74, 0, 148, 7.4, 0.002) \
x(i32, search47, 1529, 0, 3058, 152.9, 0.002) \
x(i32, search48, 78, 0, 156, 7.8, 0.002) \
x(i32, search49, 29, 0, 58, 2.9, 0.002) \
x(i32, search50, 1073, 0, 2146, 107.3, 0.002) \
x(i32, search51, 153, 0, 306, 15.3, 0.002) \
x(i32, search52, 76, 0, 152, 7.6, 0.002) \
x(i32, search53, 1614, 0, 3228, 161.4, 0.002) \
x(i32, search54, 65, 0, 130, 6.5, 0.002) \
x(i32, search55, 28, 0, 56, 2.8, 0.002) \
x(i32, search56, 944, 0, 1888, 94.4, 0.002) \
x(i32, search57, 164, 0, 328, 16.4, 0.002) \
x(i32, search58, 87, 0, 174, 8.7, 0.002) \
x(i32, search59, 1705, 0, 3410, 170.5, 0.002) \
x(i32, search60, 83, 0, 166, 8.3, 0.002) \
x(i32, search61, 28, 0, 56, 2.8, 0.002) \
x(i32, search62, 897, 0, 1794, 89.7, 0.002) \
x(i32, search63, 137, 0, 274, 13.7, 0.002) \
x(i32, search64, 74, 0, 148, 7.4, 0.002) \
x(i32, search65, 1463, 0, 2926, 146.3, 0.002) \
x(i32, search66, 98, 0, 196, 9.8, 0.002) \
x(i32, search67, 34, 0, 68, 3.4, 0.002) \
x(i32, search68, 1123, 0, 2246, 112.3, 0.002) \
x(i32, search69, 167, 0, 334, 16.7, 0.002) \
x(i32, search70, 16, 0, 32, 1.6, 0.002) \
x(i32, search71, 16, 0, 32, 1.6, 0.002) \
x(i32, search72, 24, 0, 48, 2.4, 0.002) \
x(i32, search73, 32, 0, 64, 3.2, 0.002) \
x(i32, search74, 912, 0, 1824, 91.2, 0.002) \
x(i32, see00, 10000, 0, 20000, 1000.0, 0.002) \
x(i32, see01, 100, 0, 200, 10.0, 0.002) \
x(i32, see02, 300, 0, 600, 30.0, 0.002) \
x(i32, see03, 300, 0, 600, 30.0, 0.002) \
x(i32, see04, 500, 0, 1000, 50.0, 0.002) \
x(i32, see05, 900, 0, 1800, 90.0, 0.002) \
  /* End of Tunables */
  // clang-format on

#define rose_define_tunable_template(T, n, v, ...) inline T n = v;
  for_each_rose_tunable(rose_define_tunable_template);
#undef rose_define_tunable_template

  auto uci_print_options() -> void;
  auto uci_parse_option(std::string_view name, std::string_view value) -> bool;

}  // namespace rose::tune
