#include "rose/util/assert.hpp"
#include "rose/util/static_vector.hpp"

#include <compare>
#include <set>
#include <utility>

using namespace rose;

namespace {
  struct Tracked {
    inline static std::set<const Tracked*> live;

    int value = 0;

    Tracked() {
      rose_assert(live.insert(this).second, "default construction over a live object");
    }

    explicit Tracked(int v) :
        value(v) {
      rose_assert(live.insert(this).second, "construction over a live object");
    }

    Tracked(const Tracked& other) :
        value(other.value) {
      rose_assert(live.insert(this).second, "copy construction over a live object");
    }

    Tracked(Tracked&& other) :
        value(other.value) {
      rose_assert(live.insert(this).second, "move construction over a live object");
      other.value = -1;
    }

    auto operator=(const Tracked&) -> Tracked& = default;
    auto operator=(Tracked&&) -> Tracked& = default;

    ~Tracked() {
      rose_assert(live.erase(this) == 1, "destruction of a non-live object");
    }

    auto operator==(const Tracked&) const -> bool = default;
    auto operator<=>(const Tracked&) const -> std::strong_ordering = default;
  };
}  // namespace

auto test_move_constructor_and_assignment() -> void {
  rose_assert(Tracked::live.empty());
  {
    StaticVector<Tracked, 4> a;
    a.push_back(Tracked {1});
    a.push_back(Tracked {2});
    rose_assert(Tracked::live.size() == 2);

    StaticVector<Tracked, 4> b = std::move(a);
    rose_assert(b.size() == 2);
    rose_assert(a.empty());
    rose_assert(b[0].value == 1);
    rose_assert(b[1].value == 2);
    rose_assert(Tracked::live.size() == 2);

    StaticVector<Tracked, 4> c;
    c.push_back(Tracked {3});
    rose_assert(Tracked::live.size() == 3);

    c = std::move(b);
    rose_assert(c.size() == 2);
    rose_assert(b.empty());
    rose_assert(c[0].value == 1);
    rose_assert(c[1].value == 2);
    rose_assert(Tracked::live.size() == 2);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wself-assign-overloaded"
#pragma clang diagnostic ignored "-Wself-move"

    c = std::move(c);  // intentional self move test

#pragma clang diagnostic pop

    rose_assert(c.size() == 2);
    rose_assert(c[0].value == 1);
    rose_assert(c[1].value == 2);
    rose_assert(Tracked::live.size() == 2);
  }
  rose_assert(Tracked::live.empty());
}

auto test_clear_and_pop_back() -> void {
  rose_assert(Tracked::live.empty());
  {
    StaticVector<Tracked, 4> a;
    a.push_back(Tracked {1});
    a.push_back(Tracked {2});
    rose_assert(Tracked::live.size() == 2);

    a.pop_back();
    rose_assert(Tracked::live.size() == 1);

    a.clear();
    rose_assert(Tracked::live.empty());

    a.push_back(Tracked {3});
    rose_assert(Tracked::live.size() == 1);
  }
  rose_assert(Tracked::live.empty());
}

auto test_copy() -> void {
  rose_assert(Tracked::live.empty());
  {
    StaticVector<Tracked, 4> a;
    a.push_back(Tracked {1});
    a.push_back(Tracked {2});

    {
      StaticVector<Tracked, 4> b = a;
      rose_assert(Tracked::live.size() == 4);
      rose_assert(b[0].value == 1);
      rose_assert(b[1].value == 2);
    }
    rose_assert(Tracked::live.size() == 2);

    {
      StaticVector<Tracked, 4> c;
      c.push_back(Tracked {9});
      rose_assert(Tracked::live.size() == 3);

      c = a;
      rose_assert(c.size() == 2);
      rose_assert(c[0].value == 1);
      rose_assert(c[1].value == 2);
      rose_assert(Tracked::live.size() == 4);
    }
    rose_assert(Tracked::live.size() == 2);

    {
      StaticVector<Tracked, 4> larger;
      larger.push_back(Tracked {7});
      larger.push_back(Tracked {8});
      larger.push_back(Tracked {9});
      rose_assert(Tracked::live.size() == 5);

      larger = a;
      rose_assert(larger.size() == 2);
      rose_assert(larger[0].value == 1);
      rose_assert(larger[1].value == 2);
      rose_assert(Tracked::live.size() == 4);
    }
    rose_assert(Tracked::live.size() == 2);
  }
  rose_assert(Tracked::live.empty());
}

auto test_append_and_resize() -> void {
  rose_assert(Tracked::live.empty());
  {
    StaticVector<Tracked, 4> a;
    a.push_back(Tracked {1});
    a.push_back(Tracked {2});

    {
      StaticVector<Tracked, 4> b;
      b.push_back(Tracked {3});
      b.push_back(Tracked {4});
      a.append(std::move(b));
      rose_assert(b.empty());
      rose_assert(a.size() == 4);
      rose_assert(Tracked::live.size() == 4);
    }
    rose_assert(Tracked::live.size() == 4);

    a.resize(1);
    rose_assert(Tracked::live.size() == 1);

    a.resize(3);
    rose_assert(Tracked::live.size() == 3);

    a.clear();
    rose_assert(Tracked::live.empty());
  }
  rose_assert(Tracked::live.empty());
}

auto main() -> int {
  test_move_constructor_and_assignment();
  test_clear_and_pop_back();
  test_copy();
  test_append_and_resize();
  return 0;
}
