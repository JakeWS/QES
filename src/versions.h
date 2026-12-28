// SPDX-License-Identifier: Apache-2.0

#ifndef QES_VERSIONS_H_
#define QES_VERSIONS_H_

#include <span>
#include <string>
#include <string_view>

#include "catalog.h"

namespace qes {

// Returns whether `text` looks like "3", "8.3.33" or "19.0-rc.1". Nothing else
// is accepted, as versions end up in shell commands and Dockerfiles.
bool IsValidVersion(std::string_view text);

// Looks up the latest stable version online, remembering the answer. Returns
// "latest" if that fails, or an empty string if `software` has no version of
// its own. Not thread-safe.
std::string LatestVersion(const Software& software);

// Looks up several at once, so that calls to LatestVersion() for these are then
// instant. Not thread-safe.
void PreloadLatestVersions(std::span<const Id> ids);

}  // namespace qes

#endif  // QES_VERSIONS_H_
