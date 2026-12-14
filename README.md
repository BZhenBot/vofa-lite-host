# VOFA Lite Host

超级轻量级、跨平台（**Linux / macOS / Windows**）的 VOFA+ 串口数据采集与流式记录上位机。

## 核心特点

- **极致轻量**：纯 C++17 原生后端（零第三方依赖）+ 零框架原生 HTML/CSS/JS 前端，常驻内存 `< 5 MB`，CPU `< 1%`。
- **零绘图负担**：不做全量曲线可视化，仅提供实时统计指标与按需置顶的纯数值监控；支持一键开启「隐藏数值网格（极限省电模式）」。
- **流式 CSV 写盘**：不在内存中堆积历史数据，长时间录制内存恒定。
- **VOFA+ 协议兼容**：
  - `JustFloat`（小端 IEEE-754 `float32[]` + `00 00 80 7F` 帧尾，完全兼容 SRT 固件）
  - `FireWater`（VOFA+ 文本逗号分隔行）
- **默认保存目录 + 年月日自动命名**：
  - 记住默认保存目录，支持系统原生文件夹选择弹窗或手动输入路径。
  - 默认按本地日期保存为 `YYYY-MM-DD.csv`，同日多次录制自动追加 `_001`、`_002` 防覆盖。

## 构建与运行

### Linux / macOS
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/vofa_lite_host
```

### Windows (MSVC / MinGW)
```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
.\build\Release\vofa_lite_host.exe
```

启动后自动在默认浏览器打开 `http://127.0.0.1:8765`（也可使用 `--port 8765 --no-browser` 参数运行）。

前端页面、样式和脚本在构建时嵌入可执行文件。解压发布包后，只需将
`vofa_lite_host`（Windows 上为 `vofa_lite_host.exe`）放到任意目录即可运行。
程序默认在当前工作目录读写 `config.json`，并将录制保存到 `recordings/`。
可通过 `--config <path>` 指定配置文件。前端开发时可通过
`--web-dir <path>` 从指定目录读取 `index.html`、`app.css` 和 `app.js`。

### Linux 桌面应用 Lite Data Scan

桌面版使用 GTK 3 和 WebKit2 4.1 在独立窗口中显示采集页面。请确保系统的
`/usr/bin/python3` 能加载 PyGObject 和对应的 GTK、WebKit2 绑定，并已安装
librsvg 用于显示 SVG 图标。仅运行上面的浏览器版时无需这些桌面依赖。

在解压后的 Linux 发布包目录或源码仓库根目录运行以下命令。发布包直接使用
自带的 `vofa_lite_host`，源码安装会先用 CMake 构建后端。

```bash
bash scripts/install-linux-app.sh
~/.local/bin/lite-data-scan
```

默认安装到 `~/.local`，可从应用菜单或桌面快捷方式启动 **Lite Data Scan**。
再次启动会唤起已有窗口。录制时关闭窗口，可选择继续录制或停止并退出。

启动器默认在 `127.0.0.1` 上自动选用空闲端口，也可用 `--port` 指定端口。
为避免误连其他程序，启动器需要读取 Linux 的 `/proc/net/tcp` 和后端进程的
`/proc/<pid>/fd` 来确认监听端口归属。指定的端口被占用时，启动器会报错退出。

安装脚本支持以下选项。

- 用 `--prebuilt ./build/vofa_lite_host` 指定已有的后端程序，跳过构建。
- 用 `--prefix <目录>` 更改安装位置，`--desktop-dir <目录>` 指定快捷方式位置，
  或用 `--no-desktop` 只创建应用菜单项。
- 用 `--seed-config ./config.json` 导入初始配置，已有配置会保留。

桌面版默认使用 `~/.config/lite-data-scan/config.json`，首次保存配置或连接设备时写入。
默认录制目录为 `~/.local/share/lite-data-scan/recordings/`。设置了
`XDG_CONFIG_HOME` 或 `XDG_DATA_HOME` 时，分别以它们替代 `~/.config` 和
`~/.local/share`。启动时也可用 `--config` 和 `--data-dir` 指定配置文件和后端工作目录。

卸载时从发布包或源码目录运行以下命令。若安装时自定义了安装位置或快捷方式选项，
请带上相同选项。卸载保留配置和录制文件。

```bash
bash scripts/install-linux-app.sh --uninstall
```

## 打包与发布

在目标平台安装 CMake（3.16 或更高版本）和 C++17 编译器，在仓库根目录运行对应命令：

| 平台 | 命令 | `dist/` 产物 |
| --- | --- | --- |
| Linux | `bash scripts/package-linux.sh` | `vofa-lite-host-linux.tar.gz` |
| macOS | `bash scripts/package-macos.sh` | `vofa-lite-host-macos.tar.gz`、`vofa_lite_host` 和 `VOFA Lite Host.app` |
| Windows | `./scripts/package-windows.ps1`（PowerShell，使用 MSVC） | `vofa-lite-host-windows.zip` |

macOS 压缩包同时包含命令行程序和可从 Finder 启动的 `VOFA Lite Host.app`。
应用从 `~/Library/Application Support/VOFA Lite Host/` 读写配置和默认录制文件。
发布包按构建机的目标架构生成，macOS 应用未进行 Developer ID 签名或公证。

GitHub Actions 的 **Release packages** 工作流可手动运行并下载三个平台的构建产物。
推送 `v*` 标签时，工作流会在各平台构建并验证独立运行，然后将压缩包上传到该标签的 GitHub Release。
