// SPDX-License-Identifier: Apache-2.0
//
// Quick checks to run after every change. They need no network and install
// nothing. With --online, checks the version lookups instead.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <print>
#include <random>
#include <source_location>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "catalog.h"
#include "console.h"
#include "installer.h"
#include "project_files.h"
#include "subprocess.h"
#include "versions.h"

namespace fs = std::filesystem;

namespace qes {
namespace {

int failures = 0;

void Check(bool ok, std::string_view what,
           std::source_location where = std::source_location::current()) {
  if (ok) return;
  ++failures;
  std::println("FAIL line {}: {}", where.line(), what);
}

std::string ReadFile(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

std::vector<Id> GetIds(const std::vector<const Software*>& items) {
  std::vector<Id> result;
  for (const auto* item : items) result.push_back(item->id);
  return result;
}

void TestVersions() {
  for (const auto* good :
       {"3", "3.13", "8.3.33", "26.10.0", "19.0-rc.1", "3.15.0a1"}) {
    Check(IsValidVersion(good),
          std::format("version '{}' should be accepted", good));
  }
  for (const auto* bad : {"", "latest", "v3.1", "1.", ".1", "1..2", "1 2",
                          "1;calc", "1&calc", "$(x)", "1\"", "../1", "1\n2"}) {
    Check(!IsValidVersion(bad),
          std::format("version '{}' should be rejected", bad));
  }
  Check(!IsValidVersion(std::string(41, '1')),
        "a 41-character version should be rejected");
}

void TestFolderNames() {
  for (const auto* good :
       {"a", "my-stack", "My_Stack2", "2026", "console", "com10"}) {
    Check(IsValidFolderName(good),
          std::format("folder '{}' should be accepted", good));
  }
  for (const auto* bad :
       {"", ".", "..", "../x", "a/b", "a\\b", "C:x", "a b", "-x", "_x", "a.b",
        "a&b", "a\"b", "CON", "nul", "com1", "LPT9"}) {
    Check(!IsValidFolderName(bad),
          std::format("folder '{}' should be rejected", bad));
  }
  Check(IsValidFolderName(std::string(50, 'a')),
        "a 50-character folder should be accepted");
  Check(!IsValidFolderName(std::string(51, 'a')),
        "a 51-character folder should be rejected");
}

void TestNumberLists() {
  using Numbers = std::vector<int>;
  const auto parse = [](std::string_view text) {
    return console::ParseNumbers(text, 1, 27);
  };
  Check(parse("") == Numbers{}, "an empty list should be accepted");
  Check(parse(" 5,1  27,, 5 ") == Numbers{5, 1, 27},
        "a list should be split without repeats");
  for (const auto* bad :
       {"0", "28", "-1", "a", "5 a", "5 28", "5a", "1.5", "99999999999"}) {
    Check(!parse(bad), std::format("list '{}' should be rejected", bad));
  }
}

void TestApacheModules() {
  using Names = std::vector<std::string_view>;
  const auto number = [](std::string_view name) {
    const auto modules = ApacheModules();
    const auto it = std::ranges::find(modules, name, &ApacheModule::name);
    Check(it != modules.end(), std::format("{} should be offered", name));
    return static_cast<int>(it - modules.begin()) + 1;
  };
  Check(ApacheModulesToLoad({}) == Names{}, "no modules");
  Check(ApacheModulesToLoad(
            std::vector{number("dav_fs"), number("dav"), number("cgid")}) ==
            Names{"dav", "dav_fs", "cgid"},
        "a module should load once, after the one it needs");
}

void TestPhpSettings() {
  const auto check = [](std::string_view text, std::string_view name,
                        std::string_view value) {
    const auto setting = ParsePhpSetting(text);
    Check(setting && setting->name == name && setting->value == value,
          std::format("setting '{}' should be accepted", text));
  };
  check("memory_limit=64M", "memory_limit", "64M");
  check("cgi.fix_pathinfo = 0", "cgi.fix_pathinfo", "0");
  check("disable_functions=", "disable_functions", "");
  check("error_reporting=E_ALL & ~E_NOTICE", "error_reporting",
        "E_ALL & ~E_NOTICE");
  check("a=\"b=c\"", "a", "\"b=c\"");
  for (const auto* bad : {"", "memory_limit", "=1", " =1", "[www]=1", "1a=1",
                          ";a=1", "a b=1", "a=1\nb=2", "a=\x80"}) {
    Check(!ParsePhpSetting(bad),
          std::format("setting '{}' should be rejected", bad));
  }

  const auto problems = [](std::vector<PhpSetting> settings,
                           std::string_view info) {
    return PhpSettingProblems({.settings = std::move(settings)}, info);
  };
  constexpr std::string_view kInfo =
      "phpinfo()\nmemory_limit => 64M => 64M\nmax_memory_limit => -1 => -1\n";
  Check(problems({{"memory_limit", "64M"}, {"extension", "x"}}, kInfo).empty(),
        "known settings should give no warning");
  const auto unknown =
      problems({{"limit", "1"}, {"made_up", "1"}, {"made_up", "2"}}, kInfo);
  Check(unknown.size() == 1 && unknown[0].ends_with(": limit, made_up"),
        "unknown settings should be named once");
  const auto syntax =
      problems({{"memory_limit", "(64M"}},
               std::format("PHP:  syntax error, unexpected '(' in x.ini on "
                           "line 1\n{}",
                           kInfo));
  Check(syntax.size() == 1 &&
            syntax[0].ends_with(": unexpected '(' in x.ini on line 1"),
        "a syntax error should be shown");
}

void TestWordPressAddons() {
  using enum WordPressAddon::Kind;
  const auto url = [](WordPressAddon::Kind kind, std::string_view text) {
    const auto addon = ParseWordPressAddon(kind, text);
    return addon ? DownloadUrl(*addon) : "";
  };
  Check(url(kTheme, "twentytwelve 4.3") ==
            "https://downloads.wordpress.org/theme/twentytwelve.4.3.zip",
        "theme with a version");
  Check(url(kPlugin, "contact-form-7  v5.3.1") ==
            "https://downloads.wordpress.org/plugin/contact-form-7.5.3.1.zip",
        "plugin with a version");
  Check(url(kPlugin, "contact-form-7") ==
            "https://downloads.wordpress.org/plugin/contact-form-7.zip",
        "plugin without a version");
  for (const auto* bad :
       {"", " 1.0", "Akismet", "a/b", "../a", "a.b", "-a", "a'b", "a\"b",
        "a;calc", "a&calc", "$(x)", "a 1.0 2", "a 1;calc", "a new"}) {
    Check(!ParseWordPressAddon(kPlugin, bad),
          std::format("plugin '{}' should be rejected", bad));
  }
}

void TestCompatibility() {
  const auto options = [](Layer layer, std::initializer_list<Id> chosen) {
    Stack stack;
    for (const Id id : chosen) stack.choices.emplace_back(&Find(id), "1.0");
    return GetIds(Compatible(layer, stack));
  };
  using V = std::vector<Id>;
  Check(options(Layer::kWebServer, {}) == V{Id::kApache, Id::kNginx},
        "web servers");
  Check(options(Layer::kLanguage, {Id::kNginx}) ==
            V{Id::kPhp, Id::kNode, Id::kPython},
        "languages");
  Check(options(Layer::kFramework, {Id::kPhp}) == V{Id::kWordPress},
        "PHP frameworks");
  Check(options(Layer::kFramework, {Id::kNode}) == V{Id::kNextjs},
        "Node.js frameworks");
  Check(options(Layer::kFramework, {Id::kPython}) == V{Id::kDjango, Id::kFlask},
        "Python frameworks");
  Check(options(Layer::kDatabase, {Id::kPhp, Id::kWordPress}) == V{Id::kMySql},
        "WordPress databases");
  for (const Id framework : {Id::kNextjs, Id::kDjango, Id::kFlask}) {
    Check(
        options(Layer::kDatabase, {framework}) == V{Id::kPostgres, Id::kSqlite},
        std::format("{} databases", Find(framework).name));
  }
}

void TestImageReferences() {
  const auto image = [](Id id, std::string version) {
    return ImageReference({&Find(id), std::move(version)});
  };
  Check(image(Id::kNginx, "1.30.1") == "nginx:1.30.1", "nginx image");
  Check(image(Id::kNginx, "latest") == "nginx:latest", "latest nginx image");
  Check(image(Id::kPhp, "8.3.33") == "php:8.3.33-fpm", "PHP image");
  Check(image(Id::kPython, "latest") == "python:slim", "latest Python image");
}

// Calls visit() with every stack that the manual menu can produce.
template <typename Visitor>
void ForEachStack(const Visitor& visit, Stack stack = {}) {
  if (stack.choices.size() == kAllLayers.size()) return visit(stack);
  for (const auto* software :
       Compatible(kAllLayers[stack.choices.size()], stack)) {
    Stack next = stack;
    next.choices.emplace_back(software, software->HasVersion() ? "1.2.3" : "");
    ForEachStack(visit, std::move(next));
  }
}

void TestQuickStacks() {
  for (const auto& quick : QuickStacks()) {
    Stack stack;
    for (std::size_t i = 0; i < quick.software.size(); ++i) {
      const auto options = GetIds(Compatible(kAllLayers[i], stack));
      Check(std::ranges::contains(options, quick.software[i]),
            std::format("quick stack {}: {} doesn't fit", quick.name,
                        Find(quick.software[i]).name));
      stack.choices.emplace_back(&Find(quick.software[i]), "1.2.3");
    }
  }
}

void TestProjectFiles(const fs::path& temp) {
  // Reading compose files needs the docker command, but Docker doesn't have to
  // be running.
  const bool have_compose = Capture("docker compose version").has_value();
  if (!have_compose) {
    std::println("SKIPPED: Docker Compose checks (docker command not found)");
  }

  int count = 0;
  ForEachStack([&](const Stack& stack) {
    std::string name;
    for (const auto& choice : stack.choices) {
      name += std::format("{} ", choice.software->name);
    }

    const auto folder = temp / std::format("Stack{}", ++count);
    Check(!WriteProject(stack, folder),
          name + "project files should be written");
    const auto compose = ReadFile(folder / "compose.yaml");
    const auto dockerfile = ReadFile(folder / "app" / "Dockerfile");

    Check(compose.starts_with(std::format("name: qes-stack{}\n", count)),
          name + "project name should be lowercase");
    Check(compose.contains("\"127.0.0.1:${QES_PORT}:80\""),
          name + "should only listen on this computer");
    Check(std::ranges::count(compose, '\r') == 0,
          name + "should use Linux line endings");
    Check(dockerfile.starts_with(std::format(
              "FROM {}\n", ImageReference(stack.At(Layer::kLanguage)))),
          name + "Dockerfile should use the chosen language");
    Check(dockerfile.find("1.2.3", dockerfile.find('\n')) != std::string::npos,
          name + "Dockerfile should pin the framework");
    for (const auto& choice : stack.choices) {
      if (choice.software->image.empty() ||
          choice.software->layer == Layer::kLanguage) {
        continue;
      }
      Check(
          compose.contains(std::format("image: {}\n", ImageReference(choice))),
          std::format("{}compose.yaml should use {}", name,
                      choice.software->name));
    }
    Check(fs::exists(folder / "web" /
                     (stack.Has(Id::kApache) ? "apache.conf" : "nginx.conf")),
          name + "web config");
    if (have_compose) {
      Check(Capture(std::format("docker compose -f \"{}\" config -q",
                                (folder / "compose.yaml").string()))
                .has_value(),
            name + "compose.yaml should be valid");
    }

    if (count == 1) {
      const bool refused =
          WriteProject(stack, folder) == std::errc::file_exists;
      Check(refused, "an existing folder should never be overwritten");
      Check(ReadFile(temp / "Stack1" / ".env").size() > 60,
            ".env should contain a secret");
    }
  });
  Check(count == 14,
        std::format("expected 14 possible stacks but found {}", count));
}

void TestApacheOptions(const fs::path& temp) {
  const auto config = [&temp](std::string_view name,
                              std::initializer_list<Id> ids,
                              ApacheOptions options) {
    Stack stack;
    for (const Id id : ids) stack.choices.emplace_back(&Find(id), "1.2.3");
    stack.apache = std::move(options);
    Check(!WriteProject(stack, temp / name),
          "Apache project should be written");
    return ReadFile(temp / name / "web" / "apache.conf");
  };
  const auto php = {Id::kApache, Id::kPhp, Id::kWordPress, Id::kMySql};
  const auto flask = {Id::kApache, Id::kPython, Id::kFlask, Id::kSqlite};
  const ApacheOptions all{
      .http2 = true, .directory_listing = true, .modules = {"dav", "dav_fs"}};

  const auto plain = config("plain", php, {});
  Check(!plain.contains("http2") && !plain.contains("Indexes"),
        "Apache options should be off by default");
  const auto full = config("full", php, all);
  Check(full == plain +
                    "\nLoadModule http2_module modules/mod_http2.so\n"
                    "Protocols h2c http/1.1\n"
                    "\nLoadModule dav_module modules/mod_dav.so\n"
                    "LoadModule dav_fs_module modules/mod_dav_fs.so\n"
                    "\n<Directory /var/www/html>\n    Options +Indexes\n"
                    "</Directory>\n",
        "Apache options should be added to the usual config");
  const auto http = config("http", flask, all);
  Check(http.contains("Protocols h2c") && !http.contains("Indexes"),
        "directory listing should be for PHP only");
}

void TestPhpOptions(const fs::path& temp) {
  const auto write = [&temp](std::string_view name, PhpOptions options) {
    Stack stack;
    for (const Id id : {Id::kNginx, Id::kPhp, Id::kWordPress, Id::kMySql}) {
      stack.choices.emplace_back(&Find(id), "1.2.3");
    }
    stack.php = std::move(options);
    Check(!WriteProject(stack, temp / name), "PHP project should be written");
    return ReadFile(temp / name / "app" / "Dockerfile");
  };
  const auto extension = [](std::string_view name) {
    const auto extensions = PhpExtensions();
    const auto it = std::ranges::find(extensions, name, &PhpExtension::name);
    Check(it != extensions.end(), std::format("{} should be offered", name));
    return &*it;
  };

  const auto plain = write("php-plain", {});
  Check(plain.contains("\nRUN docker-php-ext-install mysqli\n") &&
            !plain.contains("apt-get") && !plain.contains("php.ini") &&
            !fs::exists(temp / "php-plain" / "app" / "php.ini"),
        "PHP options should be off by default");

  const auto full = write(
      "php-full",
      {.extensions = {extension("gd"), extension("exif"), extension("zip")},
       .settings = {{"memory_limit", "64M"}, {"a", ""}}});
  Check(full.contains("--no-install-recommends libfreetype-dev libjpeg-dev "
                      "libpng-dev libzip-dev\n"
                      "RUN docker-php-ext-configure gd --with-freetype "
                      "--with-jpeg\n"
                      "RUN docker-php-ext-install mysqli gd exif zip\n"),
        "extensions should be installed with their packages");
  Check(full.ends_with("COPY php.ini /usr/local/etc/php/conf.d/qes.ini\n"),
        "php.ini should be used");
  Check(ReadFile(temp / "php-full" / "app" / "php.ini") ==
            "memory_limit=64M\na=\n",
        "php.ini should contain the settings");
}

void TestWordPressOptions(const fs::path& temp) {
  using enum WordPressAddon::Kind;
  const auto write = [&temp](std::string_view name, WordPressOptions options) {
    Stack stack;
    for (const Id id : {Id::kNginx, Id::kPhp, Id::kWordPress, Id::kMySql}) {
      stack.choices.emplace_back(&Find(id), "1.2.3");
    }
    stack.wordpress = std::move(options);
    Check(!WriteProject(stack, temp / name),
          "WordPress project should be written");
    return temp / name / "app";
  };

  const auto plain = write("wp-plain", {});
  const auto plain_config = ReadFile(plain / "wp-config.php");
  Check(!plain_config.contains("WP_D") && !fs::exists(plain / "wp-content") &&
            !ReadFile(plain / "Dockerfile").contains("wp-content"),
        "WordPress options should be off by default");

  const auto full =
      write("wp-full",
            {.theme = {{kTheme, "sky", "4.3"}},
             .plugins = {{kPlugin, "one", "1.0"}, {kPlugin, "two", "latest"}},
             .debug = true,
             .content_folder = true});
  Check(ReadFile(full / "wp-config.php")
            .contains("true);\n\ndefine('WP_DEFAULT_THEME', 'sky');\n"
                      "define('WP_DEBUG', true);\n\n$table_prefix"),
        "wp-config.php should set the theme and debug mode");
  const auto dockerfile = ReadFile(full / "Dockerfile");
  const auto theme = dockerfile.find(
      "RUN rm -rf /var/www/html/wp-content/themes/sky \\\n"
      "    && curl -fsSL https://downloads.wordpress.org/theme/sky.4.3.zip ");
  const auto one = dockerfile.find("/plugin/one.1.0.zip ");
  const auto two = dockerfile.find("/plugin/two.zip ");
  const auto copy =
      dockerfile.find("COPY wp-content/ /var/www/html/wp-content/\n");
  const auto owner = dockerfile.find("RUN chown");
  Check(theme < one && one < two && two < copy && copy < owner &&
            owner != std::string::npos,
        "themes and plugins should be installed in order");
  Check(fs::is_directory(full / "wp-content" / "themes") &&
            fs::is_directory(full / "wp-content" / "plugins"),
        "wp-content should be created");
}

void TestOnline() {
  for (const Id id : {Id::kApache, Id::kNginx, Id::kPhp, Id::kNode, Id::kPython,
                      Id::kWordPress, Id::kNextjs, Id::kDjango, Id::kFlask,
                      Id::kMySql, Id::kPostgres}) {
    const auto& software = Find(id);
    const auto version = LatestVersion(software);
    std::println("{} {}", software.name, version);
    Check(version != kLatest,
          std::format("no version found for {}", software.name));
    Check(CheckVersion({&software, version}) == VersionStatus::kExists,
          std::format("{} {} should exist", software.name, version));
    Check(CheckVersion({&software, "999.9.9"}) == VersionStatus::kMissing,
          std::format("{} 999.9.9 shouldn't exist", software.name));
  }
  // npm accepts partial versions, so the check has to as well.
  Check(CheckVersion({&Find(Id::kNextjs), "16"}) == VersionStatus::kExists,
        "Next.js 16 should exist");

  using enum WordPressAddon::Kind;
  for (const auto& [kind, slug] :
       {std::pair{kTheme, "twentytwelve"}, {kPlugin, "contact-form-7"}}) {
    const auto version = LatestVersion(WordPressAddon{kind, slug, ""});
    std::println("{} {}", slug, version);
    Check(version != kLatest, std::format("no version found for {}", slug));
    Check(CheckAddon({kind, slug, version}) == VersionStatus::kExists,
          std::format("{} {} should exist", slug, version));
    Check(CheckAddon({kind, slug, "999.9"}) == VersionStatus::kMissing,
          std::format("{} 999.9 shouldn't exist", slug));
  }
}

// Runs the tests and returns whether they all passed.
bool RunTests(bool online) {
  if (online) {
    TestOnline();
  } else {
    TestVersions();
    TestFolderNames();
    TestNumberLists();
    TestApacheModules();
    TestPhpSettings();
    TestWordPressAddons();
    TestCompatibility();
    TestImageReferences();
    TestQuickStacks();

    std::error_code error;
    const fs::path temp =
        fs::temp_directory_path(error) /
        std::format("qes-tests-{:08x}", std::random_device()());
    if (!error) fs::create_directory(temp, error);
    Check(!error, "a temporary folder should be created");
    if (!error) {
      TestProjectFiles(temp);
      TestApacheOptions(temp);
      TestPhpOptions(temp);
      TestWordPressOptions(temp);
    }
    fs::remove_all(temp, error);
  }
  if (failures == 0) {
    std::println("All passed");
  } else {
    std::println("{} failed", failures);
  }
  return failures == 0;
}

}  // namespace
}  // namespace qes

int main(int argc, char** argv) {
  const bool online = argc > 1 && std::string_view(argv[1]) == "--online";
  return qes::RunTests(online) ? 0 : 1;
}
