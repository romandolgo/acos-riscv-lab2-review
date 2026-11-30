#include "trace.hpp"

#include <array>
#include <cstddef>
#include <format>
#include <ostream>
#include <string_view>

#include "instruction.hpp"

namespace riscv {
namespace {

enum class OperandFormat {
    None,
    UpperImmediate,
    Jump,
    Branch,
    Address,
    Store,
    RegisterImmediate,
    Registers,
    Fence,
};

struct TraceFormat {
    Operation operation;
    std::string_view mnemonic;
    OperandFormat operands;
};

using enum OperandFormat;

constexpr auto trace_formats = std::to_array<TraceFormat>({
    {Operation::Unknown, "unknown_instruction", None},
    {Operation::Lui, "lui", UpperImmediate},
    {Operation::Auipc, "auipc", UpperImmediate},
    {Operation::Jal, "jal", Jump},
    {Operation::Jalr, "jalr", Address},
    {Operation::Beq, "beq", Branch},
    {Operation::Bne, "bne", Branch},
    {Operation::Blt, "blt", Branch},
    {Operation::Bge, "bge", Branch},
    {Operation::Bltu, "bltu", Branch},
    {Operation::Bgeu, "bgeu", Branch},
    {Operation::Lb, "lb", Address},
    {Operation::Lh, "lh", Address},
    {Operation::Lw, "lw", Address},
    {Operation::Lbu, "lbu", Address},
    {Operation::Lhu, "lhu", Address},
    {Operation::Sb, "sb", Store},
    {Operation::Sh, "sh", Store},
    {Operation::Sw, "sw", Store},
    {Operation::Addi, "addi", RegisterImmediate},
    {Operation::Slti, "slti", RegisterImmediate},
    {Operation::Sltiu, "sltiu", RegisterImmediate},
    {Operation::Xori, "xori", RegisterImmediate},
    {Operation::Ori, "ori", RegisterImmediate},
    {Operation::Andi, "andi", RegisterImmediate},
    {Operation::Slli, "slli", RegisterImmediate},
    {Operation::Srli, "srli", RegisterImmediate},
    {Operation::Srai, "srai", RegisterImmediate},
    {Operation::Add, "add", Registers},
    {Operation::Sub, "sub", Registers},
    {Operation::Sll, "sll", Registers},
    {Operation::Slt, "slt", Registers},
    {Operation::Sltu, "sltu", Registers},
    {Operation::Xor, "xor", Registers},
    {Operation::Srl, "srl", Registers},
    {Operation::Sra, "sra", Registers},
    {Operation::Or, "or", Registers},
    {Operation::And, "and", Registers},
    {Operation::Fence, "fence", Fence},
    {Operation::FenceTso, "fence.tso", None},
    {Operation::Ecall, "ecall", None},
    {Operation::Ebreak, "ebreak", None},
    {Operation::Mul, "mul", Registers},
    {Operation::Mulh, "mulh", Registers},
    {Operation::Mulhsu, "mulhsu", Registers},
    {Operation::Mulhu, "mulhu", Registers},
    {Operation::Div, "div", Registers},
    {Operation::Divu, "divu", Registers},
    {Operation::Rem, "rem", Registers},
    {Operation::Remu, "remu", Registers},
});

static_assert([] {
    for (std::size_t i = 0; i < trace_formats.size(); ++i) {
        if (static_cast<std::size_t>(trace_formats[i].operation) != i) {
            return false;
        }
    }
    return trace_formats.back().operation == Operation::Remu;
}());

constexpr std::array<std::string_view, 32> register_names = {
    "zero", "ra", "sp", "gp", "tp",  "t0",  "t1", "t2", "s0", "s1", "a0",
    "a1",   "a2", "a3", "a4", "a5",  "a6",  "a7", "s2", "s3", "s4", "s5",
    "s6",   "s7", "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6",
};

void write_hex(std::ostream& output, std::uint32_t value) {
    output << std::format("0x{:x}", value);
}

void write_immediate(std::ostream& output, std::int32_t immediate) {
    std::uint32_t value = static_cast<std::uint32_t>(immediate);
    if (immediate < 0) {
        output << '-';
        value = 0U - value;
    }
    write_hex(output, value);
}

void write_fence_mask(std::ostream& output, std::uint32_t mask) {
    constexpr std::string_view flags = "wroi";
    if (mask == 0) {
        output << '0';
    }
    for (std::size_t bit = flags.size(); bit > 0; --bit) {
        if ((mask & (1U << (bit - 1))) != 0) {
            output << flags[bit - 1];
        }
    }
}

}

void write_trace(std::ostream& output, std::uint32_t pc, const Instruction& instruction) {
    const TraceFormat& format = trace_formats[static_cast<std::size_t>(instruction.operation)];
    output << std::format("{:8x}: {:08x}     \t{}", pc, instruction.raw, format.mnemonic);
    if (format.operands != None) {
        output << '\t';
    }

    const auto rd = register_names[instruction.rd];
    const auto rs1 = register_names[instruction.rs1];
    const auto rs2 = register_names[instruction.rs2];
    const auto immediate = static_cast<std::uint32_t>(instruction.immediate);
    switch (format.operands) {
    case None:
        break;
    case UpperImmediate:
        output << rd << ", ";
        write_hex(output, immediate >> 12);
        break;
    case Jump:
        output << rd << ", ";
        write_hex(output, pc + immediate);
        break;
    case Branch:
        output << rs1 << ", " << rs2 << ", ";
        write_hex(output, pc + immediate);
        break;
    case Address:
    case Store:
        output << (format.operands == Store ? rs2 : rd) << ", ";
        write_immediate(output, instruction.immediate);
        output << '(' << rs1 << ')';
        break;
    case RegisterImmediate:
        output << rd << ", " << rs1 << ", ";
        write_immediate(output, instruction.immediate);
        break;
    case Registers:
        output << rd << ", " << rs1 << ", " << rs2;
        break;
    case Fence:
        write_fence_mask(output, (instruction.raw >> 24) & 0xfU);
        output << ", ";
        write_fence_mask(output, (instruction.raw >> 20) & 0xfU);
        break;
    }
    output << '\n';
}

}
