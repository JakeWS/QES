// SPDX-License-Identifier: Apache-2.0

#include "subprocess.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace qes {
namespace {

#ifdef _WIN32
constexpr std::string_view kNullDevice = "NUL";
FILE* OpenPipe(const char* command) { return _popen(command, "r"); }
int ClosePipe(FILE* pipe) { return _pclose(pipe); }
#else
constexpr std::string_view kNullDevice = "/dev/null";
FILE* OpenPipe(const char* command) { return popen(command, "r"); }
int ClosePipe(FILE* pipe) { return pclose(pipe); }
#endif  // _WIN32

}  // namespace

std::optional<std::string> Capture(const std::string& command) {
  FILE* pipe =
      OpenPipe(std::format("{0} 2>{1} <{1}", command, kNullDevice).c_str());
  if (pipe == nullptr) return std::nullopt;

  std::string output;
  std::array<char, 4096> buffer;
  while (const std::size_t count =
             std::fread(buffer.data(), 1, buffer.size(), pipe)) {
    output.append(buffer.data(), count);
  }

  if (ClosePipe(pipe) != 0) return std::nullopt;
  return output;
}

bool RunLogged(const std::string& command, const std::filesystem::path& log) {
  std::ofstream(log, std::ios::app) << "\n> " << command << '\n';
  const std::string logged_command =
      std::format("{} >>\"{}\" 2>&1 <{}", command, log.string(), kNullDevice);
  return std::system(logged_command.c_str()) == 0;
}

}  // namespace qes
