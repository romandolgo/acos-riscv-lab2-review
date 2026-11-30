import struct
from pathlib import Path


R_FUNCTS = {
    "add": (0, 0), "sub": (0, 32), "sll": (1, 0), "slt": (2, 0), "sltu": (3, 0),
    "xor": (4, 0), "srl": (5, 0), "sra": (5, 32), "or": (6, 0), "and": (7, 0),
    "mul": (0, 1), "mulh": (1, 1), "mulhsu": (2, 1), "mulhu": (3, 1),
    "div": (4, 1), "divu": (5, 1), "rem": (6, 1), "remu": (7, 1),
}
I_FUNCTS = {
    "addi": 0, "slli": 1, "slti": 2, "sltiu": 3, "xori": 4, "srli": 5, "srai": 5,
    "ori": 6, "andi": 7,
}
LOAD_FUNCTS = {"lb": 0, "lh": 1, "lw": 2, "lbu": 4, "lhu": 5}
STORE_FUNCTS = {"sb": 0, "sh": 1, "sw": 2}
BRANCH_FUNCTS = {"beq": 0, "bne": 1, "blt": 4, "bge": 5, "bltu": 6, "bgeu": 7}

ECALL = 0x00000073
EBREAK = 0x00100073
FENCE = 0x0FF0000F
FENCE_TSO = 0x8330000F
DEMO_PC = 0x2020
STOP_ADDRESS = 0x3000
CACHE_LINE_SIZE = 32
INSTRUCTION_ACCESSES_PER_MISS = 11
DATA_ACCESSES_PER_MISS = 8
DATA_ADDRESSES = [0, 0x400, 0x800, 0xC00, 0x1000]
ROOT = Path(__file__).resolve().parents[1]


def words(*values):
    return struct.pack(f"<{len(values)}I", *(value & 0xFFFFFFFF for value in values))


def image(program, registers=None, fragments=(), pc=0, return_address=STOP_ADDRESS):
    values = [pc, return_address] + [0] * 30
    for register, value in (registers or {}).items():
        values[register] = value

    output = bytearray(words(*values))
    for address, data in [(pc, words(*program)), *fragments]:
        if data:
            output += words(address, len(data)) + data
    return bytes(output)


def alu(name, rd, rs1, rs2):
    funct3, funct7 = R_FUNCTS[name]
    return 0x33 | rd << 7 | funct3 << 12 | rs1 << 15 | rs2 << 20 | funct7 << 25


def i_type(opcode, funct3, rd, rs1, immediate):
    return opcode | rd << 7 | funct3 << 12 | rs1 << 15 | (immediate & 0xFFF) << 20


def alu_imm(name, rd, rs1, immediate):
    if name == "srai":
        immediate |= 0x400
    return i_type(0x13, I_FUNCTS[name], rd, rs1, immediate)


def load(name, rd, rs1, offset=0):
    return i_type(0x03, LOAD_FUNCTS[name], rd, rs1, offset)


def store(name, rs1, rs2, offset=0):
    offset &= 0xFFF
    return (0x23 | (offset & 0x1F) << 7 | STORE_FUNCTS[name] << 12 | rs1 << 15
            | rs2 << 20 | (offset >> 5) << 25)


def branch(name, rs1, rs2, offset):
    offset &= 0x1FFF
    return (0x63 | (offset >> 11 & 1) << 7 | (offset >> 1 & 0xF) << 8
            | BRANCH_FUNCTS[name] << 12 | rs1 << 15 | rs2 << 20
            | (offset >> 5 & 0x3F) << 25 | (offset >> 12) << 31)


def jal(rd, offset):
    offset &= 0x1FFFFF
    return (0x6F | rd << 7 | (offset >> 12 & 0xFF) << 12 | (offset >> 11 & 1) << 20
            | (offset >> 1 & 0x3FF) << 21 | (offset >> 20) << 31)


def jalr(rd, rs1, offset):
    return i_type(0x67, 0, rd, rs1, offset)


def lui(rd, upper):
    return 0x37 | rd << 7 | (upper & 0xFFFFF) << 12


def auipc(rd, upper):
    return 0x17 | rd << 7 | (upper & 0xFFFFF) << 12


def demo(use_ecall=False):
    registers = {3: -0x80000000, 4: -1, 5: 3, 6: 5, 31: int(use_ecall)}
    base_registers = range(24, 29)
    registers.update(zip(base_registers, DATA_ADDRESSES))
    program = [lui(7, 0xABCDE), auipc(7, 1)]
    program.extend(alu_imm(name, 7, 3, 31 if name in {"slli", "srli", "srai"} else -1)
                   for name in I_FUNCTS)
    program.extend(alu(name, 7, 3, 4) for name in R_FUNCTS)
    program.extend([FENCE, FENCE_TSO])

    a, b, c, d, e = base_registers
    data_operations = [
        load("lb", 10, a, 1), load("lh", 11, a, 2), load("lw", 12, a),
        load("lbu", 13, a, 1), load("lhu", 14, a, 2),
        store("sb", a, 4, 4), store("sh", a, 5, 6), store("sw", a, 3, 8),
    ]
    data_operations.extend(load("lw", 15, line) for line in (b, c, d, c, a, b, e, a))
    target_data_accesses = DATA_ACCESSES_PER_MISS * len(DATA_ADDRESSES)
    data_operations.extend([load("lw", 0, a)] * (target_data_accesses - len(data_operations)))
    program.extend(data_operations)

    skipped = alu_imm("addi", 29, 29, 1)
    program.extend([jal(7, 8), skipped, auipc(23, 0), jalr(7, 23, 12), skipped])
    taken_branches = [
        ("beq", 3, 3), ("bne", 3, 5), ("blt", 3, 5),
        ("bge", 5, 3), ("bltu", 5, 3), ("bgeu", 3, 5),
    ]
    for name, rs1, rs2 in taken_branches:
        program.extend([branch(name, rs1, rs2, 8), skipped])

    no_effect = alu_imm("addi", 0, 0, 0)
    words_per_line = CACHE_LINE_SIZE // 4
    program.extend([no_effect] * (-len(program) % words_per_line))
    instruction_misses = len(program) // words_per_line + 1
    fetches_before_loop = len(program) - 2 - len(taken_branches)
    loop_setup_and_first_iteration = 3
    terminator_selection_and_fetch = 2
    minimum_fetches = fetches_before_loop + loop_setup_and_first_iteration + terminator_selection_and_fetch
    extra_hits = INSTRUCTION_ACCESSES_PER_MISS * instruction_misses - minimum_fetches
    loop_count = extra_hits // 2 + 1
    program.extend([alu_imm("addi", 30, 0, loop_count), alu_imm("addi", 30, 30, -1),
                    branch("bne", 30, 0, -4)])
    program.extend([no_effect] * (extra_hits % 2))
    program.extend([branch("bne", 31, 0, 8), EBREAK, ECALL])

    fragments = [(0, words(0x80FF8001) + bytes(96))]
    fragments.extend((address, words(address)) for address in DATA_ADDRESSES[1:])
    return image(program, registers, fragments, pc=DEMO_PC)


if __name__ == "__main__":
    (ROOT / "task.bin").write_bytes(demo())
