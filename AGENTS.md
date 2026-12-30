# AGENTS.md

Guidance for AI coding agents working in this repository. It summarizes the project, architecture, build/release workflow, conventions, and constraints. Keep this file in sync when adding a subsystem or changing the build.

## Project overview

**CampusNetLogin** (display name: 校园网络助手) is a Qt 6.8+ / C++20 client for the Srun-based campus network authentication portal. It ships:

- `CampusNetLoginCore` (static library): `Qt6::Core` + `Qt6::Network` only — protocol client, crypto, config, single-instance lock, and shared auto-login state machine.
- `CampusNetLogin` (Qt Widgets GUI): desktop application with online-session details, tray minimization, auto-start, auto-login, version check, portable mode, and external custom themes.
- `campusnetlogin-cli` (headless CLI & daemon on Linux/Unix): `QCoreApplication`-based CLI and foreground daemon (`daemon`, `login`, `logout`, `status`, `check`) with redacted logging, JSON output, Unix signal handling, and optional `Qt6::DBus` desktop notifications (zero `Qt6::Gui`, `Qt6::Widgets`, `Qt6::Svg`, X11, Wayland, or OpenGL dependencies).

Target platforms:
- Primary desktop release target: Windows 10/11 x64, MinGW toolchain (CI: Qt 6.8.3 + `tools_mingw1310`, GCC 13.1)
- Linux: full headless CLI/daemon (`systemd` user & system units, Arch split packaging) + desktop GUI
- macOS Apple Silicon: manual DMG/ZIP packaging workflow and native login items
- Android: maintained separately in `CampusNetLoginAndroid`

License: MIT (project), Qt under LGPLv3 (dynamically linked; license texts are shipped in release builds).

## Build and test

CMake options:
- `BUILD_GUI` (default `ON`): build `CampusNetLogin` desktop GUI
- `BUILD_HEADLESS` (default `ON` on Linux/Unix, `OFF` on Windows): build `campusnetlogin-cli`
- `BUILD_TESTS` (default `OFF`): build `Qt6::Test` unit/black-box suites into `${CMAKE_BINARY_DIR}/tests` (never `${CMAKE_BINARY_DIR}/bin`, keeping Windows `release.yml` and `installer.iss` packaging clean)

Linux full build + tests:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_GUI=ON \
  -DBUILD_HEADLESS=ON \
  -DBUILD_TESTS=ON \
  -DAPP_VERSION=2.0.0
cmake --build build -j
ctest --test-dir build --output-on-failure
```

GUI-only build (matching Windows release defaults):

```bash
cmake -S . -B build-gui -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_GUI=ON \
  -DBUILD_HEADLESS=OFF \
  -DBUILD_TESTS=OFF
cmake --build build-gui -j
```

Arch Linux split package build (`campusnetlogin-cli` + `campusnetlogin`):

```bash
cd packaging/arch
makepkg -sf
```

Notes:

- If Qt is not in `PATH`, pass `-DCMAKE_PREFIX_PATH=<Qt>/6.x/mingw_64`.
- `APP_VERSION` may contain a suffix such as `1.0.0-rc.1`; CMake extracts a numeric version for `project()` and passes the full string into `AppInfo.h`.
- `windeployqt` runs as a POST_BUILD step on Windows to copy the Qt runtime and plugins into `build/bin`.
- Do not commit anything under `build/`, `cmake-build-*/`, `dist/`, `portable/`, `local/`, `*.pkg.tar.*`, `packaging/arch/src/`, or `packaging/arch/pkg/`; see `.gitignore`.

## Repository layout

```
src/
  main.cpp                  GUI QApplication bootstrap, single-instance lock, object wiring
  core/
    AutoLoginController.{h,cpp}  Pure-QObject auto-login state machine (GUI circuit breaker & daemon backoff)
  net/
    SrunClient.{h,cpp}      Async portal client: challenge/auth/logout/query/polling/state
    SrunCrypto.{h,cpp}      HMAC-MD5, Srun-variant XXTEA, custom Base64, SHA1 checksum
    SrunHttpUtils.{h,cpp}   JSON/JSONP parsing, headers, query encoding, log redaction
  config/
    Config.{h,cpp}          JSON config load/save (atomic), explicit path load, portable mode, env overrides
  cli/
    main.cpp                campusnetlogin-cli entry point
    CliApp.{h,cpp}          Subcommand/option parsing, exit codes, JSON & daily redacted file logging
    DesktopNotifier.{h,cpp} Non-blocking FreeDesktop D-Bus notification wrapper (replaces_id coalescing)
    UnixSignalHandler.{h,cpp}  Async-signal-safe socketpair + QSocketNotifier for SIGTERM/SIGINT/SIGHUP
  ui/
    MainWindow.{h,cpp}      Main window, AutoLoginController wiring, tray integration points
    MainWindowUi.cpp        Widget construction (form, tabs, panels, About page)
    MainWindowConfig.cpp    Config persistence, window geometry, log-expand state
    MainWindowAuth.cpp      Login/logout UI slots, AutoLoginController signal handlers, network events
    MainWindowInfo.cpp      Online-info panel formatting
    MainWindowLog.cpp       In-memory/file logging
    MainWindowVersion.cpp   GitHub release version check
    MainWindowTheme.cpp     Theme scan/apply (user AppData + system /usr/share themes), QSS, icon tint, DWM
    TrayController.{h,cpp}  QSystemTrayIcon menu, notifications, blink state
    ThemeUtils.h            Dark/light color-scheme helper
  platform/
    AutoStart.{h,cpp}       Windows Run key / StartupApproved and XDG autostart
    MacAutoStart.mm         SMAppService login item and legacy LaunchAgent migration
    MacActivationPolicy.{h,mm}  AppKit Dock visibility for macOS menu-bar mode
  util/
    SingleInstance.{h,cpp}  QLocalServer-based single-instance guard
  AppInfo.h.in              Configured into <build>/generated/AppInfo.h
tests/
  CMakeLists.txt            Qt6::Test targets (output to ${CMAKE_BINARY_DIR}/tests)
  test_srun_crypto.cpp      SrunCrypto unit tests
  test_srun_http_utils.cpp  JSON/JSONP parsing and redactSecrets tests
  test_config.cpp           Config path resolution, explicit path, BOM, .bak, env override tests
  test_auto_login_controller.cpp  GUI circuit breaker and daemon exponential backoff tests
  test_cli_and_client.cpp   Mock QTcpServer tests for SrunClient & black-box campusnetlogin-cli tests
cmake/
  GetGitVersion.cmake       Git hash/branch -> generated/git_version.cmake
  GenerateAppInfo.cmake     Generates AppInfo.h from AppInfo.h.in + git info
  Version.rc.in             Windows VERSIONINFO template (configured at build time)
resources/
  resources.qrc             Icons registered under the `:/` prefix
  icons/{dark,light,...}    UI/tray/app icons
  windows/app.rc            Icon resource (VERSIONINFO is generated by CMake)
packaging/
  arch/
    PKGBUILD                Arch split package (`campusnetlogin-cli` + `campusnetlogin`) via CMake components
    campusnetlogin.desktop  Desktop entry for GUI package
  systemd/
    user/campusnetlogin-cli.service    User-level systemd daemon unit
    system/campusnetlogin-cli.service  Hardened system-level daemon unit (`/etc/campusnetlogin/config.json`)
    sysusers.d/campusnetlogin.conf     System user `campusnetlogin`
    tmpfiles.d/campusnetlogin.conf     `/etc/campusnetlogin` directory (`0750 root campusnetlogin`)
  macos/package.sh          Build and package the Apple Silicon app with Qt
  installer.iss             Inno Setup installer (x64, per-user, uninstall cleanup)
  ChineseSimplified.isl     Inno Setup translation
  LICENSES/                 MIT/Qt/GCC notices shipped with the app
.github/workflows/
  macos-package.yml         Manual Apple Silicon test package
  build-test.yml            PR build check
  release.yml               Tag/manual release: validate version, build, package, publish
doc/
  themes.md                 Theme authoring guide (layout, manifest, QSS conventions)
themes/
  blue/ sakura/ cyber/ matrix/  Shipped sample themes (external files, light/dark variants)
```

## Architecture and data flow

### Startup & Targets

- `CampusNetLoginCore` links strictly against `Qt6::Core` and `Qt6::Network`. Keep UI, Widgets, DBus, and platform-specific headers out of `Core`.
- GUI (`main.cpp`): creates `QApplication`, sets `Hz6826` / `CampusNetLogin`, acquires the `Hz6826-CampusNetLogin` `SingleInstance` lock, constructs `SrunClient -> MainWindow -> TrayController`, starts polling, and shows the window.
- Headless CLI/Daemon (`src/cli/main.cpp` + `CliApp`): creates `QCoreApplication` with the same `OrganizationName("Hz6826")` and `ApplicationName("CampusNetLogin")`, parses arguments and loads config synchronously before `exec()`, then dispatches async work via `QTimer::singleShot(0, ...)` inside the event loop. All network work is asynchronous; there are no worker threads.

### SrunClient (network/protocol)

`SrunClient` is a signal-driven state machine around a single `QNetworkAccessManager` (system proxy disabled, transfers time out after 12 s):

- `login(username, password, acId, domain)`:
  1. First `get_challenge` without IP to learn the server-side client IP.
  2. Second `get_challenge` with that IP to retrieve `token`.
  3. `srun_portal` login request with `hmacMd5(password, token)`, XXTEA-encrypted `info` (`{SRBX1}...`), and SHA1 `chksum`.
  4. Poll `rad_user_info` (3 attempts, 1 s apart) to confirm the session is online.
- `logout(...)`: sends `action=logout` and the domain-qualified username, then polls until `not_online_error`.
- `queryOnline(silent)` / `checkInternet()` / periodic polling of `rad_user_info`.
- Login/logout have an overall watchdog (60 s / 30 s); `cancel()` and `reset()` abort in-flight operation replies and timers.
- Periodic polling is single-flight; network errors, parse failures, and unexpected server responses count toward 3 consecutive failures before marking offline, while an explicit `not_online_error` marks offline immediately.
- `setEchoToDebug(bool)` (default `true` for GUI, set to `false` by `CliApp`) controls whether `SrunClient::log()` echoes to `qDebug()`.
- Base portal URL defaults to `http://10.6.21.2` (user override wins over captive-portal detection; detected redirect origins are adopted only when no override is set).
- `SrunCrypto` mirrors the portal's JavaScript implementation (including the Srun-specific XXTEA MX expression); do not alter it without a captured test vector.

### AutoLoginController (shared state machine)

`AutoLoginController` (`src/core/AutoLoginController.{h,cpp}`) owns `OnlineState { Unknown, Offline, Online, Busy }`, credential caching, post-login `checkInternet()` verification (3 s timer), and auto-login retry policy:

- `Policy::GuiCircuitBreaker` (used by `MainWindow`): pauses auto-login after 3 consecutive failures or immediately on `E2901`; manual `autoLogin` toggle resets the counter and retries.
- `Policy::DaemonBackoff` (used by `campusnetlogin-cli daemon`):
  - Normal network/portal failures use exponential backoff (`30s -> 60s -> 120s -> 300s` cap) and notify only on the first failure (`shouldNotify == true` once per outage).
  - Online transition (`loginSucceeded` or `onlineStatusRefreshed(true, ...)`) resets backoff counters immediately.
  - `E2901` credential error immediately pauses auto-login (`m_e2901Paused = true`), emits a critical notification trigger, and remains paused across external `onlineStatusRefreshed(true, ...)` polls until `SIGHUP` (`resetCircuitBreaker()`), explicit `loginSucceeded`, or daemon restart.

### Headless CLI, Signals, and D-Bus Notifications

- **Subcommands**: `daemon`, `login`, `logout`, `status`, `check`.
- **Options**:
  - `-c, --config <path>`: explicit config path (`--config` > `CAMPUSNET_CONFIG` > portable/XDG default).
  - `--force-auto-login`: override `auto.autoLogin = false` in `daemon` mode.
  - `--log-file [path]`: pre-scanned before `QCommandLineParser` (so `--log-file daemon` does not swallow the subcommand); writes daily rotated redacted logs (`campus-netlogin-cli-YYYYMMDD.log`).
  - `--json`: valid on `status`, `check`, `login`, `logout`; routes human/diagnostic logs to `stderr` so `stdout` emits strictly valid JSON.
  - `--no-notify`: disable D-Bus desktop notifications.
  - **No `--password` / `-p` flag**: CLI password flags are strictly forbidden.
- **Exit codes**:
  - `0`: success (`daemon` graceful stop, `login`/`logout` succeeded, `status` online, `check` internet reachable)
  - `1`: CLI usage error, explicit config error, missing credentials, or `daemon` single-instance conflict
  - `2`: offline / captive portal detected (`status` `not_online_error`, `check` portal/unreachable)
  - `3`: network error, timeout, portal rejection, or JSON parse failure
  - `4`: credential error (`E2901`) during `login`
- **Single-instance policy**: `daemon` acquires `Hz6826-CampusNetLogin-daemon` so it coexists with GUI `Hz6826-CampusNetLogin`; one-shot subcommands (`login`, `logout`, `status`, `check`) do not lock.
- **Unix signals** (`UnixSignalHandler`): POSIX `sigaction` writing to a `socketpair` monitored by `QSocketNotifier`. `SIGTERM`/`SIGINT` trigger graceful shutdown; `SIGHUP` in `daemon` reloads config (`backupOnCorrupt = false`), reapplies `CAMPUSNET_*` env overrides, retains previous active config if reload fails, and resets `AutoLoginController` on success.
- **D-Bus notifications** (`DesktopNotifier`): uses non-blocking `QDBusInterface::asyncCall` on `org.freedesktop.Notifications.Notify`, reusing `replaces_id` to coalesce notifications. Silently degrades to log-only if no session bus or notification daemon is present; one-shot commands flush pending D-Bus calls with a bounded wait before exiting.

### MainWindow & Themes (UI)

- `MainWindow` is split across `MainWindow*.cpp` (`Ui`, `Config`, `Auth`, `Info`, `Log`, `Version`, `Theme`). Keep new UI declarations in `MainWindow.h` and implementations in the matching concern file.
- `MainWindowTheme.cpp` discovers external themes in user AppData (`<appDataDir>/themes`) and system data directories (`/usr/share/Hz6826/CampusNetLogin/themes` on Linux), resolves `styles-<scheme>.qss` / `styles.qss`, tints icons, and applies Windows 11 DWM title-bar/border colors.
- `TrayController` manages the tray icon, menu, busy blink state, and desktop notifications. On macOS, close-to-menu-bar switches AppKit activation policy to accessory mode.

### Configuration and logs

`Config` (`src/config/Config.{h,cpp}`) is a JSON object with groups `auth`, `auto`, `ui`, `debug`:

- `auth`: `username`, `password` (plaintext), `acId`, `domain`, `baseUrlOverride`
- `auto`: `autoStart`, `autoLogin`, `pollTimerIntervalMs` (clamped `[10000, 600000]`)
- `ui`: `logExpanded`, `filterHttpLog`, `currentTab`, `closeAction`, `windowGeometry`, `expandedWindowHeight`, `themeId`
- `debug`: `logSensitive` (hidden; disables log redaction when `true`)

Path resolution & overrides:
- `Config::resolveFilePath(explicitPath)`: `--config` > `CAMPUSNET_CONFIG` > portable (`<exe dir>/config.json` or `portable.flag`) > `QStandardPaths::AppDataLocation` (`~/.local/share/Hz6826/CampusNetLogin/config.json` on Linux, `%APPDATA%\Hz6826\CampusNetLogin\config.json` on Windows, `~/Library/Application Support/Hz6826/CampusNetLogin/config.json` on macOS).
- `Config::loadFromPath(..., backupOnCorrupt)`: explicit paths fail with an error if missing/unreadable/malformed and NEVER create `.bak` backups; `campusnetlogin-cli` always passes `backupOnCorrupt = false`.
- `Config::applyEnvOverrides()`: applies `CAMPUSNET_USERNAME`, `CAMPUSNET_PASSWORD`, `CAMPUSNET_DOMAIN`, `CAMPUSNET_AC_ID`, `CAMPUSNET_BASE_URL` in memory only; `campusnetlogin-cli` never calls `Config::save()`.

### Packaging & systemd deployment

- CMake install rules (on `UNIX AND NOT APPLE`) define `cli` and `gui` components via `GNUInstallDirs`:
  - `cli`: `campusnetlogin-cli`, `packaging/systemd/user/campusnetlogin-cli.service`, `packaging/systemd/system/campusnetlogin-cli.service`, `packaging/systemd/sysusers.d/campusnetlogin.conf`, `packaging/systemd/tmpfiles.d/campusnetlogin.conf`, `LICENSE`.
  - `gui`: `CampusNetLogin`, `campusnetlogin` symlink, `packaging/arch/campusnetlogin.desktop`, hicolor icons, `themes/`, `LICENSE`.
- System-level unit runs hardened as unprivileged user `campusnetlogin` (`ReadOnlyPaths=/etc/campusnetlogin`, `LogsDirectory=campusnetlogin` -> `/var/log/campusnetlogin`), reading `/etc/campusnetlogin/config.json` (`chown campusnetlogin:campusnetlogin` + `chmod 0600`, or `chown root:campusnetlogin` + `chmod 0640`).

## Security and logging rules

- **Never log** portal tokens, `hmd5`, `chksum`, `{SRBX1}` blobs, passwords, or full authentication URLs. Route log text through `SrunHttpUtils::redactSecrets` / `SrunClient::maskIfNeeded`.
- **Never add** `--password` or `-p` flags to `campusnetlogin-cli`.
- `logSensitive` is a debug-only escape hatch; do not enable it by default or expose it in standard UI.
- Do not add secrets, tokens, or personal data to the repository. `config.json`, `portable.flag`, and `logs/` are git-ignored.
- Keep license files under `packaging/LICENSES/`; release CI copies them into `build/bin/LICENSES` and into portable/installer packages.

## Coding conventions

- C++20, Qt naming/style, 4-space indentation, UTF-8 files (no BOM expected).
- User-visible strings and code comments are Chinese; keep new text consistent with the existing tone. Identifiers and commit subjects are English.
- Prefer `QStringLiteral`, `QLatin1Char`, `QLatin1String`, `QNetworkRequest`, Qt containers, and existing helpers over ad-hoc code.
- Use signals/slots and lambdas with a `this` context. Never block the main/event-loop thread; network calls and D-Bus notifications are asynchronous.
- `QNetworkReply` lifetime: read data/headers/status first, then `deleteLater()`. Use `QPointer` when a reply/callback may outlive the current step.
- Do not use exceptions for control flow; report failures through signals/log levels or exit codes.
- Do not reorder or rename config JSON keys without a migration/backward-compatibility plan.
- `CMakeLists.txt` is the single source of truth for compiled sources; generated headers/resources must stay in the build directory.

## Build, CI, and release

- `build-test.yml`: runs on pull requests to `main` and `workflow_dispatch`; configures with Qt 6.8.3 + MinGW (`BUILD_HEADLESS=OFF` default on Windows) and builds Release.
- `release.yml`: runs on tags matching `v[0-9]*` or manual dispatch. Validates semver, builds Release (`build/bin` must stay free of CLI/test binaries on Windows), copies Qt/third-party license texts and `themes/`, creates portable zip and Inno Setup installer, and publishes a GitHub release.
- `macos-package.yml` / `packaging/macos/package.sh`: manual Apple Silicon DMG/ZIP packaging.
- Commit subjects follow the existing style: `fix(scope): ...`, `feat(scope): ...`, `build: ...`, `ci: ...`, `doc: ...`.
- Update `README.md` for user-facing changes and `AGENTS.md` for architectural/build changes.
