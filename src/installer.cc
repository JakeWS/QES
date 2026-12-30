// SPDX-License-Identifier: Apache-2.0

#include "installer.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "catalog.h"
#include "console.h"
#include "project_files.h"
#include "subprocess.h"

namespace qes {

namespace {

// Has Apache check the project's config without starting the stack.
bool ApacheAcceptsConfig(const Choice& apache,
                         const std::filesystem::path& folder,
                         const std::filesystem::path& log) {
  // The empty folder stands in for the site, which Apache expects to exist.
  return RunLogged(
      std::format("docker run --rm --tmpfs /var/www/html -v "
                  "\"./{}/web/apache.conf:/usr/local/apache2/conf/extra/"
                  "qes.conf:ro\" {} httpd -t -c \"Include "
                  "conf/extra/qes.conf\"",
                  folder.generic_string(), ImageReference(apache)),
      log);
}

// Returns the last line of a file that isn't empty.
std::string LastLine(const std::filesystem::path& path) {
  std::ifstream file(path);
  std::string last;
  for (std::string line; std::getline(file, line);) {
    if (!line.empty()) last = line;
  }
  return last;
}

// Runs the project's PHP to see what it makes of the settings.
std::vector<std::string> CheckPhpSettings(const PhpOptions& options,
                                          const std::filesystem::path& folder) {
  // Compose names the image after the project and the service. PHP reports
  // syntax errors on stderr, which Capture() leaves out.
  const std::optional<std::string> info = Capture(std::format(
      "docker run --rm {}-app sh -c \"php-fpm -i 2>&1\"", ProjectName(folder)));
  if (!info) return {"Couldn't check the settings in app/php.ini."};
  return PhpSettingProblems(options, *info);
}

}  // namespace

std::vector<std::string> PhpSettingProblems(const PhpOptions& options,
                                            std::string_view info) {
  std::vector<std::string> problems;

  constexpr std::string_view kSyntaxError = "syntax error, ";
  if (std::size_t start = info.find(kSyntaxError);
      start != std::string_view::npos) {
    start += kSyntaxError.size();
    problems.push_back(std::format(
        "PHP stopped reading app/php.ini at a syntax error: {}",
        info.substr(start, info.find_first_of("\r\n", start) - start)));
  }

  std::string unknown;
  std::vector<std::string_view> seen;
  for (const PhpSetting& setting : options.settings) {
    const std::string_view name = setting.name;
    // These are real, but PHP doesn't list them.
    const bool unlisted = name == "extension" || name == "zend_extension" ||
                          name.starts_with("mysqlnd.");
    if (unlisted || info.contains(std::format("\n{} => ", name)) ||
        std::ranges::contains(seen, name)) {
      continue;
    }
    seen.push_back(name);
    unknown += std::format("{}{}", unknown.empty() ? "" : ", ", name);
  }
  if (!unknown.empty()) {
    problems.push_back(std::format(
        "PHP doesn't know these settings, so it ignores them: {}", unknown));
  }
  return problems;
}

bool DockerIsRunning() { return Capture("docker info").has_value(); }

bool Install(const Stack& stack, const std::filesystem::path& folder) {
  const std::filesystem::path log = folder / kLogName;
  bool all_ok = true;
  bool app_ok = false;

  for (const Choice& choice : stack.choices) {
    const Software& software = *choice.software;
    const std::string label =
        software.HasVersion()
            ? std::format("{} {}", software.name, choice.version)
            : std::format("{} (included with {})", software.name,
                          stack.At(Layer::kLanguage).software->name);
    console::ShowStatus(console::Status::kInstalling, label);

    bool ok = true;
    std::string problem;
    std::vector<std::string> warnings;
    if (!software.image.empty()) {
      ok =
          RunLogged(std::format("docker pull {}", ImageReference(choice)), log);
      if (ok && software.id == Id::kApache) {
        ok = ApacheAcceptsConfig(choice, folder, log);
        if (!ok) problem = LastLine(log);
      }
    } else if (software.layer == Layer::kFramework) {
      const std::string compose = (folder / "compose.yaml").string();
      ok = RunLogged(std::format("docker compose -f \"{}\" build app", compose),
                     log);
      app_ok = ok;
      if (ok && stack.Has(Id::kPhp) && !stack.php.settings.empty()) {
        warnings = CheckPhpSettings(stack.php, folder);
      }
    } else {
      // Bundled with the app, so it is there only if the app was built.
      ok = app_ok;
    }

    console::ShowStatus(
        ok ? console::Status::kInstalled : console::Status::kFailed, label);
    if (!problem.empty()) std::println("              {}", problem);
    for (const std::string& warning : warnings) {
      std::println("              Warning: {}", warning);
    }
    all_ok = all_ok && ok;
  }
  return all_ok;
}

}  // namespace qes
