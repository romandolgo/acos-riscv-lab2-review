#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <iosfwd>

#include "cache.hpp"

namespace riscv {

struct MachineState {
    std::uint32_t pc = 0;
    std::array<std::uint32_t, 32> registers{};
    Memory memory = Memory(MEMORY_SIZE);
};

struct DumpOptions {
    std::filesystem::path path;
    std::uint32_t address;
    std::uint32_t size;
};

MachineState read_snapshot(const std::filesystem::path& path);
void write_snapshot(std::ostream& output, const DumpOptions& options, const MachineState& state);

}
