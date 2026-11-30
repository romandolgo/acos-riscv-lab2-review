#include "output_file.hpp"

#include <chrono>
#include <stdexcept>
#include <string>
#include <system_error>

namespace riscv {
namespace {

namespace fs = std::filesystem;

fs::path create_temporary_directory(const fs::path& parent) {
    const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto prefix = ".riscv-output-" + std::to_string(timestamp) + "-";
    for (int attempt = 0; attempt < 64; ++attempt) {
        auto path = parent / (prefix + std::to_string(attempt));
        std::error_code error;
        if (fs::create_directory(path, error)) {
            return path;
        }
        if (error && error != std::errc::file_exists) {
            throw fs::filesystem_error("Cannot prepare output file", path, error);
        }
    }
    throw std::runtime_error("Cannot create a temporary output directory");
}

}

fs::path resolve_output_path(const fs::path& path) {
    const auto absolute = fs::absolute(path);
    if (const auto status = fs::status(absolute);
        fs::exists(status) && !fs::is_regular_file(status)) {
        return absolute;
    }
    auto resolved = fs::weakly_canonical(absolute);
    for (int depth = 0; fs::is_symlink(fs::symlink_status(resolved)); ++depth) {
        if (depth == 40) {
            throw std::runtime_error("Too many symbolic links in output path: " + path.string());
        }
        resolved = fs::weakly_canonical(resolved.parent_path() / fs::read_symlink(resolved));
    }
    return resolved;
}

OutputFile::OutputFile(const fs::path& path, std::ios::openmode mode) : destination_(path) {
    const auto status = fs::status(destination_);
    if (fs::is_directory(status)) {
        throw std::runtime_error("Output path is a directory: " + destination_.string());
    }

    try {
        if (!fs::exists(status) || fs::is_regular_file(status)) {
            if (fs::is_regular_file(status)) {
                const std::ofstream existing(destination_, std::ios::app);
                if (!existing) {
                    throw std::runtime_error("Cannot open output file: " + destination_.string());
                }
                permissions_ = status.permissions() & fs::perms::all;
            }
            temporary_directory_ = create_temporary_directory(destination_.parent_path());
            fs::permissions(temporary_directory_, fs::perms::owner_all);
        }
        const auto target =
            temporary_directory_.empty() ? destination_ : temporary_directory_ / "output";
        stream_.open(target, mode);
        if (!stream_) {
            throw std::runtime_error("Cannot open output file: " + destination_.string());
        }
    } catch (...) {
        remove_temporary_directory();
        throw;
    }
}

OutputFile::~OutputFile() {
    if (stream_.is_open()) {
        stream_.close();
    }
    remove_temporary_directory();
}

std::ostream& OutputFile::stream() {
    return stream_;
}

void OutputFile::close() {
    stream_.close();
    if (!stream_) {
        throw std::runtime_error("Cannot write output file: " + destination_.string());
    }
    if (permissions_ != fs::perms::unknown) {
        fs::permissions(temporary_directory_ / "output", permissions_);
    }
}

void OutputFile::publish() {
    if (!temporary_directory_.empty()) {
        fs::rename(temporary_directory_ / "output", destination_);
    }
}

void OutputFile::remove_temporary_directory() noexcept {
    if (!temporary_directory_.empty()) {
        std::error_code error;
        fs::remove_all(temporary_directory_, error);
    }
}

}
