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
