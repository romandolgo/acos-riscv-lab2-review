#include "snapshot.hpp"

#include <fstream>
#include <stdexcept>

namespace riscv {
namespace {

std::uint32_t read_word(std::istream& input) {
    std::array<unsigned char, 4> bytes{};
    if (!input.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
        throw std::runtime_error("Truncated input snapshot");
    }

    std::uint32_t result = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        result |= std::uint32_t{bytes[i]} << (8 * i);
    }
    return result;
}

void write_word(std::ostream& output, std::uint32_t value) {
    std::array<unsigned char, 4> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<unsigned char>(value >> (8 * i));
    }
    output.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

}

MachineState read_snapshot(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open input file: " + path.string());
    }

    MachineState state;
    state.pc = read_word(input);
    for (std::size_t i = 1; i < state.registers.size(); ++i) {
        state.registers[i] = read_word(input);
    }

    while (input.peek() != std::istream::traits_type::eof()) {
        const auto address = read_word(input);
        const auto size = read_word(input);
        if (!memory_contains(address, size)) {
            throw std::out_of_range("Input memory fragment is out of range");
        }
        if (!input.read(reinterpret_cast<char*>(state.memory.data() + address), size)) {
            throw std::runtime_error("Truncated input memory fragment");
        }
    }
    if (input.bad() || !input.eof()) {
        throw std::runtime_error("Cannot read input file: " + path.string());
    }
    return state;
}

void write_snapshot(const DumpOptions& options, const MachineState& state) {
    std::ofstream output(options.path, std::ios::binary);
    if (!output) {
        throw std::runtime_error("Cannot open output file: " + options.path.string());
    }

    write_word(output, state.pc);
    for (std::size_t i = 1; i < state.registers.size(); ++i) {
        write_word(output, state.registers[i]);
    }
    write_word(output, options.address);
    write_word(output, options.size);
    output.write(reinterpret_cast<const char*>(state.memory.data() + options.address),
                 options.size);
    output.close();
    if (!output) {
        throw std::runtime_error("Cannot write output file: " + options.path.string());
    }
}

}
