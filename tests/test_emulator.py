import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from fixture import (
    BRANCH_FUNCTS,
    DEMO_PC,
    EBREAK,
    ECALL,
    I_FUNCTS,
    LOAD_FUNCTS,
    ROOT,
    R_FUNCTS,
    STORE_FUNCTS,
    alu,
    alu_imm,
    auipc,
    branch,
    demo,
    image,
    jal,
    jalr,
    load,
    lui,
    store,
    words,
)


class EmulatorTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)

    def invoke(self, *args):
        return subprocess.run([self.executable, *args], capture_output=True, text=True, timeout=10)

    def run_image(self, data, address="0x0", size="0x64", trace=True):
        source = self.directory / "input.bin"
        snapshot = self.directory / "snapshot.bin"
        trace_file = self.directory / "trace.txt"
        source.write_bytes(data)
        trace_args = ["-t", trace_file] if trace else []
        result = self.invoke(*trace_args, "-o", snapshot, address, size, "-i", source)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, "")
        output = snapshot.read_bytes()
        header = struct.unpack_from("<34I", output)
        self.assertEqual(header[32:], (int(address, 0), int(size, 0)))
        self.assertEqual(len(output), 136 + int(size, 0))
        return result.stdout, header[:32], output[136:], trace_file.read_text() if trace else ""

    def check_stats(self, output, lru, bit_plru):
        lines = output.strip().splitlines()
        self.assertEqual(len(lines), 4)
        self.assertEqual([column.strip() for column in lines[0].split("|")[1:-1]], [
            "replacement", "hit_rate", "instr_hit_rate", "data_hit_rate",
            "instr_access", "instr_hit", "data_access", "data_hit",
        ])
        for line, name, counts in zip(lines[2:], ("LRU", "bpLRU"), (lru, bit_plru)):
            with self.subTest(policy=name):
                fields = [column.strip() for column in line.split("|")[1:-1]]
                instr_access, instr_hit, data_access, data_hit = counts
                fractions = [
                    (instr_hit + data_hit, instr_access + data_access),
                    (instr_hit, instr_access),
                    (data_hit, data_access),
                ]
                rates = [f"{100 * hits / accesses:.4f}%" if accesses else "nan%"
                         for hits, accesses in fractions]
                self.assertEqual(fields, [name, *rates, *map(str, counts)])

    def mnemonics(self, trace):
        return re.findall(r"^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+(\S+)", trace, flags=re.MULTILINE)

    def test_task_bin(self):
        task_bin = (ROOT / "task.bin").read_bytes()
        self.assertEqual(task_bin, demo())
        output, registers, memory, trace = self.run_image(task_bin)
        self.check_stats(output, (132, 120, 40, 35), (132, 120, 40, 34))
        self.assertEqual(registers[0], 0x2194)
        self.assertEqual(registers[29:31], (0, 0))
        self.assertEqual(memory[:12], bytes.fromhex("01 80 ff 80 ff 00 03 00 00 00 00 80"))
        commands = self.mnemonics(trace)
        self.assertEqual(len(commands), 132)
        self.assertEqual(set(commands), set(R_FUNCTS) | set(I_FUNCTS) | set(LOAD_FUNCTS)
                         | set(STORE_FUNCTS) | set(BRANCH_FUNCTS)
                         | {"lui", "auipc", "jal", "jalr", "fence", "fence.tso", "ebreak"})
        self.assertEqual(commands[-1], "ebreak")
        self.assertRegex(trace, r"(?m)^\s*2020:\s+abcde3b7\s+lui\s+t2, 0xabcde$")
        self.assertRegex(trace, r"(?m)\blb\s+a0, 0x1\(s8\)$")
        self.assertRegex(trace, r"(?m)\bjalr\s+t2, 0xc\(s7\)$")

    def test_demo_ecall_path(self):
        output, registers, _, trace = self.run_image(demo(use_ecall=True))
        self.check_stats(output, (132, 120, 40, 35), (132, 120, 40, 34))
        self.assertEqual(registers[0], 0x2198)
        self.assertEqual(self.mnemonics(trace)[-1], "ecall")

    def test_stop_address_without_fetch(self):
        data = image([], pc=DEMO_PC, return_address=DEMO_PC)
        output, registers, memory, trace = self.run_image(data, "0", "0")
        self.check_stats(output, (0, 0, 0, 0), (0, 0, 0, 0))
        self.assertEqual(registers[:2], (DEMO_PC, DEMO_PC))
        self.assertEqual(memory, b"")
        self.assertEqual(trace, "")

    def test_jalr_stops_at_initial_ra(self):
        program = [jalr(1, 1, 1)]
        data = image(program, pc=DEMO_PC)
        output, registers, memory, _ = self.run_image(data, str(DEMO_PC), "4", trace=False)
        self.check_stats(output, (1, 0, 0, 0), (1, 0, 0, 0))
        self.assertEqual(registers[:2], (0x3000, DEMO_PC + 4))
        self.assertEqual(memory, words(*program))

    def test_dump_can_be_used_as_input(self):
        program = [alu_imm("addi", 6, 0, 7), EBREAK]
        data = image(program, pc=DEMO_PC)
        _, registers, memory, _ = self.run_image(data, str(DEMO_PC), "8")
        snapshot = (self.directory / "snapshot.bin").read_bytes()
        output, new_registers, new_memory, trace = self.run_image(snapshot, str(DEMO_PC), "8")
        self.check_stats(output, (1, 0, 0, 0), (1, 0, 0, 0))
        self.assertEqual((new_registers, new_memory), (registers, memory))
        self.assertEqual(self.mnemonics(trace), ["ebreak"])

    def test_register_arithmetic(self):
        expected = {
            "add": 0x7FFFFFFF, "sub": 0x80000001, "sll": 0, "slt": 1, "sltu": 1,
            "xor": 0x7FFFFFFF, "srl": 1, "sra": 0xFFFFFFFF, "or": 0xFFFFFFFF,
            "and": 0x80000000,
        }
        program = [alu(name, rd, 3, 4) for rd, name in enumerate(expected, 7)] + [ECALL]
        data = image(program, {3: 0x80000000, 4: 0xFFFFFFFF})
        _, registers, _, _ = self.run_image(data)
        self.assertEqual(registers[7:7 + len(expected)], tuple(expected.values()))

    def test_immediate_arithmetic_and_x0(self):
        expected = {
            "addi": 0x7FFFFFFF, "slli": 0, "slti": 1, "sltiu": 1, "xori": 0x7FFFFFFF,
            "srli": 1, "srai": 0xFFFFFFFF, "ori": 0xFFFFFFFF, "andi": 0x80000000,
        }
        program = [alu_imm("addi", 0, 0, 123), alu_imm("addi", 6, 0, 0)]
        for rd, name in enumerate(expected, 7):
            immediate = 31 if name in {"slli", "srli", "srai"} else -1
            program.append(alu_imm(name, rd, 3, immediate))
        program.extend([lui(16, 0x80000), auipc(17, 0xFFFFF), ECALL])
        data = image(program, {3: 0x80000000}, pc=0x1000)
        _, registers, _, _ = self.run_image(data)
        self.assertEqual(registers[6], 0)
        self.assertEqual(registers[7:7 + len(expected)], tuple(expected.values()))
        self.assertEqual(registers[16:18], (0x80000000, (len(program) - 2) * 4))

    def test_multiplication_and_division(self):
        cases = [
            (-7, 3, (-21, -1, -1, 2, -2, 0x55555553, -1, 0)),
            (0x80000000, -1, (0x80000000, 0, 0x80000000, 0x7FFFFFFF, 0x80000000, 0, 0,
                             0x80000000)),
            (-7, 0, (0, 0, 0, 0, -1, -1, -7, -7)),
        ]
        names = ("mul", "mulh", "mulhsu", "mulhu", "div", "divu", "rem", "remu")
        program = [alu(name, rd, 3, 4) for rd, name in enumerate(names, 7)] + [ECALL]
        for left, right, expected in cases:
            with self.subTest(left=left, right=right):
                _, registers, _, _ = self.run_image(image(program, {3: left, 4: right}))
                self.assertEqual(registers[7:15], tuple(value & 0xFFFFFFFF for value in expected))

    def test_loads_stores_with_negative_offsets(self):
        program = [
            load("lb", 7, 3, -7), load("lh", 8, 3, -6), load("lw", 9, 3, -8),
            load("lbu", 10, 3, -7), load("lhu", 11, 3, -6),
            store("sb", 3, 4, -4), store("sh", 3, 4, -2), store("sw", 3, 4),
            load("lw", 12, 3), ECALL,
        ]
        data = image(program, {3: 0x2008, 4: 0x88776655}, [(0x2000, words(0x80FF8001, 0, 0))])
        output, registers, memory, _ = self.run_image(data, "0x2000", "12")
        self.check_stats(output, (10, 8, 9, 8), (10, 8, 9, 8))
        self.assertEqual(registers[7:13], (0xFFFFFF80, 0xFFFF80FF, 0x80FF8001, 0x80,
                                          0x80FF, 0x88776655))
        self.assertEqual(memory, bytes.fromhex("01 80 ff 80 55 00 55 66 55 66 77 88"))

    def test_each_branch_taken_and_untaken(self):
        taken_registers = {
            "beq": (3, 3), "bne": (3, 4), "blt": (3, 4), "bge": (4, 3),
            "bltu": (4, 3), "bgeu": (3, 4),
        }
        for name, (left, right) in taken_registers.items():
            if name == "beq":
                untaken = (3, 4)
            elif name == "bne":
                untaken = (3, 3)
            else:
                untaken = (right, left)
            for (rs1, rs2), expected in (((left, right), 0), (untaken, 1)):
                with self.subTest(name=name, taken=expected == 0):
                    program = [branch(name, rs1, rs2, 8), alu_imm("addi", 7, 7, 1), ECALL]
                    data = image(program, {3: -7, 4: 3})
                    _, registers, _, _ = self.run_image(data)
                    self.assertEqual(registers[7], expected)

    def test_backward_jal_and_link(self):
        program = [
            jal(0, 12), alu_imm("addi", 4, 4, 1), jalr(0, 8, 1), jal(8, -8), EBREAK,
        ]
        _, registers, _, trace = self.run_image(image(program, pc=0x1000))
        self.assertEqual(registers[0], 0x1010)
        self.assertEqual(registers[4], 1)
        self.assertEqual(registers[8], 0x1010)
        self.assertEqual(self.mnemonics(trace), ["jal", "jal", "addi", "jalr", "ebreak"])

    def test_unknown_encodings_are_traced(self):
        program = [0xFFFFFFFF, 0x04001013, 0x00101073, EBREAK]
        output, registers, _, trace = self.run_image(image(program, pc=DEMO_PC))
        self.check_stats(output, (4, 3, 0, 0), (4, 3, 0, 0))
        self.assertEqual(registers[0], DEMO_PC + 12)
        self.assertEqual(self.mnemonics(trace), ["unknown_instruction"] * 3 + ["ebreak"])

    def test_write_back_under_eviction(self):
        addresses = [number * 0x400 for number in range(1, 6)]
        registers = dict(zip(range(3, 8), addresses)) | {8: 0xAABBCCDD, 9: 0x11112222}
        fragments = [(address, words(address)) for address in addresses]
        program = [store("sw", 3, 8)] + [load("lw", 0, base) for base in range(4, 8)]
        program += [load("lw", 10, 3), store("sw", 4, 9), ECALL]
        data = image(program, registers, fragments, pc=DEMO_PC)
        _, original, memory, _ = self.run_image(data, "0x400", "0x404")
        self.assertEqual(original[10], 0xAABBCCDD)
        self.assertEqual(memory[:4], words(0xAABBCCDD))
        self.assertEqual(memory[-4:], words(0x11112222))

    def test_instruction_and_data_share_cache(self):
        addresses = [0x100 + number * 0x400 for number in range(4)]
        registers = dict(zip(range(3, 7), addresses))
        program = [load("lw", 7, base) for base in (3, 4, 5, 6, 3)] + [ECALL]
        fragments = [(address, words(address)) for address in addresses]
        data = image(program, registers, fragments, pc=0x2100)
        output, _, _, _ = self.run_image(data)
        self.check_stats(output, (6, 5, 5, 0), (6, 5, 5, 0))

    def test_bad_arguments_and_input_images(self):
        source = self.directory / "input.bin"
        source.write_bytes(image([ECALL]))
        snapshot = self.directory / "snapshot.bin"
        for args in [(), ("-i",), ("-i", self.directory / "absent.bin"),
                     ("-i", source, "-i", source), ("-i", source, "--bogus"),
                     ("-i", source, "-o", snapshot, "bogus", "4")]:
            with self.subTest(args=args):
                result = self.invoke(*args)
                self.assertNotEqual(result.returncode, 0)
                self.assertTrue(result.stderr)
                self.assertEqual(result.stdout, "")
                self.assertFalse(snapshot.exists())

        for malformed in (b"\0" * 127, image([]) + words(0), image([]) + words(0, 8, 1)):
            with self.subTest(size=len(malformed)):
                source.write_bytes(malformed)
                result = self.invoke("-i", source, "-o", snapshot, "0", "4")
                self.assertNotEqual(result.returncode, 0)
                self.assertTrue(result.stderr)
                self.assertEqual(result.stdout, "")
                self.assertFalse(snapshot.exists())

    def test_trace_cannot_overwrite_dump_through_symlink(self):
        source = self.directory / "input.bin"
        source.write_bytes(image([EBREAK]))
        trace = self.directory / "trace.txt"
        dump = self.directory / "snapshot.bin"
        dump.symlink_to(trace.name)

        result = self.invoke("-i", source, "-o", dump, "0", "4", "-t", trace)

        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Dump and trace must use different files", result.stderr)
        self.assertFalse(trace.exists())
        self.assertTrue(dump.is_symlink())

    def test_outputs_cannot_overwrite_input(self):
        data = image([EBREAK])
        source = self.directory / "input.bin"
        source.write_bytes(data)
        symlink = self.directory / "symlink.bin"
        symlink.symlink_to(source.name)
        hardlink = self.directory / "hardlink.bin"
        hardlink.hardlink_to(source)

        for destination in (source, symlink, hardlink):
            for options in (("-t", destination), ("-o", destination, "0", "4")):
                with self.subTest(options=options):
                    result = self.invoke("-i", source, *options)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("input must use different files", result.stderr)
                    self.assertEqual(source.read_bytes(), data)

    def test_failed_trace_leaves_no_new_or_partial_dump(self):
        source = self.directory / "input.bin"
        source.write_bytes(image([EBREAK]))
        dump = self.directory / "snapshot.bin"
        bad_paths = [self.directory / "missing" / "trace.txt"]
        if Path("/dev/full").exists():
            bad_paths.append(Path("/dev/full"))

        for trace in bad_paths:
            for existing in (False, True):
                with self.subTest(trace=trace, existing=existing):
                    if existing:
                        dump.write_bytes(b"original")
                    result = self.invoke("-i", source, "-o", dump, "0", "4", "-t", trace)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, "")
                    expected = {source, dump} if existing else {source}
                    self.assertEqual(set(self.directory.iterdir()), expected)
                    if existing:
                        self.assertEqual(dump.read_bytes(), b"original")
                        dump.unlink()


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} EMULATOR")
    EmulatorTests.executable = Path(sys.argv.pop()).resolve()
    unittest.main()
