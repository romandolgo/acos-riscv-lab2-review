#pragma once

#include <array>
#include <cstdint>

namespace riscv {

class Cache;

enum class Operation {
    Unknown,
    Lui,
    Auipc,
    Jal,
    Jalr,
    Beq,
    Bne,
    Blt,
    Bge,
    Bltu,
    Bgeu,
    Lb,
    Lh,
    Lw,
    Lbu,
    Lhu,
    Sb,
    Sh,
    Sw,
    Addi,
    Slti,
    Sltiu,
    Xori,
    Ori,
    Andi,
    Slli,
    Srli,
    Srai,
    Add,
    Sub,
    Sll,
    Slt,
    Sltu,
    Xor,
    Srl,
    Sra,
    Or,
    And,
    Fence,
    FenceTso,
    Ecall,
    Ebreak,
    Mul,
    Mulh,
    Mulhsu,
    Mulhu,
    Div,
    Divu,
    Rem,
    Remu,
};

struct Instruction {
    Operation operation;
    std::uint32_t rd;
    std::uint32_t rs1;
    std::uint32_t rs2;
    std::int32_t immediate;
    std::uint32_t raw;
};

Instruction decode(std::uint32_t raw);
bool execute(const Instruction& instruction, std::array<std::uint32_t, 32>& registers,
             std::uint32_t& pc, Cache& cache);

}
