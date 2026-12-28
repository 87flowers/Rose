#pragma once

#include "rose/common.hpp"
#include "rose/util/assert.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace rose {

  // TODO: Replace with std::inplace_vector when availablity improves.

  template<typename T, usize cap>
  class StaticVector {
  public:
    using value_type = T;
    using iterator = T*;
    using const_iterator = const T*;
    using size_type = usize;

    constexpr StaticVector() = default;

    constexpr StaticVector(const StaticVector& other) :
        len(other.len) {
      std::uninitialized_copy(other.begin(), other.end(), begin());
    }

    constexpr StaticVector(StaticVector&& other) {
      std::uninitialized_move(other.begin(), other.end(), begin());
      len = other.len;
      other.clear();
    }

    ~StaticVector() {
      clear();
    }

    constexpr StaticVector& operator=(const StaticVector& other) {
      if (this == &other)
        return *this;
      if (other.len > len) {
        std::copy_n(other.begin(), len, begin());
        std::uninitialized_copy(other.begin() + len, other.end(), end());
        len = other.len;
      } else {
        std::copy(other.begin(), other.end(), begin());
        resize(other.len);
      }
      return *this;
    }

    constexpr StaticVector& operator=(StaticVector&& other) {
      if (this == &other)
        return *this;
      if (other.len > len) {
        std::move(other.begin(), other.begin() + len, begin());
        std::uninitialized_move(other.begin() + len, other.end(), end());
        len = other.len;
      } else {
        std::move(other.begin(), other.end(), begin());
        resize(other.len);
      }
      other.clear();
      return *this;
    }

    constexpr auto push_back(const T& value) -> iterator {
      rose_assert(len < cap);
      T* result = std::construct_at(begin() + len, value);
      len++;
      return result;
    }

    constexpr auto pop_back() -> void {
      rose_assert(!empty());
      std::destroy_at(&back());
      len--;
    }

    constexpr auto append(StaticVector&& other) -> void {
      rose_assert(len + other.len <= cap);
      std::uninitialized_move(other.begin(), other.end(), end());
      len += other.len;
      other.clear();
    }

    constexpr auto clear() -> void {
      std::destroy_n(begin(), len);
      len = 0;
    }

    constexpr auto size() const -> usize {
      return len;
    }

    constexpr auto capacity() const -> usize {
      return cap;
    }

    constexpr auto empty() const -> bool {
      return len == 0;
    }

    constexpr auto resize(usize new_size) -> void {
      rose_assert(new_size <= cap);
      if (new_size <= len) {
        std::destroy(begin() + new_size, end());
      } else {
        std::uninitialized_value_construct(end(), begin() + new_size);
      }
      len = new_size;
    }

    constexpr auto operator[](usize index) -> T& {
      rose_assert(index < len);
      return data()[index];
    }

    constexpr auto operator[](usize index) const -> const T& {
      rose_assert(index < len);
      return data()[index];
    }

    constexpr auto data() -> T* {
      return reinterpret_cast<T*>(storage.data());
    }

    constexpr auto data() const -> const T* {
      return reinterpret_cast<const T*>(storage.data());
    }

    constexpr auto begin() -> iterator {
      return data();
    }

    constexpr auto begin() const -> const_iterator {
      return data();
    }

    constexpr auto cbegin() const -> const_iterator {
      return begin();
    }

    constexpr auto end() -> iterator {
      return data() + len;
    }

    constexpr auto end() const -> const_iterator {
      return data() + len;
    }

    constexpr auto cend() const -> const_iterator {
      return end();
    }

    constexpr auto front() -> T& {
      rose_assert(!empty());
      return data()[0];
    }

    constexpr auto front() const -> const T& {
      rose_assert(!empty());
      return data()[0];
    }

    constexpr auto back() -> T& {
      rose_assert(!empty());
      return data()[len - 1];
    }

    constexpr auto back() const -> const T& {
      rose_assert(!empty());
      return data()[len - 1];
    }

    friend constexpr auto operator==(const StaticVector& first, const StaticVector& second) -> bool {
      return std::equal(first.begin(), first.end(), second.begin(), second.end());
    }

    friend constexpr auto operator<=>(const StaticVector& first, const StaticVector& second) -> std::strong_ordering {
      return std::lexicographical_compare_three_way(first.begin(), first.end(), second.begin(), second.end());
    }

  protected:
    usize len = 0;
    alignas(T) std::array<std::byte, cap * sizeof(T)> storage;
  };

}  // namespace rose
