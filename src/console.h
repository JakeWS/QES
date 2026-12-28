// SPDX-License-Identifier: Apache-2.0
//
// Everything that touches the terminal.
//
// Prompts return nothing once input has ended (Ctrl+Z / Ctrl+D), and keep doing
// so. Callers must stop asking then, or they would loop forever.

#ifndef QES_CONSOLE_H_
#define QES_CONSOLE_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qes::console {

// Turns on colours and screen clearing if the terminal supports them. Call this
// before anything else here.
void Init();

// Clears the screen and prints the QES banner with a heading under it.
void ShowScreen(std::string_view heading);

// Reads a line with surrounding whitespace removed.
std::optional<std::string> Prompt(std::string_view text);

// Asks until the answer is a whole number from `min` to `max`.
std::optional<int> PromptNumber(std::string_view text, int min, int max);

// Reads a list such as "1, 4 7", where repeats are dropped. Returns nothing if
// any of it isn't a whole number from `min` to `max`.
std::optional<std::vector<int>> ParseNumbers(std::string_view text, int min,
                                             int max);

// Asks until the answer is a list that ParseNumbers() accepts. Enter gives an
// empty list.
std::optional<std::vector<int>> PromptNumbers(std::string_view text, int min,
                                              int max);

// Asks a yes or no question. Enter means no.
std::optional<bool> PromptYesNo(std::string_view question);

void WaitForEnter(std::string_view text);

enum class Status { kInstalling, kInstalled, kFailed };

// Prints a status line. `kInstalling` leaves the line open so that the next
// status for the same label replaces it.
void ShowStatus(Status status, std::string_view label);

}  // namespace qes::console

#endif  // QES_CONSOLE_H_
