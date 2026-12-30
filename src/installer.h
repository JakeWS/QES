// SPDX-License-Identifier: Apache-2.0

#ifndef QES_INSTALLER_H_
#define QES_INSTALLER_H_

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "catalog.h"

namespace qes {

// The file in the project folder that Install() writes command output to.
inline constexpr std::string_view kLogName = "qes-install.log";

bool DockerIsRunning();

// Returns what is wrong with `options.settings`, one sentence each, going by
// what "php-fpm -i" printed with them in place. PHP itself only ignores them.
std::vector<std::string> PhpSettingProblems(const PhpOptions& options,
                                            std::string_view info);

// Downloads or builds every layer of a project made by WriteProject(), showing
// the status of each. Carries on past failures so that every problem shows up
// at once. Also checks that Apache accepts its config, printing the error if it
// doesn't, and warns about settings that PHP ignores. Returns whether all
// succeeded.
bool Install(const Stack& stack, const std::filesystem::path& folder);

}  // namespace qes

#endif  // QES_INSTALLER_H_
