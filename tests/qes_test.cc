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
}

// Runs the tests and returns whether they all passed.
bool RunTests(bool online) {
  if (online) {
    TestOnline();
  } else {
    TestVersions();
    TestFolderNames();
    TestCompatibility();
    TestImageReferences();
    TestQuickStacks();

    std::error_code error;
    const fs::path temp =
        fs::temp_directory_path(error) /
        std::format("qes-tests-{:08x}", std::random_device()());
    if (!error) fs::create_directory(temp, error);
    Check(!error, "a temporary folder should be created");
    if (!error) TestProjectFiles(temp);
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
