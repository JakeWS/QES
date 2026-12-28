// SPDX-License-Identifier: Apache-2.0
//
// Running other programs. Commands go through the shell, so only build them
// from constants and from input that has passed a validator.

#ifndef QES_SUBPROCESS_H_
#define QES_SUBPROCESS_H_

#include <filesystem>
#include <optional>
#include <string>

namespace qes {

// Runs a command and returns what it printed, or nothing if it failed.
std::optional<std::string> Capture(const std::string& command);

// Runs a command, appending all its output to the file `log`. Returns whether
// it succeeded.
bool RunLogged(const std::string& command, const std::filesystem::path& log);

}  // namespace qes

#endif  // QES_SUBPROCESS_H_
