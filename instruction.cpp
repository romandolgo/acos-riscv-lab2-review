#include "instruction.hpp"

#include <bit>
#include <limits>

#include "cache.hpp"

namespace riscv {

namespace {

constexpr std::array branch_operations{
    Operation::Beq, Operation::Bne, Operation::Unknown, Operation::Unknown,
    Operation::Blt, Operation::Bge, Operation::Bltu,    Operation::Bgeu,
};

constexpr std::array load_operations{
    Operation::Lb,  Operation::Lh,  Operation::Lw,      Operation::Unknown,
    Operation::Lbu, Operation::Lhu, Operation::Unknown, Operation::Unknown,
};

constexpr std::array store_operations{
    Operation::Sb,      Operation::Sh,      Operation::Sw,      Operation::Unknown,
    Operation::Unknown, Operation::Unknown, Operation::Unknown, Operation::Unknown,
};

constexpr std::array immediate_operations{
    Operation::Addi, Operation::Slli, Operation::Slti, Operation::Sltiu,
    Operation::Xori, Operation::Srli, Operation::Ori,  Operation::Andi,
};

constexpr std::array register_operations{
    Operation::Add, Operation::Sll, Operation::Slt, Operation::Sltu,
    Operation::Xor, Operation::Srl, Operation::Or,  Operation::And,
};

constexpr std::array multiply_divide_operations{
    Operation::Mul, Operation::Mulh, Operation::Mulhsu, Operation::Mulhu,
    Operation::Div, Operation::Divu, Operation::Rem,    Operation::Remu,
};

template <unsigned width> std::int32_t sign_extend(std::uint32_t value) {
    constexpr auto sign_bit = std::uint32_t{1} << (width - 1);
    return static_cast<std::int32_t>(value ^ sign_bit) - static_cast<std::int32_t>(sign_bit);
}

}

Instruction decode(std::uint32_t raw) {
    Instruction instruction{
        .operation = Operation::Unknown,
        .rd = (raw >> 7) & 0x1f,
        .rs1 = (raw >> 15) & 0x1f,
        .rs2 = (raw >> 20) & 0x1f,
        .immediate = 0,
        .raw = raw,
    };

    const auto funct3 = (raw >> 12) & 7;
    const auto funct7 = raw >> 25;
    switch (raw & 0x7f) {
    case 0x37:
        instruction.operation = Operation::Lui;
        instruction.immediate = std::bit_cast<std::int32_t>(raw & 0xfffff000);
        break;
    case 0x17:
        instruction.operation = Operation::Auipc;
        instruction.immediate = std::bit_cast<std::int32_t>(raw & 0xfffff000);
        break;
    case 0x6f: {
        const auto offset =
            ((raw >> 31) << 20) | (raw & 0xff000) | ((raw >> 9) & 0x800) | ((raw >> 20) & 0x7fe);
        instruction.operation = Operation::Jal;
        instruction.immediate = sign_extend<21>(offset);
        break;
    }
    case 0x67:
        if (funct3 == 0) {
            instruction.operation = Operation::Jalr;
            instruction.immediate = sign_extend<12>(raw >> 20);
        }
        break;
    case 0x63: {
        const auto offset =
            ((raw >> 31) << 12) | ((raw & 0x80) << 4) | ((raw >> 20) & 0x7e0) | ((raw >> 7) & 0x1e);
        instruction.operation = branch_operations[funct3];
        instruction.immediate = sign_extend<13>(offset);
        break;
    }
    case 0x03:
        instruction.operation = load_operations[funct3];
        instruction.immediate = sign_extend<12>(raw >> 20);
        break;
    case 0x23:
        instruction.operation = store_operations[funct3];
        instruction.immediate = sign_extend<12>((funct7 << 5) | ((raw >> 7) & 0x1f));
        break;
    case 0x13:
        if (funct3 == 1 || funct3 == 5) {
            instruction.immediate = static_cast<std::int32_t>(instruction.rs2);
            if (funct7 == 0) {
                instruction.operation = immediate_operations[funct3];
            } else if (funct3 == 5 && funct7 == 0x20) {
                instruction.operation = Operation::Srai;
            }
        } else {
            instruction.operation = immediate_operations[funct3];
            instruction.immediate = sign_extend<12>(raw >> 20);
        }
        break;
    case 0x33:
        if (funct7 == 0) {
            instruction.operation = register_operations[funct3];
        } else if (funct7 == 1) {
            instruction.operation = multiply_divide_operations[funct3];
        } else if (funct7 == 0x20 && funct3 == 0) {
            instruction.operation = Operation::Sub;
        } else if (funct7 == 0x20 && funct3 == 5) {
            instruction.operation = Operation::Sra;
        }
        break;
    case 0x0f:
        if (funct3 == 0) {
            instruction.operation = (raw >> 20) == 0x833 ? Operation::FenceTso : Operation::Fence;
        }
        break;
    case 0x73:
        if (raw == 0x00000073) {
            instruction.operation = Operation::Ecall;
        } else if (raw == 0x00100073) {
            instruction.operation = Operation::Ebreak;
        }
        break;
    }
    return instruction;
}

bool execute(const Instruction& instruction, std::array<std::uint32_t, 32>& registers,
             std::uint32_t& pc, Cache& cache) {
    const auto lhs = registers[instruction.rs1];
    const auto rhs = registers[instruction.rs2];
    const auto signed_lhs = std::bit_cast<std::int32_t>(lhs);
    const auto signed_rhs = std::bit_cast<std::int32_t>(rhs);
    const auto immediate = static_cast<std::uint32_t>(instruction.immediate);
    const auto address = lhs + immediate;
    auto next_pc = pc + 4;

    const auto write_result = [&](std::uint32_t value) {
        if (instruction.rd != 0) {
            registers[instruction.rd] = value;
        }
    };

    const auto branch = [&](bool taken) {
        if (taken) {
            next_pc = pc + immediate;
        }
    };

    switch (instruction.operation) {
    case Operation::Unknown:
    case Operation::Fence:
    case Operation::FenceTso:
        break;
    case Operation::Lui:
        write_result(immediate);
        break;
    case Operation::Auipc:
        write_result(pc + immediate);
        break;
    case Operation::Jal:
        write_result(next_pc);
        next_pc = pc + immediate;
        break;
    case Operation::Jalr:
        write_result(next_pc);
        next_pc = address & ~std::uint32_t{1};
        break;
    case Operation::Beq:
        branch(lhs == rhs);
        break;
    case Operation::Bne:
        branch(lhs != rhs);
        break;
    case Operation::Blt:
        branch(signed_lhs < signed_rhs);
        break;
    case Operation::Bge:
        branch(signed_lhs >= signed_rhs);
        break;
    case Operation::Bltu:
        branch(lhs < rhs);
        break;
    case Operation::Bgeu:
        branch(lhs >= rhs);
        break;
    case Operation::Lb:
        write_result(
            static_cast<std::uint32_t>(sign_extend<8>(cache.load(address, AccessWidth::Byte))));
        break;
    case Operation::Lh:
        write_result(static_cast<std::uint32_t>(
            sign_extend<16>(cache.load(address, AccessWidth::Halfword))));
        break;
    case Operation::Lw:
        write_result(cache.load(address, AccessWidth::Word));
        break;
    case Operation::Lbu:
        write_result(cache.load(address, AccessWidth::Byte));
        break;
    case Operation::Lhu:
        write_result(cache.load(address, AccessWidth::Halfword));
        break;
    case Operation::Sb:
        cache.store(address, AccessWidth::Byte, rhs);
        break;
    case Operation::Sh:
        cache.store(address, AccessWidth::Halfword, rhs);
        break;
    case Operation::Sw:
        cache.store(address, AccessWidth::Word, rhs);
        break;
    case Operation::Addi:
        write_result(address);
        break;
    case Operation::Slti:
        write_result(signed_lhs < instruction.immediate);
        break;
    case Operation::Sltiu:
        write_result(lhs < immediate);
        break;
    case Operation::Xori:
        write_result(lhs ^ immediate);
        break;
    case Operation::Ori:
        write_result(lhs | immediate);
        break;
    case Operation::Andi:
        write_result(lhs & immediate);
        break;
    case Operation::Slli:
        write_result(lhs << immediate);
        break;
    case Operation::Srli:
        write_result(lhs >> immediate);
        break;
    case Operation::Srai:
        write_result(static_cast<std::uint32_t>(signed_lhs >> immediate));
        break;
    case Operation::Add:
        write_result(lhs + rhs);
        break;
    case Operation::Sub:
        write_result(lhs - rhs);
        break;
    case Operation::Sll:
        write_result(lhs << (rhs & 0x1f));
        break;
    case Operation::Slt:
        write_result(signed_lhs < signed_rhs);
        break;
    case Operation::Sltu:
        write_result(lhs < rhs);
        break;
    case Operation::Xor:
        write_result(lhs ^ rhs);
        break;
    case Operation::Srl:
        write_result(lhs >> (rhs & 0x1f));
        break;
    case Operation::Sra:
        write_result(static_cast<std::uint32_t>(signed_lhs >> (rhs & 0x1f)));
        break;
    case Operation::Or:
        write_result(lhs | rhs);
        break;
    case Operation::And:
        write_result(lhs & rhs);
        break;
    case Operation::Ecall:
    case Operation::Ebreak:
        return false;
    case Operation::Mul:
        write_result(lhs * rhs);
        break;
    case Operation::Mulh: {
        const auto product = static_cast<std::int64_t>(signed_lhs) * signed_rhs;
        write_result(static_cast<std::uint32_t>(static_cast<std::uint64_t>(product) >> 32));
        break;
    }
    case Operation::Mulhsu: {
        const auto product = static_cast<std::int64_t>(signed_lhs) * rhs;
        write_result(static_cast<std::uint32_t>(static_cast<std::uint64_t>(product) >> 32));
        break;
    }
    case Operation::Mulhu: {
        const auto product = static_cast<std::uint64_t>(lhs) * rhs;
        write_result(static_cast<std::uint32_t>(product >> 32));
        break;
    }
    case Operation::Div:
        write_result(rhs == 0 ? std::numeric_limits<std::uint32_t>::max()
                              : static_cast<std::uint32_t>(static_cast<std::int64_t>(signed_lhs) /
                                                           signed_rhs));
        break;
    case Operation::Divu:
        write_result(rhs == 0 ? std::numeric_limits<std::uint32_t>::max() : lhs / rhs);
        break;
    case Operation::Rem:
        write_result(rhs == 0 ? lhs
                              : static_cast<std::uint32_t>(static_cast<std::int64_t>(signed_lhs) %
                                                           signed_rhs));
        break;
    case Operation::Remu:
        write_result(rhs == 0 ? lhs : lhs % rhs);
        break;
    }

    pc = next_pc;
    return true;
}

}
