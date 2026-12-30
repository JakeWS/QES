// SPDX-License-Identifier: Apache-2.0
//
// What QES can install, and which pieces work together.

#ifndef QES_CATALOG_H_
#define QES_CATALOG_H_

#include <array>
#include <optional>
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

// An optional Apache module, named without "mod_" or "_module".
struct ApacheModule {
  std::string_view name;
  // Another module that has to be loaded first, or empty.
  std::string_view needs = "";
};

// Returns the modules to offer. Each is in the official image, but off.
std::span<const ApacheModule> ApacheModules();

// Turns numbers from the menu, where 1 is the first of ApacheModules(), into
// names in the order to load them, including any that they need.
std::vector<std::string_view> ApacheModulesToLoad(std::span<const int> numbers);

// Extra settings for Apache. The defaults change nothing.
struct ApacheOptions {
  // HTTP/2 without TLS, known as h2c.
  bool http2 = false;
  // Lists the files in folders that have no index page. Only for PHP stacks, as
  // the others have no files for Apache to serve.
  bool directory_listing = false;
  // Names from ApacheModulesToLoad().
  std::vector<std::string_view> modules;
};

// An optional PHP extension.
struct PhpExtension {
  std::string_view name;
  // Debian packages it needs to build, separated by spaces, or empty.
  std::string_view packages = "";
  // Arguments for docker-php-ext-configure, or empty.
  std::string_view configure = "";
  // Which PHP versions it is for, or empty if any.
  std::string_view note = "";
};

// Returns the extensions to offer. None is in every version of the official
// image.
std::span<const PhpExtension> PhpExtensions();

// A line of php.ini.
struct PhpSetting {
  std::string name;
  std::string value;
};

// Reads a setting such as "memory_limit=64M". Returns nothing if it isn't a
// name and a value in printable ASCII. PHP may still not know the name.
std::optional<PhpSetting> ParsePhpSetting(std::string_view text);

// Extra settings for PHP. The defaults change nothing.
struct PhpOptions {
  // Never null, and without repeats.
  std::vector<const PhpExtension*> extensions;
  std::vector<PhpSetting> settings;
};

// A theme or plugin from wordpress.org.
struct WordPressAddon {
  enum class Kind { kTheme, kPlugin };

  Kind kind;
  // The last part of its wordpress.org address, e.g. "contact-form-7".
  std::string slug;
  std::string version;
};

// Returns the address of the zip file to download.
std::string DownloadUrl(const WordPressAddon& addon);

// Extra settings for WordPress. The defaults change nothing.
struct WordPressOptions {
  // Active on the new site, instead of WordPress's own default.
  std::optional<WordPressAddon> theme;
  // Installed, but not activated.
  std::vector<WordPressAddon> plugins;
  // Shows PHP errors on the page.
  bool debug = false;
  // Copies app/wp-content into the site, for themes and plugins that aren't on
  // wordpress.org.
  bool content_folder = false;
};

// The software chosen so far, at most one per layer.
struct Stack {
  std::vector<Choice> choices;
  // Ignored unless Apache is one of the choices.
  ApacheOptions apache = {};
  // Ignored unless PHP is one of the choices.
  PhpOptions php = {};
  // Ignored unless WordPress is one of the choices.
  WordPressOptions wordpress = {};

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
