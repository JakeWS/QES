// SPDX-License-Identifier: Apache-2.0

#include "console.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <format>
#include <iostream>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif  // _WIN32

namespace qes::console {
namespace {

constexpr std::string_view kBanner = R"(
   #######        ########      ########
  ##     ##       ##           ##
  ##     ##       ##           ##
  ##     ##       ######        #######
  ##  ## ##       ##                  ##
  ##    ##        ##                  ##
   ##### ##uick   ########nv   ########etup
)";

// Whether the terminal understands ANSI escape codes. Set by Init().
bool use_ansi = false;

// Returns `code`, or nothing if the terminal wouldn't understand it.
std::string_view Ansi(std::string_view code) { return use_ansi ? code : ""; }

// Returns the number that `text` consists of, or nothing if it is anything
// other than a whole number from `min` to `max`.
std::optional<int> ParseNumber(std::string_view text, int min, int max) {
  const char* end = text.data() + text.size();
  int number = 0;
  const auto [parsed_to, error] = std::from_chars(text.data(), end, number);
  if (error != std::errc() || parsed_to != end || number < min ||
      number > max) {
    return std::nullopt;
  }
  return number;
}

}  // namespace

void Init() {
#ifdef _WIN32
  // Older Windows consoles ignore colours and clearing unless asked.
  const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD mode = 0;
  use_ansi = _isatty(_fileno(stdout)) && GetConsoleMode(out, &mode) &&
             SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#else
  use_ansi = isatty(STDOUT_FILENO);
#endif  // _WIN32
}

void ShowScreen(std::string_view heading) {
  std::println("{}{}{}{}", Ansi("\x1b[2J\x1b[3J\x1b[H"), Ansi("\x1b[36m"),
               kBanner, Ansi("\x1b[0m"));
  std::println("  {}\n", heading);
}

std::optional<std::string> Prompt(std::string_view text) {
  std::print("  {}", text);
  std::fflush(stdout);

  std::string line;
  if (!std::getline(std::cin, line)) return std::nullopt;

  constexpr std::string_view kWhitespace = " \t\r";
  const std::size_t first = line.find_first_not_of(kWhitespace);
  if (first == std::string::npos) return "";
  return line.substr(first, line.find_last_not_of(kWhitespace) - first + 1);
}

std::optional<int> PromptNumber(std::string_view text, int min, int max) {
  while (const std::optional<std::string> answer = Prompt(text)) {
    if (const std::optional<int> number = ParseNumber(*answer, min, max)) {
      return number;
    }
    std::println("  Please enter a number from {} to {}.", min, max);
  }
  return std::nullopt;
}

std::optional<std::vector<int>> ParseNumbers(std::string_view text, int min,
                                             int max) {
  constexpr std::string_view kSeparators = " ,\t";
  std::vector<int> numbers;
  while (true) {
    text.remove_prefix(
        std::min(text.find_first_not_of(kSeparators), text.size()));
    if (text.empty()) return numbers;
    const std::string_view item =
        text.substr(0, text.find_first_of(kSeparators));
    text.remove_prefix(item.size());

    const std::optional<int> number = ParseNumber(item, min, max);
    if (!number) return std::nullopt;
    if (!std::ranges::contains(numbers, *number)) numbers.push_back(*number);
  }
}

std::optional<std::vector<int>> PromptNumbers(std::string_view text, int min,
                                              int max) {
  while (const std::optional<std::string> answer = Prompt(text)) {
    if (auto numbers = ParseNumbers(*answer, min, max)) return numbers;
    std::println("  Please enter numbers from {} to {}, separated by spaces.",
                 min, max);
  }
  return std::nullopt;
}

std::optional<bool> PromptYesNo(std::string_view question) {
  const std::string text = std::format("{} (y/N): ", question);
  while (const std::optional<std::string> answer = Prompt(text)) {
    if (*answer == "y" || *answer == "Y") return true;
    if (answer->empty() || *answer == "n" || *answer == "N") return false;
    std::println("  Please enter y or n.");
  }
  return std::nullopt;
}

void WaitForEnter(std::string_view text) { Prompt(text); }

void ShowStatus(Status status, std::string_view label) {
  // The tags are padded to equal width so that each one fully covers the last.
  switch (status) {
    case Status::kInstalling:
      std::print("  {}[install]  {} {}", Ansi("\x1b[33m"), Ansi("\x1b[0m"),
                 label);
      if (!use_ansi) std::println("");
      break;
    case Status::kInstalled:
      std::println("{}  {}[installed]{} {}", Ansi("\r"), Ansi("\x1b[32m"),
                   Ansi("\x1b[0m"), label);
      break;
    case Status::kFailed:
      std::println("{}  {}[fail]     {} {}", Ansi("\r"), Ansi("\x1b[31m"),
                   Ansi("\x1b[0m"), label);
      break;
  }
  std::fflush(stdout);
}

}  // namespace qes::console
