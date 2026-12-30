// SPDX-License-Identifier: Apache-2.0
//
// The menus, and the steps from a menu choice to an installed stack.

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "catalog.h"
#include "console.h"
#include "installer.h"
#include "project_files.h"
#include "versions.h"

namespace fs = std::filesystem;

namespace qes {
namespace {

// Asks until the answer is a usable name for a new folder. Returns nothing if
// input ends.
std::optional<std::string> PromptFolder() {
  while (std::optional<std::string> name = console::Prompt("Folder name: ")) {
    std::error_code ignored;
    if (!IsValidFolderName(*name)) {
      std::println(
          "  Use up to 50 letters, digits, '-' or '_', starting with a letter "
          "or digit.");
    } else if (fs::exists(*name, ignored)) {
      std::println("  '{}' already exists. Choose another name.", *name);
    } else {
      return name;
    }
  }
  return std::nullopt;
}

// Returns the full path as UTF-8, which is what std::println expects.
// path::string() can't represent every folder name on Windows.
std::string FullPath(const fs::path& path) {
  std::error_code ignored;
  const std::u8string text = fs::absolute(path, ignored).u8string();
  return std::string(text.begin(), text.end());
}

// Asks for a folder, then writes and installs `stack` there. Returns false if
// the project files couldn't be written.
bool InstallStack(const Stack& stack) {
  std::println("");
  const std::optional<std::string> name = PromptFolder();
  if (!name) return true;
  const fs::path folder = *name;
  std::println("\n  Installing into {}\n", FullPath(folder));

  if (const std::error_code error = WriteProject(stack, folder)) {
    std::println(stderr, "\n  Error: couldn't write the project files: {}",
                 error.message());
    return false;
  }
  if (Install(stack, folder)) {
    std::println("\n  Done. Application can be started with:\n");
    std::println("    cd ./{}; docker compose up -d\n", (folder).string());
  } else {
    std::println("\n  Something failed. See {} for details.",
                 (folder / kLogName).string());
  }
  std::println("");
  console::WaitForEnter("Press Enter to close.");
  return true;
}

// Shows the ready-made stacks. Returns nothing if the user goes back.
std::optional<Stack> ChooseQuickStack() {
  console::ShowScreen("Quick");
  std::println("  Looking up the latest versions...");

  std::vector<Id> ids;
  for (const QuickStack& quick : QuickStacks()) {
    ids.append_range(quick.software);
  }
  PreloadLatestVersions(ids);

  console::ShowScreen("Quick");
  std::vector<Stack> stacks;
  for (const QuickStack& quick : QuickStacks()) {
    Stack& stack = stacks.emplace_back();
    std::println("  {}. {}", stacks.size(), quick.name);
    for (const Id id : quick.software) {
      const Software& software = Find(id);
      stack.choices.emplace_back(&software, LatestVersion(software));
      std::println("       {} {}", software.name, stack.choices.back().version);
    }
    std::println("");
  }
  std::println("  0. Back\n");

  const int choice = console::PromptNumber("Choose a stack: ", 0,
                                           static_cast<int>(stacks.size()))
                         .value_or(0);
  if (choice == 0) return std::nullopt;
  return stacks[choice - 1];
}

// Asks until the answer is a version of `software` that exists, or one that
// can't be checked. Returns nothing if input ends.
std::optional<std::string> PromptVersion(const Software& software) {
  const std::string latest = LatestVersion(software);
  // The number is left out if the lookup failed.
  const std::string question =
      std::format("{} version (Leave blank for latest{}): ", software.name,
                  latest == kLatest ? "" : std::format(" | v{}", latest));
  while (std::optional<std::string> version = console::Prompt(question)) {
    if (version->starts_with('v')) version->erase(0, 1);
    if (version->empty() || *version == kLatest) {
      std::println("  Using {} {}", software.name, latest);
      return latest;
    }
    if (!IsValidVersion(*version)) {
      std::println("  Enter a version such as 3.1.2.");
      continue;
    }
    switch (CheckVersion({&software, *version})) {
      case VersionStatus::kExists:
        return version;
      case VersionStatus::kMissing:
        std::println("  Couldn't find {} {}. Try another version.",
                     software.name, *version);
        break;
      case VersionStatus::kUnknown:
        std::println("  Couldn't check that {} {} exists. Using it anyway.",
                     software.name, *version);
        return version;
    }
  }
  return std::nullopt;
}

// Lists `items` by number and asks for any of them. Returns their numbers, or
// nothing if input ends.
std::optional<std::vector<int>> PromptItems(
    std::string_view heading, const std::vector<std::string>& items) {
  std::println("    {}", heading);
  for (std::size_t i = 0; i < items.size(); ++i) {
    std::println("      {}. {}", i + 1, items[i]);
  }
  return console::PromptNumbers(
      "  Choose any, such as 5 6 (Leave blank for none): ", 1,
      static_cast<int>(items.size()));
}

// Asks for Apache's extra settings, except for directory listing, which depends
// on the language. Returns nothing if input ends.
std::optional<ApacheOptions> PromptApacheOptions() {
  ApacheOptions options;
  const std::optional<bool> http2 =
      console::PromptYesNo("  HTTP/2, without TLS?");
  if (!http2) return std::nullopt;
  options.http2 = *http2;

  std::vector<std::string> modules;
  for (const ApacheModule& module : ApacheModules()) {
    modules.emplace_back(module.name);
  }
  const std::optional<std::vector<int>> chosen =
      PromptItems("Extra modules", modules);
  if (!chosen) return std::nullopt;
  options.modules = ApacheModulesToLoad(*chosen);
  return options;
}

// Asks for PHP's extra settings. Returns nothing if input ends.
std::optional<PhpOptions> PromptPhpOptions() {
  const std::span<const PhpExtension> extensions = PhpExtensions();
  std::vector<std::string> labels;
  for (const PhpExtension& extension : extensions) {
    labels.push_back(
        extension.note.empty()
            ? std::string(extension.name)
            : std::format("{} ({})", extension.name, extension.note));
  }
  const std::optional<std::vector<int>> chosen =
      PromptItems("Extra extensions", labels);
  if (!chosen) return std::nullopt;

  PhpOptions options;
  for (const int number : *chosen) {
    options.extensions.push_back(&extensions[number - 1]);
  }

  std::println("    php.ini settings, one at a time, such as memory_limit=64M");
  while (const std::optional<std::string> answer =
             console::Prompt("  Setting (Leave blank to finish): ")) {
    if (answer->empty()) return options;
    if (std::optional<PhpSetting> setting = ParsePhpSetting(*answer)) {
      options.settings.push_back(*std::move(setting));
    } else {
      std::println("  Enter a name and a value, such as memory_limit=64M.");
    }
  }
  return std::nullopt;
}

// Asks until the answer is a theme or plugin that exists, or one that can't be
// checked. The slug is empty if the answer is blank. Returns nothing if input
// ends.
std::optional<WordPressAddon> PromptAddon(WordPressAddon::Kind kind,
                                          std::string_view question) {
  while (const std::optional<std::string> answer = console::Prompt(question)) {
    if (answer->empty()) return WordPressAddon{kind, "", ""};
    std::optional<WordPressAddon> addon = ParseWordPressAddon(kind, *answer);
    if (!addon) {
      std::println(
          "  Enter the name at the end of its wordpress.org address, then a "
          "version if you like.");
      continue;
    }
    if (addon->version == kLatest) {
      addon->version = LatestVersion(*addon);
      // Not every plugin has a download for its latest version number.
      if (CheckAddon(*addon) == VersionStatus::kMissing) {
        addon->version = kLatest;
      }
    }
    switch (CheckAddon(*addon)) {
      case VersionStatus::kExists:
        std::println("  Using {} {}", addon->slug, addon->version);
        return addon;
      case VersionStatus::kMissing:
        std::println("  Couldn't find {} on wordpress.org. Try another.",
                     *answer);
        break;
      case VersionStatus::kUnknown:
        std::println("  Couldn't check that {} exists. Using it anyway.",
                     *answer);
        return addon;
    }
  }
  return std::nullopt;
}

// Asks for WordPress's extra settings. Returns nothing if input ends.
std::optional<WordPressOptions> PromptWordPressOptions() {
  WordPressOptions options{.content_folder = true};
  std::optional<WordPressAddon> theme = PromptAddon(
      WordPressAddon::Kind::kTheme,
      "  Theme, such as twentytwelve 4.3 (Leave blank for default): ");
  if (!theme) return std::nullopt;
  if (!theme->slug.empty()) options.theme = *std::move(theme);

  std::println("    Plugins, one at a time, such as contact-form-7 5.3.1");
  while (true) {
    std::optional<WordPressAddon> plugin = PromptAddon(
        WordPressAddon::Kind::kPlugin, "  Plugin (Leave blank to finish): ");
    if (!plugin) return std::nullopt;
    if (plugin->slug.empty()) break;
    options.plugins.push_back(*std::move(plugin));
  }

  const std::optional<bool> debug =
      console::PromptYesNo("  Debug mode, showing PHP errors on the page?");
  if (!debug) return std::nullopt;
  options.debug = *debug;
  return options;
}

// Asks for each layer in turn. Returns nothing if the user goes back.
std::optional<Stack> ChooseManualStack() {
  console::ShowScreen("Manual setup");
  Stack stack;
  bool configure_apache = false;
  for (const Layer layer : kAllLayers) {
    const std::vector<const Software*> options = Compatible(layer, stack);
    std::println("  {}", LayerName(layer));
    for (std::size_t i = 0; i < options.size(); ++i) {
      std::println("    {}. {}", i + 1, options[i]->name);
    }
    std::println("    0. Back to main menu");

    const int choice =
        console::PromptNumber("Choose: ", 0, static_cast<int>(options.size()))
            .value_or(0);
    if (choice == 0) return std::nullopt;
    const Software& software = *options[choice - 1];
    std::optional<std::string> version = "";
    if (software.HasVersion()) version = PromptVersion(software);
    if (!version) return std::nullopt;
    stack.choices.emplace_back(&software, *version);
    if (software.id == Id::kApache) {
      const std::optional<bool> configure =
          console::PromptYesNo("Configure Apache?");
      if (!configure) return std::nullopt;
      configure_apache = *configure;
      if (configure_apache) {
        std::optional<ApacheOptions> apache = PromptApacheOptions();
        if (!apache) return std::nullopt;
        stack.apache = *std::move(apache);
      }
    }
    if (software.id == Id::kPhp && configure_apache) {
      const std::optional<bool> listing =
          console::PromptYesNo("Apache directory listing?");
      if (!listing) return std::nullopt;
      stack.apache.directory_listing = *listing;
    }
    if (software.id == Id::kPhp) {
      const std::optional<bool> configure =
          console::PromptYesNo("Configure PHP?");
      if (!configure) return std::nullopt;
      if (*configure) {
        std::optional<PhpOptions> php = PromptPhpOptions();
        if (!php) return std::nullopt;
        stack.php = *std::move(php);
      }
    }
    if (software.id == Id::kWordPress) {
      const std::optional<bool> configure =
          console::PromptYesNo("Configure WordPress?");
      if (!configure) return std::nullopt;
      if (*configure) {
        std::optional<WordPressOptions> wordpress = PromptWordPressOptions();
        if (!wordpress) return std::nullopt;
        stack.wordpress = *std::move(wordpress);
      }
    }
    std::println("");
  }
  return stack;
}

// Shows the main menu until the user quits or installs a stack. Returns false
// if something went wrong.
bool Run() {
  while (true) {
    console::ShowScreen("Main menu");
    std::println("  1. Quick\n  2. Manual\n  0. Quit\n");
    const int choice = console::PromptNumber("Choose: ", 0, 2).value_or(0);
    if (choice == 0) return true;

    if (!DockerIsRunning()) {
      std::println(
          "\n  QES needs Docker. Install or start Docker Desktop, then try "
          "again.\n");
      console::WaitForEnter("Press Enter to go back.");
      continue;
    }
    const std::optional<Stack> stack =
        choice == 1 ? ChooseQuickStack() : ChooseManualStack();
    if (stack) return InstallStack(*stack);
  }
}

}  // namespace
}  // namespace qes

int main() {
  qes::console::Init();
  return qes::Run() ? 0 : 1;
}
