#include "cache.hpp"

#include <algorithm>
#include <stdexcept>

namespace riscv {
namespace {

void check_access(std::uint32_t address, std::size_t size) {
    if (size != 1 && size != 2 && size != 4) {
        throw std::invalid_argument("Invalid memory access size");
    }
    if (!memory_contains(address, size)) {
        throw std::out_of_range("Memory access is out of range");
    }
    if (address % size != 0) {
        throw std::invalid_argument("Memory access is not aligned");
    }
}

}

Cache::Cache(Memory& memory, ReplacementPolicy policy) : memory_(memory), policy_(policy) {
    if (memory_.size() != MEMORY_SIZE) {
        throw std::invalid_argument("Cache requires exactly MEMORY_SIZE bytes");
    }
}

std::uint32_t Cache::fetch(std::uint32_t address) {
    return read(address, AccessWidth::Word, statistics_.instructions);
}

std::uint32_t Cache::load(std::uint32_t address, AccessWidth width) {
    return read(address, width, statistics_.data);
}

std::uint32_t Cache::read(std::uint32_t address, AccessWidth width, AccessStatistics& statistics) {
    const auto size = static_cast<std::size_t>(width);
    check_access(address, size);
    const auto& line = access(address, statistics);
    const auto offset = address & (CACHE_LINE_SIZE - 1);

    std::uint32_t result = 0;
    for (std::size_t i = 0; i < size; ++i) {
        result |= std::uint32_t{line.bytes[offset + i]} << (8 * i);
    }
    return result;
}

void Cache::store(std::uint32_t address, AccessWidth width, std::uint32_t value) {
    const auto size = static_cast<std::size_t>(width);
    check_access(address, size);
    auto& line = access(address, statistics_.data);
    const auto offset = address & (CACHE_LINE_SIZE - 1);

    for (std::size_t i = 0; i < size; ++i) {
        line.bytes[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
    line.dirty = true;
}

void Cache::flush() {
    for (std::size_t index = 0; index < sets_.size(); ++index) {
        for (auto& line : sets_[index]) {
            write_back(index, line);
        }
    }
}

const CacheStatistics& Cache::statistics() const {
    return statistics_;
}

Cache::Line& Cache::access(std::uint32_t address, AccessStatistics& statistics) {
    const auto set_index = (address >> CACHE_OFFSET_LEN) & (CACHE_SET_COUNT - 1);
    const auto tag = address >> (CACHE_OFFSET_LEN + CACHE_INDEX_LEN);
    auto& set = sets_[set_index];

    ++statistics.accesses;
    for (auto& line : set) {
        if (line.valid && line.tag == tag) {
            ++statistics.hits;
            touch(set, line);
            return line;
        }
    }

    auto& line = replacement(set);
    write_back(set_index, line);
    const auto base = address & ~(CACHE_LINE_SIZE - 1);
    std::copy_n(memory_.data() + base, CACHE_LINE_SIZE, line.bytes.begin());
    line.tag = tag;
    line.valid = true;
    touch(set, line);
    return line;
}

Cache::Line& Cache::replacement(Set& set) {
    if constexpr (CACHE_WAY == 1) {
        return set.front();
    }
    const auto empty = std::ranges::find(set, false, &Line::valid);
    if (empty != set.end()) {
        return *empty;
    }
    if (policy_ == ReplacementPolicy::Lru) {
        return *std::ranges::min_element(set, {}, &Line::last_access);
    }
    return *std::ranges::find(set, false, &Line::recently_used);
}

void Cache::touch(Set& set, Line& line) {
    if (policy_ == ReplacementPolicy::Lru) {
        line.last_access = ++clock_;
        return;
    }

    line.recently_used = true;
    if (std::ranges::all_of(set, &Line::recently_used)) {
        for (auto& other : set) {
            other.recently_used = false;
        }
        line.recently_used = true;
    }
}

void Cache::write_back(std::size_t set_index, Line& line) {
    if (!line.dirty) {
        return;
    }
    const auto base = ((line.tag << CACHE_INDEX_LEN) | set_index) << CACHE_OFFSET_LEN;
    std::ranges::copy(line.bytes, memory_.data() + base);
    line.dirty = false;
}

}
