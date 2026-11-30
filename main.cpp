#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "cache.hpp"
#include "instruction.hpp"
#include "snapshot.hpp"
#include "trace.hpp"

namespace {

struct Options {
    std::filesystem::path input;
    std::optional<riscv::DumpOptions> dump;
    std::filesystem::path trace;
};

std::uint32_t parse_number(std::string_view text) {
    int base = 10;
    if (text.starts_with("0x") || text.starts_with("0X")) {
        text.remove_prefix(2);
        base = 16;
    }

    std::uint32_t value = 0;
    const auto end = text.data() + text.size();
    const auto [position, error] = std::from_chars(text.data(), end, value, base);
    if (error != std::errc{} || position != end) {
        throw std::invalid_argument("Invalid address or size");
    }
    return value;
}

std::filesystem::path parse_path(const char* value) {
    if (*value == '\0') {
        throw std::invalid_argument("File path cannot be empty");
    }
    return value;
}

bool same_file(const std::filesystem::path& left, const std::filesystem::path& right) {
    std::error_code error;
    return std::filesystem::equivalent(left, right, error);
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc;) {
        const std::string_view flag = argv[i++];
        if (flag == "-i" && options.input.empty() && i < argc) {
            options.input = parse_path(argv[i++]);
        } else if (flag == "-o" && !options.dump && argc - i >= 3) {
            riscv::DumpOptions dump{parse_path(argv[i]), parse_number(argv[i + 1]),
                                    parse_number(argv[i + 2])};
            if (!riscv::memory_contains(dump.address, dump.size)) {
                throw std::out_of_range("Output memory fragment is out of range");
            }
            options.dump = dump;
            i += 3;
        } else if (flag == "-t" && options.trace.empty() && i < argc) {
            options.trace = parse_path(argv[i++]);
        } else {
            throw std::invalid_argument("Invalid command-line arguments");
        }
    }
    if (options.input.empty()) {
        throw std::invalid_argument("Input file must be specified with -i");
    }
    if (options.dump && !options.trace.empty()) {
        const auto dump = std::filesystem::weakly_canonical(options.dump->path);
        const auto trace = std::filesystem::weakly_canonical(options.trace);
        if (dump == trace || same_file(dump, trace)) {
            throw std::invalid_argument("Dump and trace must use different files");
        }
    }
    return options;
}

riscv::CacheStatistics simulate(riscv::MachineState& state, riscv::ReplacementPolicy policy,
                                std::ostream* trace = nullptr) {
    riscv::Cache cache(state.memory, policy);
    const auto return_address = state.registers[1];
    while (state.pc != return_address) {
        const auto instruction = riscv::decode(cache.fetch(state.pc));
        if (trace != nullptr) {
            riscv::write_trace(*trace, state.pc, instruction);
            if (!*trace) {
                throw std::runtime_error("Cannot write trace file");
            }
        }
        if (!riscv::execute(instruction, state.registers, state.pc, cache)) {
            break;
        }
    }
    cache.flush();
    return cache.statistics();
}

double hit_rate(std::uint64_t hits, std::uint64_t accesses) {
    if (accesses == 0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return 100.0 * static_cast<double>(hits) / static_cast<double>(accesses);
}

void print_row(std::string_view policy, const riscv::CacheStatistics& statistics) {
    const auto& instructions = statistics.instructions;
    const auto& data = statistics.data;
    std::cout << std::format(
        "| {:11} | {:.4f}% |       {:.4f}% |       {:.4f}% | {:12} | {:12} | {:12} | {:12} |\n",
        policy, hit_rate(instructions.hits + data.hits, instructions.accesses + data.accesses),
        hit_rate(instructions.hits, instructions.accesses), hit_rate(data.hits, data.accesses),
        instructions.accesses, instructions.hits, data.accesses, data.hits);
}

void print_statistics(const riscv::CacheStatistics& lru, const riscv::CacheStatistics& bit_plru) {
    std::cout << "| replacement | hit_rate | instr_hit_rate | data_hit_rate | instr_access |"
                 "   instr_hit | data_access |    data_hit   |\n"
                 "| :---------- | :------: | -------------: | ------------: | -----------: |"
                 " -----------: | -----------: | -----------: |\n";
    print_row("LRU", lru);
    print_row("bpLRU", bit_plru);
    if (!std::cout.flush()) {
        throw std::runtime_error("Cannot write cache statistics");
    }
}

}

int main(int argc, char** argv) {
    try {
        const auto options = parse_options(argc, argv);
        auto lru_state = riscv::read_snapshot(options.input);
        auto bit_plru_state = lru_state;
        const auto lru = simulate(lru_state, riscv::ReplacementPolicy::Lru);
        if (options.dump) {
            riscv::write_snapshot(*options.dump, lru_state);
        }

        std::ofstream trace;
        if (!options.trace.empty()) {
            if (options.dump && same_file(options.dump->path, options.trace)) {
                throw std::invalid_argument("Dump and trace must use different files");
            }
            trace.open(options.trace);
            if (!trace) {
                throw std::runtime_error("Cannot open trace file: " + options.trace.string());
            }
        }
        const auto bit_plru = simulate(bit_plru_state, riscv::ReplacementPolicy::BitPlru,
                                       trace.is_open() ? &trace : nullptr);
        if (trace.is_open()) {
            trace.close();
            if (!trace) {
                throw std::runtime_error("Cannot write trace file: " + options.trace.string());
            }
        }
        print_statistics(lru, bit_plru);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
