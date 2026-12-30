// SPDX-License-Identifier: Apache-2.0

#ifndef QES_PROJECT_FILES_H_
#define QES_PROJECT_FILES_H_

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

#include "catalog.h"

namespace qes {

// Returns whether `name` can be used as a folder, in shell commands and as a
// Docker project name, so it is limited to letters, digits, '-' and '_'.
bool IsValidFolderName(std::string_view name);

// Returns the Docker project name for a project folder, e.g. "qes-my-stack".
std::string ProjectName(const std::filesystem::path& folder);

// Creates `folder` and writes compose.yaml, .env, the web server config and the
// app into it. Returns why it failed, or an empty error if it succeeded. Fails
// without changing anything if `folder` already exists.
[[nodiscard]] std::error_code WriteProject(const Stack& stack,
                                           const std::filesystem::path& folder);

}  // namespace qes

#endif  // QES_PROJECT_FILES_H_
