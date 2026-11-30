#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace riscv {

inline constexpr std::size_t MEMORY_SIZE = 512uz * 1024;
inline constexpr std::size_t CACHE_SIZE = 2uz * 1024;
inline constexpr std::size_t CACHE_INDEX_LEN = 4;
inline constexpr std::size_t CACHE_OFFSET_LEN = 5;
inline constexpr std::size_t CACHE_LINE_SIZE = std::size_t{1} << CACHE_OFFSET_LEN;
inline constexpr std::size_t CACHE_LINE_COUNT = CACHE_SIZE / CACHE_LINE_SIZE;
inline constexpr std::size_t CACHE_SET_COUNT = std::size_t{1} << CACHE_INDEX_LEN;
inline constexpr std::size_t CACHE_WAY = CACHE_LINE_COUNT / CACHE_SET_COUNT;
inline constexpr std::size_t ADDRESS_LEN = std::bit_width(MEMORY_SIZE - 1);
inline constexpr std::size_t CACHE_TAG_LEN = ADDRESS_LEN - CACHE_INDEX_LEN - CACHE_OFFSET_LEN;

static_assert(std::has_single_bit(MEMORY_SIZE));
static_assert(CACHE_LINE_SIZE >= 4);
static_assert(CACHE_WAY > 0);
static_assert(CACHE_SIZE == CACHE_SET_COUNT * CACHE_WAY * CACHE_LINE_SIZE);
static_assert(ADDRESS_LEN >= CACHE_INDEX_LEN + CACHE_OFFSET_LEN);

using Memory = std::vector<std::uint8_t>;

constexpr bool memory_contains(std::uint32_t address, std::size_t size) {
    return address <= MEMORY_SIZE && size <= MEMORY_SIZE - address;
}

enum class ReplacementPolicy {
    Lru,
    BitPlru,
};

enum class AccessWidth : std::size_t {
    Byte = 1,
    Halfword = 2,
    Word = 4,
};

struct AccessStatistics {
    std::uint64_t accesses = 0;
    std::uint64_t hits = 0;
};

struct CacheStatistics {
    AccessStatistics instructions;
    AccessStatistics data;
};

class Cache {
  public:
    Cache(Memory& memory, ReplacementPolicy policy);

    std::uint32_t fetch(std::uint32_t address);
    std::uint32_t load(std::uint32_t address, AccessWidth width);
    void store(std::uint32_t address, AccessWidth width, std::uint32_t value);
    void flush();
    [[nodiscard]] const CacheStatistics& statistics() const;

  private:
    struct Line {
        std::array<std::uint8_t, CACHE_LINE_SIZE> bytes{};
        std::uint32_t tag = 0;
        std::uint64_t last_access = 0;
        bool valid = false;
        bool dirty = false;
        bool recently_used = false;
    };

    using Set = std::array<Line, CACHE_WAY>;

    std::uint32_t read(std::uint32_t address, AccessWidth width, AccessStatistics& statistics);
    Line& access(std::uint32_t address, AccessStatistics& statistics);
    Line& replacement(Set& set);
    void touch(Set& set, Line& line);
    void write_back(std::size_t set_index, Line& line);

    Memory& memory_;
    ReplacementPolicy policy_;
    std::array<Set, CACHE_SET_COUNT> sets_{};
    CacheStatistics statistics_{};
    std::uint64_t clock_ = 0;
};

}
