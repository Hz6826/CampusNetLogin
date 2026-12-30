<!--suppress HtmlDeprecatedAttribute -->

<div align="center">

# <img src="resources/icons/app/full-icon-half.png" alt="校园网络助手" />

### 基于 Qt 的校园网鉴权桌面客户端与无头守护进程

[![GitHub License](https://img.shields.io/github/license/Hz6826/CampusNetLogin)](LICENSE)
[![GitHub Issues](https://img.shields.io/github/issues/Hz6826/CampusNetLogin)](https://github.com/Hz6826/CampusNetLogin/issues)
[![GitHub PRs](https://img.shields.io/github/issues-pr/Hz6826/CampusNetLogin)](https://github.com/Hz6826/CampusNetLogin/pulls)
[![CodeFactor](https://www.codefactor.io/repository/github/hz6826/campusnetlogin/badge)](https://www.codefactor.io/repository/github/hz6826/campusnetlogin)
[![Build & Release](https://img.shields.io/github/actions/workflow/status/Hz6826/CampusNetLogin/release.yml?label=build&logo=github)](https://github.com/Hz6826/CampusNetLogin/actions/workflows/release.yml)
![GitHub Stars](https://img.shields.io/github/stars/Hz6826/CampusNetLogin?style=social)

<img src="doc/meme.png" alt="老实登录，很枯燥吧" width="800"/>

> “老实登录，很枯燥吧”

</div>

## 快速开始

<div align="center">

[![Release](https://img.shields.io/github/v/release/Hz6826/CampusNetLogin?label=latest&logo=github)](https://github.com/Hz6826/CampusNetLogin/releases/latest)
[![Release Date](https://img.shields.io/github/release-date/Hz6826/CampusNetLogin)](https://github.com/Hz6826/CampusNetLogin/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/Hz6826/CampusNetLogin/total?logo=github)](https://github.com/Hz6826/CampusNetLogin/releases)
[![Downloads Latest](https://img.shields.io/github/downloads/Hz6826/CampusNetLogin/latest/total)](https://github.com/Hz6826/CampusNetLogin/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-blue)](https://github.com/Hz6826/CampusNetLogin/releases/latest)

</div>

Windows 用户请在 [Releases](https://github.com/Hz6826/CampusNetLogin/releases) 界面获取最新版本。其中可执行程序为 **Inno Setup** 打包的安装版，名称包含 `Portable` 的压缩包（`CampusNetLogin-Portable-<版本>.zip`）为便携版。Linux 用户可使用 `campusnetlogin-cli` 无头命令行/守护进程或桌面 GUI（见下方 [Linux（GUI 与无头 CLI / Daemon）](#linuxgui-与无头-cli--daemon)）。

> 想要在 Android 体验相同功能吗？欢迎访问 [CampusNetLoginAndroid](https://github.com/Hz6826/CampusNetLoginAndroid)。

> [!IMPORTANT]
> 如果要在 Windows 上使用开机自启功能，建议使用安装版！

> [!NOTE]
> Windows 两个版本的程序本体相同。便携模式判定：主程序同目录下存在 `config.json` 或 `portable.flag` 时，按便携版运行——读取同目录的 `config.json`，日志写到同目录的 `./logs/` 下。安装版则使用 `%APPDATA%\Hz6826\CampusNetLogin\config.json`，日志在同目录的 `logs\` 下。Linux 默认配置位于 `~/.local/share/Hz6826/CampusNetLogin/config.json`。

> [!WARNING]
> **安全说明**
> - 配置文件里的密码目前以**明文**保存（Windows 安装版在 `%APPDATA%\Hz6826\CampusNetLogin\config.json`，Linux 默认在 `~/.local/share/Hz6826/CampusNetLogin/config.json`，便携版在主程序同目录）。请勿分享 `config.json`，也尽量不要把便携版放在公共或共享目录中；系统级服务配置 `/etc/campusnetlogin/config.json` 请务必设置 `0600` 或 `0640` 权限。
> - 日志默认对 `token`、`password`、`hmd5`、`chksum`、`{SRBX1}` 等敏感字段脱敏。在 GUI“关于”页双击应用图标可以关闭脱敏（状态会保存到配置，再次双击恢复）；关闭后日志会包含明文敏感信息，请勿随意分享日志文件。

## 功能列表

- :white_check_mark: 已完成
- :memo: 进行中
- :x: 近期无计划实现

| 功能                   | 实现情况                  |
|----------------------|-----------------------|
| 登录/注销                | :white_check_mark:    |
| 测试连接                 | :white_check_mark:    |
| 获取在线信息               | :white_check_mark:    |
| 账户存储                 | :white_check_mark:    |
| 托盘最小化                | :white_check_mark:    |
| 开机自启                 | :white_check_mark:    |
| 自动登录                 | :white_check_mark:    |
| 自动检查版本               | :white_check_mark:    |
| 自定义主题                | :white_check_mark:    |
| Linux 无头 CLI / Daemon | :white_check_mark:    |
| macOS / Linux 桌面支持   | :memo:                |
| Android 支持           | :white_check_mark: ^1 |

^1: Android 客户端（Kotlin + Miuix）已独立维护：[CampusNetLoginAndroid](https://github.com/Hz6826/CampusNetLoginAndroid)，支持 Android 8.0 及以上版本。

## Linux（GUI 与无头 CLI / Daemon）

项目在 Linux 上拆分为共享静态核心库 `CampusNetLoginCore`（仅依赖 `Qt6::Core` 与 `Qt6::Network`）、无头命令行与守护进程 `campusnetlogin-cli`（仅依赖 `Qt6::Core`、`Qt6::Network` 与可选的 `Qt6::DBus`，零 GUI / X11 / Wayland / OpenGL 依赖）以及桌面端 `CampusNetLogin`。

### Arch Linux 拆分包构建与安装

`packaging/arch/PKGBUILD` 提供两个拆分包：

- `campusnetlogin-cli`：仅依赖 `qt6-base`，安装 `/usr/bin/campusnetlogin-cli`、用户级与系统级 `systemd` 单元、`sysusers.d` 与 `tmpfiles.d` 配置。
- `campusnetlogin`：桌面 GUI 客户端，依赖 `campusnetlogin-cli` 与 `qt6-svg`（可选 `qt6-wayland`），安装 `/usr/bin/CampusNetLogin`、`/usr/bin/campusnetlogin` 符号链接、桌面入口、图标与内置主题。

构建并安装本地拆分包：

```bash
cd packaging/arch
makepkg -si
```

### 从源码构建与单元测试

CMake 提供以下构建开关：

- `BUILD_GUI`（默认 `ON`）：构建 `CampusNetLogin` 桌面应用
- `BUILD_HEADLESS`（Linux/Unix 默认 `ON`，Windows 默认 `OFF`）：构建 `campusnetlogin-cli`
- `BUILD_TESTS`（默认 `OFF`）：构建基于 `Qt6::Test` 的单元测试

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_GUI=ON \
  -DBUILD_HEADLESS=ON \
  -DBUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

若仅需在无头服务器环境编译 CLI/Daemon，可关闭 GUI：

```bash
cmake -S . -B build-cli -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_GUI=OFF -DBUILD_HEADLESS=ON
cmake --build build-cli -j
```

### `campusnetlogin-cli` 用法

```text
campusnetlogin-cli <daemon|login|logout|status|check> [选项]
```

**子命令**：

| 子命令 | 说明 |
|---|---|
| `daemon` | 前台持续运行（适用于 `systemd` / `journald`），定时轮询在线状态并在掉线检测到门户时自动重连 |
| `login` | 执行一次登录并退出 |
| `logout` | 执行一次注销并退出 |
| `status` | 查询当前在线状态与会话信息 |
| `check` | 探测外网连通性与强制门户重定向 |

**常用选项**：

- `-c, --config <path>`：指定配置文件路径（优先级：`--config` > `CAMPUSNET_CONFIG` > 便携模式 / XDG 默认路径 `~/.local/share/Hz6826/CampusNetLogin/config.json`）。显式指定的配置文件不存在或 JSON 无效时会直接报错退出，不会覆盖或重命名原文件。
- `--force-auto-login`：仅用于 `daemon`，忽略配置中的 `auto.autoLogin = false` 强制启用自动登录。
- `--log-file [path]`：将脱敏日志同步写入按日轮转的文件（支持传目录或文件路径；省略路径时默认写入配置目录或数据目录下的 `logs/campus-netlogin-cli-YYYYMMDD.log`）。
- `--json`：以 JSON 格式输出 `status`、`check`、`login` 或 `logout` 结果到 `stdout`（此时所有人类可读诊断日志改输出至 `stderr`）。
- `--no-notify`：禁用 FreeDesktop D-Bus 桌面通知。
- `-h, --help` / `-v, --version`：显示帮助或版本信息。

> [!IMPORTANT]
> 出于命令行历史与进程列表安全考虑，`campusnetlogin-cli` **不提供 `--password` / `-p` 明文密码选项**。请通过 `config.json` 或环境变量 `CAMPUSNET_PASSWORD` 提供凭据。

**运行时环境变量覆盖**（仅在内存中生效，绝不写回 `config.json`）：

| 环境变量 | 作用 |
|---|---|
| `CAMPUSNET_CONFIG` | 指定配置文件路径（低于 `--config`） |
| `CAMPUSNET_USERNAME` | 覆盖用户名 |
| `CAMPUSNET_PASSWORD` | 覆盖密码 |
| `CAMPUSNET_DOMAIN` | 覆盖认证域（如 `@stu`，允许空串） |
| `CAMPUSNET_AC_ID` | 覆盖 `acId` |
| `CAMPUSNET_BASE_URL` | 覆盖认证服务器基础 URL（设为空串可恢复默认） |

**退出码语义**：

| 退出码 | 含义 |
|---|---|
| `0` | 成功（`daemon` 优雅退出、`login`/`logout` 成功、`status` 在线、`check` 外网可达） |
| `1` | 命令行参数错误、显式配置文件错误、凭据缺失或 `daemon` 单实例冲突 |
| `2` | 离线或检测到强制门户（`status` 返回 `not_online_error`，或 `check` 未连通外网） |
| `3` | 网络错误、请求超时、门户拒绝或响应 JSON 解析失败 |
| `4` | `login` 遭遇凭据错误（`E2901`） |

**信号、守护进程与桌面通知**：

- `daemon` 使用独立锁 `Hz6826-CampusNetLogin-daemon`，不会与桌面 GUI（`Hz6826-CampusNetLogin`）冲突；一次性子命令（`login`/`logout`/`status`/`check`）不加锁。
- `daemon` 在常规网络/门户失败时按 `30s -> 60s -> 120s -> 300s` 指数退避重试，一旦在线或登录成功立即重置；遇到 `E2901` 凭据错误时立即暂停自动登录，直到收到 `SIGHUP` 重载或重启服务。
- `SIGTERM` / `SIGINT` 触发优雅退出；`SIGHUP` 重新加载配置（重新应用环境变量覆盖）并重置熔断与退避状态。
- 在桌面会话中可通过 FreeDesktop D-Bus（`org.freedesktop.Notifications`，兼容 `mako`/`dunst`/`swaync`/GNOME/KDE）发送关键事件通知，并通过 `replaces_id` 合并提示避免退避重试期间刷屏；无 D-Bus 会话或无通知服务时自动静默降级为仅记录日志。

### systemd 部署指南

#### 1. 用户级服务（推荐桌面环境使用）

用户级单元默认读取 `~/.local/share/Hz6826/CampusNetLogin/config.json`，支持 D-Bus 桌面通知与 `SIGHUP` 热重载：

```bash
# 若已启用 GUI 桌面自启，建议先禁用以避免重复守护
mv ~/.config/autostart/CampusNetLogin.desktop ~/.config/autostart/CampusNetLogin.desktop.bak 2>/dev/null || true

systemctl --user daemon-reload
systemctl --user enable --now campusnetlogin-cli.service
systemctl --user status campusnetlogin-cli.service
journalctl --user -u campusnetlogin-cli.service -f

# 修改 config.json 后热重载配置并重置退避/E2901 熔断
systemctl --user reload campusnetlogin-cli.service
```

#### 2. 系统级服务（无头服务器 / 开机后台认证）

系统级单元以非特权用户 `campusnetlogin` 运行（由 `sysusers.d` 创建用户、`tmpfiles.d` 创建 `/etc/campusnetlogin`，并由 `LogsDirectory=campusnetlogin` 管理 `/var/log/campusnetlogin`），默认使用 `--config /etc/campusnetlogin/config.json --no-notify`：

```bash
sudo systemd-sysusers
sudo systemd-tmpfiles --create

# 准备配置文件（至少包含 auth.username 与 auth.password）
sudo install -d -m 0750 -o root -g campusnetlogin /etc/campusnetlogin
sudo cp ~/.local/share/Hz6826/CampusNetLogin/config.json /etc/campusnetlogin/config.json
sudo chown campusnetlogin:campusnetlogin /etc/campusnetlogin/config.json
sudo chmod 0600 /etc/campusnetlogin/config.json
# 或者保持 root 属主并授予 campusnetlogin 组只读权限：
# sudo chown root:campusnetlogin /etc/campusnetlogin/config.json
# sudo chmod 0640 /etc/campusnetlogin/config.json

sudo systemctl daemon-reload
sudo systemctl enable --now campusnetlogin-cli.service
sudo systemctl status campusnetlogin-cli.service
sudo journalctl -u campusnetlogin-cli.service -f

# 更新配置后重载
sudo systemctl reload campusnetlogin-cli.service
```

如需系统级服务额外将日志落盘至 `/var/log/campusnetlogin`，可通过 `sudo systemctl edit campusnetlogin-cli.service` 覆盖 `ExecStart` 并附加 `--log-file /var/log/campusnetlogin`。

## macOS（Apple Silicon）

打开 `CampusNetLogin-macOS-arm64.dmg`，将 `CampusNetLogin.app` 拖到镜像中的「应用程序」快捷方式，再从「应用程序」启动。当前打包流程面向 macOS 26.0 或更新版本，包内自带 Qt。开发测试包采用临时签名，通过网络下载后首次打开可能被 Gatekeeper 拦截。

- 在「设置」勾选「登录时启动」，应用会在登录 macOS 用户账户后自动启动。如果显示「待系统批准」，请在系统设置的「登录项与扩展」中允许校园网络助手。
- 关闭窗口时可选择「在菜单栏中运行」。主窗口和程序坞图标会收起，后台轮询继续。从状态栏图标可恢复窗口或退出。若从状态栏注销，确认框会临时显示，操作后回到后台。黄色最小化按钮保留 macOS 的原生行为。
- 配置、日志和外部主题位于 `~/Library/Application Support/Hz6826/CampusNetLogin/`。

本地构建测试包：

```bash
brew install cmake ninja qtbase qtsvg
packaging/macos/package.sh
```

默认生成的 DMG 位于 `build/macos-package/`。需要 ZIP 时，运行 `packaging/macos/package.sh --zip`。也可以手动运行 GitHub Actions 的「Package macOS」工作流，完成后从该次运行下载包含 DMG 的构建产物。

## 自定义主题

设置 → 外观 → 主题 可以切换主题。主题放在主题目录下，一个子文件夹即一套主题；可以分别提供浅色/深色样式，跟随系统明暗自动切换，`default` 表示恢复系统原生样式。

- Windows 安装版主题目录：`%APPDATA%\Hz6826\CampusNetLogin\themes`
- Windows 便携版主题目录：主程序同目录 `themes`
- Linux 主题目录：`~/.local/share/Hz6826/CampusNetLogin/themes` 与系统目录 `/usr/share/Hz6826/CampusNetLogin/themes`
- 内置示例：蓝调（`blue`）、樱花（`sakura`）、赛博（`cyber`）、矩阵（`matrix`），均带明暗两套
- 便携版 zip 与安装包都会附带这些示例主题：便携版在 exe 同目录的 `themes/`，安装版装到上面的 AppData 目录

主题结构、`manifest.json` 字段（主题名/作者/图标线条色/标题栏与边框配色等）以及 QSS 写法见 **[doc/themes.md](doc/themes.md)**。

## 原理

本仓库客户端 `SrunClient` 和加密库 `SrunCrypto` 参考了登录门户 JS 的实现，基本流程如下：

### 登录

1. 第一次 `requestChallenge`：向服务器请求一个 challenge token，附带 `username`，此时 `ip` 为空。本次 challenge 丢弃，仅通过响应体获取服务器处的真实内网 IP。
2. 第二次 `requestChallenge`：此时携带步骤 1 中获取的 `ip`，重新获取 challenge token，服务器返回 `token`。
3. `requestAuth`：登录主体，进行主要的加密、签名操作：
   1. `SrunCrypto::hmacMd5`：使用 `HMAC-MD5` 加密，返回 32 位小写 hex 字符串，存入 `password`。
   2. `SrunCrypto::encodeUserInfo`：拼接 JSON，使用 `xxteaEncrypt` 将 JSON 用 `token` 加密，返回的 `{SRBX1}` 存入 `info`。
   3. `SrunCrypto::buildChksum`：将上述参数等拼接后计算 `sha1` 作为校验和。
   4. 请求：携带所有参数向服务器 `/cgi-bin/srun_portal` 发送 `GET` 请求，`action` 为 `login`，并读取响应。
4. `pollOnlineStatus`：若登录成功，确认在线状态，默认 3 次。

### 注销

携带 `action=logout` 与 `username`（用户名与域名后缀拼接，如 `user@stu`），向服务器 `/cgi-bin/srun_portal` 发送 `GET` 请求；当前实现不再携带 `ip`、`ac_id` 等参数。若注销请求被接受，再通过 `pollOnlineStatus` 确认已下线，默认 3 次。

### 查询

直接向服务器 `/cgi-bin/rad_user_info` 发送 `GET` 请求（当前实现不再附带 `username`/`ip`/`ac_id` 等查询参数），服务器返回 JSONP。

## 许可证

本项目使用了依据 [GNU Lesser General Public License v3](https://www.gnu.org/licenses/lgpl-3.0.en.html#license-text) 协议开源的 Qt 库，并遵循该协议的相关条款。

本项目使用 [Inno Setup](https://jrsoftware.org/isinfo.php) 打包，感谢 Jordan Russell 做出的贡献！

本项目基于 [MIT License](LICENSE) 开源。

## 致谢

- [@Ianzb](https://github.com/Ianzb/)：提供了大量宝贵意见。
- [@The-time-forever](https://github.com/The-time-forever)：作为最早的贡献者支持该项目。

### 贡献者

<a href="https://github.com/Hz6826/CampusNetLogin/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=Hz6826/CampusNetLogin" alt="Contributors" />
</a>

## Star History

_如果觉得这个项目对你有帮助，麻烦点一下右上角的 Star，你的支持是我最大的动力，谢谢喵~_

[![Star History Chart](https://api.star-history.com/svg?repos=Hz6826/CampusNetLogin&type=Date)](https://www.star-history.com/#Hz6826/CampusNetLogin&Date)
