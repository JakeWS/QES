// SPDX-License-Identifier: Apache-2.0

#include "catalog.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace qes {
namespace {

constexpr std::string_view kEolPattern = R"re("latest":\{"name":"([^"]+)")re";

// Values for Software::works_with.
constexpr std::span<const Id> kAnything;
constexpr std::array kPhpOnly{Id::kPhp};
constexpr std::array kNodeOnly{Id::kNode};
constexpr std::array kPythonOnly{Id::kPython};
constexpr std::array kWordPressOnly{Id::kWordPress};
constexpr std::array kAnyAppFramework{Id::kNextjs, Id::kDjango, Id::kFlask};

constexpr Software kCatalog[] = {
    // clang-format off: keeps the long URL in one piece.
    {Id::kApache, Layer::kWebServer, "Apache", "httpd", "",
     "https://endoflife.date/api/v1/products/apache-http-server/releases/latest",
     kEolPattern, "", kAnything},
    {Id::kNginx, Layer::kWebServer, "Nginx", "nginx", "",
     "https://endoflife.date/api/v1/products/nginx",
     R"re("latest":\{"name":"(\d+\.\d*[02468]\.\d+)")re", "", kAnything},
    {Id::kPhp, Layer::kLanguage, "PHP", "php", "fpm",
     "https://endoflife.date/api/v1/products/php/releases/latest", kEolPattern,
     "", kAnything},
    {Id::kNode, Layer::kLanguage, "Node.js", "node", "slim",
     "https://endoflife.date/api/v1/products/nodejs/releases/latest",
     kEolPattern, "", kAnything},
    {Id::kPython, Layer::kLanguage, "Python", "python", "slim",
     "https://endoflife.date/api/v1/products/python/releases/latest",
     kEolPattern, "", kAnything},

    {Id::kWordPress, Layer::kFramework, "WordPress", "", "",
     "https://endoflife.date/api/v1/products/wordpress/releases/latest",
     kEolPattern, "https://wordpress.org/wordpress-{}.tar.gz", kPhpOnly},
    {Id::kNextjs, Layer::kFramework, "Next.js", "", "",
     "https://endoflife.date/api/v1/products/nextjs/releases/latest",
     kEolPattern, "https://unpkg.com/next@{}/package.json", kNodeOnly},
    {Id::kDjango, Layer::kFramework, "Django", "", "",
     "https://endoflife.date/api/v1/products/django/releases/latest",
     kEolPattern, "https://pypi.org/pypi/django/{}/json", kPythonOnly},
    {Id::kFlask, Layer::kFramework, "Flask", "", "",
     "https://pypi.org/pypi/flask/json", R"re("version":"([^"]+)")re",
     "https://pypi.org/pypi/flask/{}/json", kPythonOnly},
    {Id::kMySql, Layer::kDatabase, "MySQL", "mysql", "",
     "https://endoflife.date/api/v1/products/mysql/releases/latest",
     kEolPattern, "", kWordPressOnly},
    {Id::kPostgres, Layer::kDatabase, "PostgreSQL", "postgres", "",
     "https://endoflife.date/api/v1/products/postgresql/releases/latest",
     kEolPattern, "", kAnyAppFramework},
    {Id::kSqlite, Layer::kDatabase, "SQLite", "", "", "", "", "",
     kAnyAppFramework},
};

constexpr ApacheModule kApacheModules[] = {
    {"auth_digest"},
    {"authnz_ldap", "ldap"},
    {"brotli"},
    {"cache_disk", "cache"},
    {"cgid"},
    {"dav"},
    {"dav_fs", "dav"},
    {"deflate"},
    {"ext_filter"},
    {"include"},
    {"info"},
    {"lua"},
    {"negotiation"},
    {"proxy_ajp"},
    {"proxy_balancer", "slotmem_shm"},
    {"proxy_connect"},
    {"proxy_ftp"},
    {"proxy_http"},
    {"proxy_uwsgi"},
    {"proxy_wstunnel"},
    {"remoteip"},
    {"rewrite"},
    {"session_cookie", "session"},
    {"session_crypto", "session"},
    {"ssl"},
    {"userdir"},
    {"vhost_alias"},
};

constexpr PhpExtension kPhpExtensions[] = {
    {"bcmath"},
    {"calendar"},
    {"exif"},
    // Building it again where it is built in fails.
    {"ftp", "", "", "already in PHP 8.1 and older"},
    // Debian no longer has these packages for the images of older versions.
    {"gd", "libfreetype-dev libjpeg-dev libpng-dev",
     "--with-freetype --with-jpeg", "PHP 8.1 or newer"},
    {"gettext"},
    {"intl", "libicu-dev", "", "PHP 8.1 or newer"},
    {"pcntl"},
    {"pdo_mysql"},
    {"shmop"},
    {"soap", "libxml2-dev", "", "PHP 8.1 or newer"},
    {"sockets"},
    {"sysvmsg"},
    {"sysvsem"},
    {"sysvshm"},
    {"zip", "libzip-dev"},
};

constexpr std::array kQuickStacks{
    QuickStack{"WordPress",
               {Id::kApache, Id::kPhp, Id::kWordPress, Id::kMySql}},
    QuickStack{"Next.js", {Id::kNginx, Id::kNode, Id::kNextjs, Id::kPostgres}},
    QuickStack{"Django", {Id::kNginx, Id::kPython, Id::kDjango, Id::kPostgres}},
};

}  // namespace

std::string_view LayerName(Layer layer) {
  switch (layer) {
    case Layer::kWebServer:
      return "Web server";
    case Layer::kLanguage:
      return "Language";
    case Layer::kFramework:
      return "Framework";
    case Layer::kDatabase:
      return "Database";
  }
  std::abort();
}

bool Stack::Has(Id id) const {
  return std::ranges::any_of(choices, [id](const Choice& choice) {
    return choice.software->id == id;
  });
}

const Choice& Stack::At(Layer layer) const {
  const auto it = std::ranges::find_if(choices, [layer](const Choice& choice) {
    return choice.software->layer == layer;
  });
  if (it == choices.end()) std::abort();
  return *it;
}

const Software& Find(Id id) {
  return *std::ranges::find(kCatalog, id, &Software::id);
}

std::vector<const Software*> Compatible(Layer layer, const Stack& so_far) {
  std::vector<const Software*> result;
  for (const Software& item : kCatalog) {
    const bool fits = item.works_with.empty() ||
                      std::ranges::any_of(item.works_with, [&so_far](Id id) {
                        return so_far.Has(id);
                      });
    if (item.layer == layer && fits) result.push_back(&item);
  }
  return result;
}

std::span<const ApacheModule> ApacheModules() { return kApacheModules; }

std::vector<std::string_view> ApacheModulesToLoad(
    std::span<const int> numbers) {
  std::vector<std::string_view> names;
  const auto add = [&names](std::string_view name) {
    if (!name.empty() && !std::ranges::contains(names, name)) {
      names.push_back(name);
    }
  };
  for (const int number : numbers) {
    const ApacheModule& module = kApacheModules[number - 1];
    add(module.needs);
    add(module.name);
  }
  return names;
}

std::span<const PhpExtension> PhpExtensions() { return kPhpExtensions; }

std::optional<PhpSetting> ParsePhpSetting(std::string_view text) {
  constexpr std::string_view kLetters =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
  constexpr std::string_view kNameCharacters =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-";

  const std::size_t equals = text.find('=');
  if (equals == std::string_view::npos) return std::nullopt;
  std::string_view name = text.substr(0, equals);
  name = name.substr(0, name.find_last_not_of(' ') + 1);
  std::string_view value = text.substr(equals + 1);
  value.remove_prefix(std::min(value.find_first_not_of(' '), value.size()));

  if (name.empty() || !kLetters.contains(name.front()) ||
      name.find_first_not_of(kNameCharacters) != std::string_view::npos ||
      !std::ranges::all_of(value, [](char c) { return c >= ' ' && c <= '~'; })) {
    return std::nullopt;
  }
  return PhpSetting{std::string(name), std::string(value)};
}

std::string DownloadUrl(const WordPressAddon& addon) {
  return std::format(
      "https://downloads.wordpress.org/{}/{}{}.zip",
      addon.kind == WordPressAddon::Kind::kTheme ? "theme" : "plugin",
      addon.slug,
      addon.version == kLatest ? "" : std::format(".{}", addon.version));
}

std::span<const QuickStack> QuickStacks() { return kQuickStacks; }

std::string ImageReference(const Choice& choice) {
  const Software& software = *choice.software;
  if (software.tag_suffix.empty()) {
    return std::format("{}:{}", software.image, choice.version);
  }
  if (choice.version == kLatest) {
    return std::format("{}:{}", software.image, software.tag_suffix);
  }
  return std::format("{}:{}-{}", software.image, choice.version,
                     software.tag_suffix);
}

}  // namespace qes
