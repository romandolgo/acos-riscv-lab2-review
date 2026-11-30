#pragma once

#include <cstdint>
#include <iosfwd>

namespace riscv {

struct Instruction;

void write_trace(std::ostream& output, std::uint32_t pc, const Instruction& instruction);

}
