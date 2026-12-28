// SPDX-License-Identifier: Apache-2.0

#include "installer.h"

#include <filesystem>
#include <format>
#include <fstream>
#include <print>
#include <string>

#include "catalog.h"
#include "console.h"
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

}  // namespace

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
    } else {
      // Bundled with the app, so it is there only if the app was built.
      ok = app_ok;
    }

    console::ShowStatus(
        ok ? console::Status::kInstalled : console::Status::kFailed, label);
    if (!problem.empty()) std::println("              {}", problem);
    all_ok = all_ok && ok;
  }
  return all_ok;
}

}  // namespace qes
