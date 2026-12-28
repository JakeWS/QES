// SPDX-License-Identifier: Apache-2.0
//
// What QES can install, and which pieces work together.

#ifndef QES_CATALOG_H_
#define QES_CATALOG_H_

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace qes {

// In the order requests pass through them, which is also the order of the
// menus.
enum class Layer { kWebServer, kLanguage, kFramework, kDatabase };

inline constexpr std::array kAllLayers{Layer::kWebServer, Layer::kLanguage,
                                       Layer::kFramework, Layer::kDatabase};

// Returns the name shown in menus, e.g. "Web server".
std::string_view LayerName(Layer layer);

enum class Id {
  kApache,
  kNginx,
  kPhp,
  kNode,
  kPython,
  kWordPress,
  kNextjs,
  kDjango,
  kFlask,
  kMySql,
  kPostgres,
  kSqlite
};

// One piece of software that can fill a layer.
struct Software {
  Id id;
  Layer layer;
  std::string_view name;
  // Docker image and tag suffix. Empty for software installed inside the
  // language's container.
  std::string_view image;
  std::string_view tag_suffix;
  // Where to look up the latest stable version. The first regex capture group
  // is the version.
  std::string_view version_url;
  std::string_view version_pattern;
  // Page that exists only if a version does, with "{}" in place of the version.
  // Empty for software with a Docker image, as Docker Hub is checked instead.
  std::string_view release_url;
  // Needs at least one of these in the stack. Empty means it works with
  // everything.
  std::span<const Id> works_with;

  bool HasVersion() const { return !version_url.empty(); }
};

// "latest" as a version means the lookup failed, so use whatever the registry
// calls latest.
inline constexpr std::string_view kLatest = "latest";

// A piece of software at a chosen version. `software` is never null.
struct Choice {
  const Software* software;
  std::string version;
};

// The software chosen so far, at most one per layer.
struct Stack {
  std::vector<Choice> choices;

  bool Has(Id id) const;

  // Returns the choice for `layer`, which must already have been made.
  const Choice& At(Layer layer) const;
};

// Returns the catalog entry for `id`.
const Software& Find(Id id);

// Returns the software for `layer` that is compatible with what has already
// been chosen. The pointers are never null and are always valid.
std::vector<const Software*> Compatible(Layer layer, const Stack& so_far);

// A ready-made combination, listed in the order of `kAllLayers`.
struct QuickStack {
  std::string_view name;
  std::array<Id, 4> software;
};

std::span<const QuickStack> QuickStacks();

// Returns the Docker image to use, e.g. "python:3.13.1-slim".
std::string ImageReference(const Choice& choice);

}  // namespace qes

#endif  // QES_CATALOG_H_
