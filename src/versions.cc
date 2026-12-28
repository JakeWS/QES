// SPDX-License-Identifier: Apache-2.0

#include "versions.h"

#include <format>
#include <functional>
#include <future>
#include <map>
#include <optional>
#include <regex>
#include <span>
#include <string>
#include <string_view>

#include "catalog.h"
#include "subprocess.h"

namespace qes {
namespace {

// Returns the versions found so far.
std::map<Id, std::string>& Cache() {
  // Never deleted, so that nothing can use it after it has been destroyed.
  static auto& versions = *new std::map<Id, std::string>;
  return versions;
}

// Fetches the latest version of `software` without using the cache. Safe to
// call from several threads at once.
std::string LookUp(const Software& software) {
  const std::optional<std::string> body = Capture(
      std::format("curl -fsSL --max-time 10 \"{}\"", software.version_url));
  if (!body) return std::string(kLatest);

  std::smatch match;
  const std::regex pattern{std::string(software.version_pattern)};
  if (!std::regex_search(*body, match, pattern) ||
      !IsValidVersion(match[1].str())) {
    return std::string(kLatest);
  }
  return match[1].str();
}

// Returns the address of a page that exists only if the chosen version does.
std::string ReleaseUrl(const Choice& choice) {
  const Software& software = *choice.software;
  if (!software.image.empty()) {
    const std::string image = ImageReference(choice);
    return std::format(
        "https://hub.docker.com/v2/repositories/library/{}/tags/{}",
        software.image, image.substr(image.find(':') + 1));
  }
  std::string url(software.release_url);
  return url.replace(url.find("{}"), 2, choice.version);
}

}  // namespace

bool IsValidVersion(std::string_view text) {
  static const auto& pattern =
      *new std::regex(R"(\d+(\.\d+){0,3}(-?[A-Za-z][A-Za-z0-9.]*)?)");
  return text.size() <= 40 &&
         std::regex_match(text.begin(), text.end(), pattern);
}

std::string LatestVersion(const Software& software) {
  if (!software.HasVersion()) return "";
  auto [it, is_new] = Cache().try_emplace(software.id);
  if (is_new) it->second = LookUp(software);
  return it->second;
}

void PreloadLatestVersions(std::span<const Id> ids) {
  std::map<Id, std::future<std::string>> pending;
  for (const Id id : ids) {
    const Software& software = Find(id);
    if (!software.HasVersion() || Cache().contains(id) ||
        pending.contains(id)) {
      continue;
    }
    pending.emplace(
        id, std::async(std::launch::async, LookUp, std::cref(software)));
  }
  for (auto& [id, result] : pending) {
    Cache().insert_or_assign(id, result.get());
  }
}

VersionStatus CheckVersion(const Choice& choice) {
  // Prints the headers, then the status code after any redirects.
  const std::optional<std::string> response = Capture(
      std::format("curl -sIL --max-time 10 -w \"%{{http_code}}\" \"{}\"",
                  ReleaseUrl(choice)));
  if (!response) return VersionStatus::kUnknown;
  if (response->ends_with("200")) return VersionStatus::kExists;
  if (response->ends_with("404")) return VersionStatus::kMissing;
  return VersionStatus::kUnknown;
}

}  // namespace qes
