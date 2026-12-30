// SPDX-License-Identifier: Apache-2.0

#include "project_files.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

#include "catalog.h"

namespace fs = std::filesystem;

namespace qes {
namespace {

// ---- Web server: PHP is reached over FastCGI, everything else over HTTP ----

constexpr std::string_view kNginxPhp = R"(server {
    listen 80;
    root /var/www/html;
    index index.php;

    location / {
        try_files $uri $uri/ /index.php?$args;
    }
    location ~ \.php$ {
        try_files $uri =404;
        include fastcgi_params;
        fastcgi_param SCRIPT_FILENAME $document_root$fastcgi_script_name;
        fastcgi_pass app:9000;
    }
}
)";

constexpr std::string_view kNginxHttp = R"(server {
    listen 80;

    location / {
        proxy_pass http://app:8000;
        proxy_set_header Host $http_host;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
    }
}
)";

constexpr std::string_view kApachePhp =
    R"(LoadModule proxy_module modules/mod_proxy.so
LoadModule proxy_fcgi_module modules/mod_proxy_fcgi.so
LoadModule rewrite_module modules/mod_rewrite.so
ServerName localhost

DocumentRoot /var/www/html
DirectoryIndex index.php
<Directory /var/www/html>
    AllowOverride All
    Require all granted
</Directory>
<FilesMatch "\.php$">
    <If "-f %{REQUEST_FILENAME}">
        SetHandler "proxy:fcgi://app:9000"
    </If>
</FilesMatch>
)";

constexpr std::string_view kApacheHttp =
    R"(LoadModule proxy_module modules/mod_proxy.so
LoadModule proxy_http_module modules/mod_proxy_http.so
ServerName localhost

ProxyPreserveHost On
ProxyPass / http://app:8000/
ProxyPassReverse / http://app:8000/
)";

// ---- Apps ----

constexpr std::string_view kWordPressConfig = R"(<?php
define('DB_NAME', 'qes');
define('DB_USER', 'qes');
define('DB_PASSWORD', getenv('QES_SECRET'));
define('DB_HOST', 'db');
define('DB_CHARSET', 'utf8mb4');
define('DB_COLLATE', '');

foreach (['AUTH_KEY', 'SECURE_AUTH_KEY', 'LOGGED_IN_KEY', 'NONCE_KEY',
          'AUTH_SALT', 'SECURE_AUTH_SALT', 'LOGGED_IN_SALT', 'NONCE_SALT'] as $key) {
    define($key, hash('sha256', $key . getenv('QES_SECRET')));
}

// Stay on the chosen version instead of updating in the background.
define('AUTOMATIC_UPDATER_DISABLED', true);

$table_prefix = 'wp_';

if (!defined('ABSPATH')) {
    define('ABSPATH', __DIR__ . '/');
}
require_once ABSPATH . 'wp-settings.php';
)";

constexpr std::string_view kNextLayout =
    R"(export default function RootLayout({ children }) {
  return (
    <html lang="en">
      <body>{children}</body>
    </html>
  );
}
)";

constexpr std::string_view kNextPage = R"(export default function Page() {
  return <h1>Next.js is running</h1>;
}
)";

constexpr std::string_view kDjangoSettings = R"(import os

from .settings import *

SECRET_KEY = os.environ["QES_SECRET"]
ALLOWED_HOSTS = ["localhost", "127.0.0.1"]

if os.environ.get("DB_HOST"):
    DATABASES = {
        "default": {
            "ENGINE": "django.db.backends.postgresql",
            "HOST": os.environ["DB_HOST"],
            "NAME": "qes",
            "USER": "qes",
            "PASSWORD": os.environ["QES_SECRET"],
        }
    }
)";

constexpr std::string_view kFlaskApp = R"py(import os
import sqlite3

from flask import Flask

app = Flask(__name__)
app.secret_key = os.environ["QES_SECRET"]


def database_version():
    if os.environ.get("DB_HOST"):
        import psycopg

        with psycopg.connect(
            host=os.environ["DB_HOST"], dbname="qes", user="qes", password=os.environ["QES_SECRET"]
        ) as db:
            return db.execute("select version()").fetchone()[0]
    return "SQLite " + sqlite3.sqlite_version


@app.get("/")
def index():
    return f"<h1>Flask is running</h1><p>Database: {database_version()}</p>"
)py";

// ---- Dockerfiles and compose.yaml: templates for std::format ----

// Arguments: PHP image, steps before the extensions, extra extensions, name of
// the WordPress archive, steps for themes and plugins, steps for php.ini.
constexpr char kWordPressDockerfile[] = R"(FROM {}
{}RUN docker-php-ext-install mysqli{}
RUN curl -fsSL https://wordpress.org/{}.tar.gz -o /tmp/wordpress.tar.gz \
    && tar -xzf /tmp/wordpress.tar.gz --strip-components=1 -C /var/www/html \
    && rm /tmp/wordpress.tar.gz
{}COPY wp-config.php /var/www/html/
RUN chown -R www-data:www-data /var/www/html
{})";

// Removes any copy that came with WordPress, so that no files of another
// version are left. PHP unpacks it, as the image has no unzip. Arguments:
// folder to install into, slug, address of the zip file.
constexpr char kWordPressAddonStep[] = R"(RUN rm -rf {0}/{1} \
    && curl -fsSL {2} -o /tmp/addon.zip \
    && php -r '(new PharData("/tmp/addon.zip"))->extractTo("{0}");' \
    && rm /tmp/addon.zip
)";

// Arguments: Node.js image, Next.js package, extra packages.
constexpr char kNextDockerfile[] = R"(FROM {}
WORKDIR /app
ENV NEXT_TELEMETRY_DISABLED=1
COPY package.json ./
RUN npm install --no-audit --no-fund {}{}
COPY app ./app
RUN npx next build
CMD ["npx", "next", "start", "-H", "0.0.0.0", "-p", "8000"]
)";

// Arguments: Python image, Django package, extra packages.
constexpr char kDjangoDockerfile[] = R"(FROM {}
WORKDIR /app
RUN pip install --no-cache-dir "{}" gunicorn{}
RUN django-admin startproject qes_site .
COPY qes_settings.py qes_site/
ENV DJANGO_SETTINGS_MODULE=qes_site.qes_settings
CMD ["sh", "-c", "python manage.py migrate --noinput && exec gunicorn -b 0.0.0.0:8000 qes_site.wsgi"]
)";

// Arguments: Python image, Flask package, extra packages.
constexpr char kFlaskDockerfile[] = R"(FROM {}
WORKDIR /app
RUN pip install --no-cache-dir "{}" gunicorn{}
COPY app.py ./
CMD ["gunicorn", "-b", "0.0.0.0:8000", "app:app"]
)";

// Only reachable from this computer. These stacks may be vulnerable on purpose.
// Arguments: project name, web server image, config file volume.
constexpr char kComposeWeb[] = R"(name: {}

services:
  web:
    image: {}
    ports:
      - "127.0.0.1:${{QES_PORT}}:80"
    volumes:
      - {}
)";

constexpr std::string_view kComposeMySql = R"(    environment:
      MYSQL_DATABASE: qes
      MYSQL_USER: qes
      MYSQL_PASSWORD: ${QES_SECRET}
      MYSQL_RANDOM_ROOT_PASSWORD: "yes"
    healthcheck:
      test: ["CMD-SHELL", "mysqladmin ping -h 127.0.0.1 -u qes -p$$MYSQL_PASSWORD"]
      interval: 3s
      retries: 40
)";

constexpr std::string_view kComposePostgres = R"(    environment:
      POSTGRES_DB: qes
      POSTGRES_USER: qes
      POSTGRES_PASSWORD: ${QES_SECRET}
    healthcheck:
      test: ["CMD-SHELL", "pg_isready -h 127.0.0.1 -U qes"]
      interval: 3s
      retries: 40
)";

// ---- Helpers ----

// Writes `text` to a file, creating its folder if needed. Returns whether it
// succeeded.
bool WriteFile(const fs::path& path, std::string_view text) {
  std::error_code error;
  fs::create_directories(path.parent_path(), error);
  if (error) return false;
  // Binary keeps \n line endings, as these files are used on Linux.
  std::ofstream file(path, std::ios::binary);
  file << text;
  file.close();
  return file.good();
}

// Returns `words` random 32-bit numbers as hex digits.
std::string RandomHex(int words) {
  std::random_device source;
  std::string text;
  for (int i = 0; i < words; ++i) text += std::format("{:08x}", source());
  return text;
}

// Returns a package at the chosen version, e.g. Package("next", "@", "16.0.6")
// is "next@16.0.6".
std::string Package(std::string_view name, std::string_view separator,
                    std::string_view version) {
  if (version == kLatest) return std::string(name);
  return std::format("{}{}{}", name, separator, version);
}

// Returns the Dockerfile step that installs a theme or plugin.
std::string AddonStep(const WordPressAddon& addon) {
  return std::format(kWordPressAddonStep,
                     addon.kind == WordPressAddon::Kind::kTheme
                         ? "/var/www/html/wp-content/themes"
                         : "/var/www/html/wp-content/plugins",
                     addon.slug, DownloadUrl(addon));
}

// Returns the text of wp-config.php.
std::string WordPressConfig(const WordPressOptions& options) {
  std::string extra;
  if (options.theme) {
    extra +=
        std::format("define('WP_DEFAULT_THEME', '{}');\n", options.theme->slug);
  }
  if (options.debug) extra += "define('WP_DEBUG', true);\n";

  std::string text(kWordPressConfig);
  if (!extra.empty()) text.insert(text.find("\n$table_prefix"), "\n" + extra);
  return text;
}

// Returns the Dockerfile for WordPress. `archive` is the name of its download.
std::string WordPressDockerfile(const Stack& stack, std::string_view archive) {
  std::string packages;
  std::string configure;
  std::string names;
  for (const PhpExtension* extension : stack.php.extensions) {
    if (!extension->packages.empty()) {
      packages += std::format(" {}", extension->packages);
    }
    if (!extension->configure.empty()) {
      configure += std::format("RUN docker-php-ext-configure {} {}\n",
                               extension->name, extension->configure);
    }
    names += std::format(" {}", extension->name);
  }
  if (!packages.empty()) {
    packages = std::format(
        "RUN apt-get update \\\n"
        "    && apt-get install -y --no-install-recommends{}\n",
        packages);
  }
  std::string addons;
  if (stack.wordpress.theme) addons += AddonStep(*stack.wordpress.theme);
  for (const WordPressAddon& plugin : stack.wordpress.plugins) {
    addons += AddonStep(plugin);
  }
  if (stack.wordpress.content_folder) {
    addons += "COPY wp-content/ /var/www/html/wp-content/\n";
  }
  // Last, so that changing a setting doesn't rebuild everything.
  const std::string_view settings =
      stack.php.settings.empty()
          ? ""
          : "COPY php.ini /usr/local/etc/php/conf.d/qes.ini\n";
  return std::format(kWordPressDockerfile,
                     ImageReference(stack.At(Layer::kLanguage)),
                     packages + configure, names, archive, addons, settings);
}

// Returns the text of php.ini.
std::string PhpIni(const PhpOptions& options) {
  std::string text;
  for (const PhpSetting& setting : options.settings) {
    text += std::format("{}={}\n", setting.name, setting.value);
  }
  return text;
}

// Writes the framework's Dockerfile and starter app into the folder `app`.
// Returns whether it succeeded.
bool WriteApp(const Stack& stack, const fs::path& app) {
  const std::string base = ImageReference(stack.At(Layer::kLanguage));
  const Choice& framework = stack.At(Layer::kFramework);
  const std::string& version = framework.version;
  const bool postgres = stack.Has(Id::kPostgres);
  const std::string_view python_extras = postgres ? " \"psycopg[binary]\"" : "";

  switch (framework.software->id) {
    case Id::kWordPress: {
      const std::string archive =
          version == kLatest ? "latest" : std::format("wordpress-{}", version);
      std::error_code error;
      if (stack.wordpress.content_folder) {
        // Empty, for the user to fill.
        fs::create_directories(app / "wp-content" / "themes", error);
        if (!error) fs::create_directory(app / "wp-content" / "plugins", error);
      }
      return !error &&
             WriteFile(app / "wp-config.php",
                       WordPressConfig(stack.wordpress)) &&
             (stack.php.settings.empty() ||
              WriteFile(app / "php.ini", PhpIni(stack.php))) &&
             WriteFile(app / "Dockerfile", WordPressDockerfile(stack, archive));
    }
    case Id::kNextjs:
      return WriteFile(app / "package.json",
                       "{ \"name\": \"qes-app\", \"private\": true }\n") &&
             WriteFile(app / "app" / "layout.js", kNextLayout) &&
             WriteFile(app / "app" / "page.js", kNextPage) &&
             WriteFile(app / "Dockerfile",
                       std::format(kNextDockerfile, base,
                                   Package("next", "@", version),
                                   postgres ? " pg" : ""));
    case Id::kDjango:
      return WriteFile(app / "qes_settings.py", kDjangoSettings) &&
             WriteFile(
                 app / "Dockerfile",
                 std::format(kDjangoDockerfile, base,
                             Package("django", "==", version), python_extras));
    case Id::kFlask:
      return WriteFile(app / "app.py", kFlaskApp) &&
             WriteFile(
                 app / "Dockerfile",
                 std::format(kFlaskDockerfile, base,
                             Package("flask", "==", version), python_extras));
    default:
      // Every framework in the catalog needs a case above.
      std::abort();
  }
}

// Returns the text of apache.conf.
std::string ApacheConfig(const Stack& stack) {
  const bool php = stack.Has(Id::kPhp);
  const ApacheOptions& options = stack.apache;

  std::string text(php ? kApachePhp : kApacheHttp);
  if (options.http2) {
    text +=
        "\nLoadModule http2_module modules/mod_http2.so\n"
        "Protocols h2c http/1.1\n";
  }
  if (!options.modules.empty()) text += '\n';
  for (const std::string_view name : options.modules) {
    text += std::format("LoadModule {0}_module modules/mod_{0}.so\n", name);
  }
  if (options.directory_listing && php) {
    text += "\n<Directory /var/www/html>\n    Options +Indexes\n</Directory>\n";
  }
  return text;
}

// Returns the text of compose.yaml.
std::string ComposeFile(const Stack& stack, std::string_view project) {
  const bool apache = stack.Has(Id::kApache);
  const bool php = stack.Has(Id::kPhp);
  const bool mysql = stack.Has(Id::kMySql);
  const bool postgres = stack.Has(Id::kPostgres);

  std::string text = std::format(
      kComposeWeb, project, ImageReference(stack.At(Layer::kWebServer)),
      apache ? "./web/apache.conf:/usr/local/apache2/conf/extra/qes.conf:ro"
             : "./web/nginx.conf:/etc/nginx/conf.d/default.conf:ro");
  if (php) text += "      - site:/var/www/html\n";
  if (apache) {
    text +=
        "    command: [\"httpd-foreground\", \"-c\", "
        "\"Include conf/extra/qes.conf\"]\n";
  }
  text += "    depends_on:\n      - app\n";

  text +=
      "\n  app:\n    build: ./app\n    environment:\n"
      "      QES_SECRET: ${QES_SECRET}\n";
  if (mysql || postgres) {
    text += "      DB_HOST: db\n";
    if (php) text += "    volumes:\n      - site:/var/www/html\n";
    text += "    depends_on:\n      db:\n        condition: service_healthy\n";
    text += std::format("\n  db:\n    image: {}\n",
                        ImageReference(stack.At(Layer::kDatabase)));
  }
  if (mysql) text += kComposeMySql;
  if (postgres) text += kComposePostgres;
  if (php) text += "\nvolumes:\n  site:\n";
  return text;
}

// Like std::isalnum, but false for anything outside ASCII.
bool IsAsciiAlnum(char c) {
  const auto byte = static_cast<unsigned char>(c);
  return byte < 128 && std::isalnum(byte);
}

std::string ToLower(std::string text) {
  for (char& c : text) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return text;
}

}  // namespace

bool IsValidFolderName(std::string_view name) {
  if (name.empty() || name.size() > 50 || !IsAsciiAlnum(name.front())) {
    return false;
  }
  if (!std::ranges::all_of(name, [](char c) {
        return IsAsciiAlnum(c) || c == '-' || c == '_';
      })) {
    return false;
  }

  // Windows reserves these names for devices.
  constexpr std::array<std::string_view, 4> kDevices{"con", "prn", "aux",
                                                     "nul"};
  const std::string lower = ToLower(std::string(name));
  const bool numbered_device =
      lower.size() == 4 &&
      (lower.starts_with("com") || lower.starts_with("lpt")) &&
      std::isdigit(static_cast<unsigned char>(lower[3]));
  return !numbered_device && !std::ranges::contains(kDevices, lower);
}

std::string ProjectName(const fs::path& folder) {
  return "qes-" + ToLower(folder.filename().string());
}

std::error_code WriteProject(const Stack& stack, const fs::path& folder) {
  // Never write into a folder that was already there.
  std::error_code error;
  if (!fs::create_directory(folder, error)) {
    return error ? error : std::make_error_code(std::errc::file_exists);
  }

  const bool php = stack.Has(Id::kPhp);
  const bool written =
      (stack.Has(Id::kApache)
           ? WriteFile(folder / "web" / "apache.conf", ApacheConfig(stack))
           : WriteFile(folder / "web" / "nginx.conf",
                       php ? kNginxPhp : kNginxHttp)) &&
      WriteApp(stack, folder / "app") &&
      WriteFile(folder / ".env",
                std::format("QES_PORT=8080\nQES_SECRET={}\n", RandomHex(6))) &&
      WriteFile(folder / "compose.yaml",
                ComposeFile(stack, ProjectName(folder)));
  return written ? std::error_code()
                 : std::make_error_code(std::errc::io_error);
}

}  // namespace qes
