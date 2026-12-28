// SPDX-License-Identifier: Apache-2.0

#include "installer.h"

#include <filesystem>
#include <format>
#include <string>

#include "catalog.h"
#include "console.h"
#include "subprocess.h"

namespace qes {

bool DockerIsRunning() { return Capture("docker info").has_value(); }

bool Install(const Stack& stack, const std::filesystem::path& folder) {
  const std::filesystem::path log = folder / kLogName;
  bool all_ok = true;

  for (const Choice& choice : stack.choices) {
    const Software& software = *choice.software;
    const std::string label =
        software.HasVersion()
            ? std::format("{} {}", software.name, choice.version)
            : std::format("{} (included with {})", software.name,
                          stack.At(Layer::kLanguage).software->name);
    console::ShowStatus(console::Status::kInstalling, label);

    bool ok = true;
    if (!software.image.empty()) {
      ok =
          RunLogged(std::format("docker pull {}", ImageReference(choice)), log);
    } else if (software.layer == Layer::kFramework) {
      const std::string compose = (folder / "compose.yaml").string();
      ok = RunLogged(std::format("docker compose -f \"{}\" build app", compose),
                     log);
    } else {
      // Bundled, so it is there only if the layers before it are.
      ok = all_ok;
    }

    console::ShowStatus(
        ok ? console::Status::kInstalled : console::Status::kFailed, label);
    all_ok = all_ok && ok;
  }
  return all_ok;
}

}  // namespace qes
