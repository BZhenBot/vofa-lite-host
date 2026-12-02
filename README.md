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
