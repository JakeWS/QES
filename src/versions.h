// SPDX-License-Identifier: Apache-2.0

#ifndef QES_VERSIONS_H_
#define QES_VERSIONS_H_

#include <optional>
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

enum class VersionStatus { kExists, kMissing, kUnknown };

// Checks online whether the chosen version can be downloaded. The version must
// have passed IsValidVersion(). Returns kUnknown if there was no clear answer,
// e.g. when offline.
VersionStatus CheckVersion(const Choice& choice);

// Reads a name and an optional version, such as "contact-form-7 5.3.1". Without
// one, the version is "latest". Returns nothing if either isn't valid.
std::optional<WordPressAddon> ParseWordPressAddon(WordPressAddon::Kind kind,
                                                  std::string_view text);

// Looks up the latest version of a theme or plugin online. Returns "latest" if
// that fails.
std::string LatestVersion(const WordPressAddon& addon);

// Checks online whether a theme or plugin from ParseWordPressAddon() can be
// downloaded, like CheckVersion().
VersionStatus CheckAddon(const WordPressAddon& addon);

}  // namespace qes

#endif  // QES_VERSIONS_H_
