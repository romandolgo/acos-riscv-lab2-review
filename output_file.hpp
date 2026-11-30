#pragma once

#include <filesystem>
#include <fstream>

namespace riscv {

std::filesystem::path resolve_output_path(const std::filesystem::path& path);

class OutputFile {
  public:
    explicit OutputFile(const std::filesystem::path& path, std::ios::openmode mode = {});
    ~OutputFile();

    std::ostream& stream();
    void close();
    void publish();

  private:
    void remove_temporary_directory() noexcept;

    std::filesystem::path destination_;
    std::filesystem::path temporary_directory_;
    std::filesystem::perms permissions_ = std::filesystem::perms::unknown;
    std::ofstream stream_;
};

}
