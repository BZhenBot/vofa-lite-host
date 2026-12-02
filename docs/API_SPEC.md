# VOFA Lite Host — Architecture & API Specification

This document defines the exact architecture, protocol behavior, cross-platform requirements, and HTTP JSON API contract between the **Web Frontend** (`web/`) and the **C++17 Native Backend** (`src/`).

---

## 1. Design Goals

- **Cross-platform**: Linux, macOS, and Windows (C++17 standard library + OS native APIs only; **zero** third-party C++ dependencies).
- **Ultra-lightweight**:
  - Target resident memory (RSS) `< 5 MB`, constant even over multi-hour recordings.
  - Target CPU `< 1%` at 100 Hz – 1000 Hz telemetry.
  - **No historical sample buffer in RAM**: keep only the single latest decoded frame + atomic/mutex-protected stats counters.
  - **Streaming CSV recording**: write decoded rows directly to a buffered file stream (64 KB buffer, periodic flush ~1 s and flush+close on stop).
- **VOFA+ Protocol Compatible**:
  - `justfloat` (default): little-endian IEEE-754 `float32[]` terminated by 4-byte tail `0x00 0x00 0x80 0x7F` (`+Inf`). Maximum 64 channels per frame (`256` bytes payload). Matches `SRT上位机_2026-11-23/tools/srt_host_linux/srt_capture.py`.
  - `firewater`: ASCII CSV text lines separated by `\n` (optional `\r\n`), supporting optional VOFA prefix before `:` (e.g. `samples:1.23,4.56,-7.89\n` or `1.23,4.56,-7.89\n`).
- **Date-Based Recording**:
  - Persist default `save_dir` in `config.json`.
  - Default filename follows local date `YYYY-MM-DD.csv` (or `<prefix>YYYY-MM-DD.csv` if `filename_prefix` is set).
  - Collision avoidance: if `YYYY-MM-DD.csv` already exists in `save_dir`, automatically select `YYYY-MM-DD_001.csv`, `YYYY-MM-DD_002.csv`, etc. Never overwrite an existing recording file.

---

## 2. CLI Options

Executable name: `vofa_lite_host` (Windows: `vofa_lite_host.exe`)

Supported flags:
- `--host <ip>` (default `127.0.0.1`)
- `--port <port>` (default `8765`)
- `--web-dir <path>` (default: auto-discover `./web` or `<exe_dir>/web` or `<exe_dir>/../web`)
- `--config <path>` (default: `./config.json` or `<exe_dir>/config.json`)
- `--no-browser` (do not auto-launch system browser on startup; default launches browser unless `--no-browser` is passed)
- `--help`

---

## 3. Cross-Platform Native Requirements

| Feature | Linux | macOS (`__APPLE__`) | Windows (`_WIN32`) |
| --- | --- | --- | --- |
| Serial Open & Read | `open(O_RDONLY \| O_NOCTTY)`, `flock(LOCK_EX \| LOCK_NB)`, `poll` + `read` | `open(O_RDONLY \| O_NOCTTY)`, `flock(LOCK_EX \| LOCK_NB)`, `poll` + `read` | `CreateFileA(GENERIC_READ, 0, ...)` (add `\\.\` prefix for COM10+), `SetCommState`, `SetCommTimeouts`, `ReadFile` |
| High/Custom Baud Rate (e.g. `921600`) | `termios` (`B921600`) or `termios2`/`BOTHER` fallback | `termios` + `ioctl(fd, IOSSIOSPEED, &speed)` (`<IOKit/serial/ioss.h>`) | `DCB.BaudRate = baudrate` |
| Serial Port Enumeration | Scan `/dev/ttyUSB*`, `/dev/ttyACM*`, `/dev/ttyS*` (filtered or active), `/dev/serial/by-id/*` | Scan `/dev/cu.*` (prefer `cu.usb*`, `cu.SLAB*`, `cu.wch*`, plus other `cu.*` excluding Bluetooth if possible or listing all `cu.*`) | Enumerate `HKEY_LOCAL_MACHINE\HARDWARE\DEVICEMAP\SERIALCOMM` |
| HTTP Server Sockets | POSIX `socket`/`bind`/`listen`/`accept`, `SIGPIPE` ignored | POSIX `socket`/`bind`/`listen`/`accept`, `SIGPIPE` ignored / `SO_NOSIGPIPE` | Winsock2 (`WSAStartup`, `ws2_32`) |
| Native Folder Picker | Try `zenity --file-selection --directory`, fallback `kdialog --getexistingdirectory`; return `ok:false` gracefully if headless | `osascript -e 'POSIX path of (choose folder with prompt "选择默认保存文件夹")'` | Win32 `SHBrowseForFolderA` or `IFileDialog` (`ole32` + `shell32`) |
| Auto-open Browser | `xdg-open <url>` | `open <url>` | `ShellExecuteA(NULL, "open", url, ...)` |

---

## 4. Built-in Demo Source (`port = "DEMO"`)

When `port` is `"DEMO"`:
- Runs a background generator thread emitting synthetic frames at 100 Hz (10 ms period) through the **exact same** `JustFloatParser` or `FireWaterParser` pipeline (depending on selected `protocol`), so both parsers, stats, and CSV recording are exercised end-to-end without hardware.
- Emits 11 channels matching SRT balance telemetry (`dt_s, vx, vy, wz, pitch, roll, yaw, left_leg, right_leg, left_force, right_force`).

---

## 5. HTTP & JSON API Contract

All API endpoints return `Content-Type: application/json; charset=utf-8` and `Cache-Control: no-store`.
Static files served from `--web-dir`:
- `GET /` or `GET /index.html` → `text/html; charset=utf-8`
- `GET /app.css` → `text/css; charset=utf-8`
- `GET /app.js` → `application/javascript; charset=utf-8`

### 5.1 `GET /api/config`
Returns persisted configuration:
```json
{
  "ok": true,
  "config": {
    "save_dir": "/abs/path/to/recordings",
    "port": "DEMO",
    "baudrate": 921600,
    "protocol": "justfloat",
    "filename_prefix": "",
    "channel_preset": "auto"
  }
}
```

### 5.2 `POST /api/config`
Request JSON (any subset of config fields):
```json
{
  "save_dir": "/home/user/data",
  "port": "/dev/ttyUSB0",
  "baudrate": 921600,
  "protocol": "justfloat",
  "filename_prefix": "",
  "channel_preset": "auto"
}
```
Behavior:
- Updates in-memory config and saves to `config.json`.
- If `save_dir` is provided and non-empty, ensure directory exists (or return `ok: false, error: "..."` if invalid/unwritable).
Response: same shape as `GET /api/config` (or `{"ok": false, "error": "..."}` with HTTP 400).

### 5.3 `GET /api/ports`
Response:
```json
{
  "ok": true,
  "ports": [
    { "device": "DEMO", "description": "内置模拟数据源 (100 Hz SRT 11ch)" },
    { "device": "/dev/ttyUSB0", "description": "Serial Port" }
  ]
}
```
Always includes `DEMO` as an available option (first or last).

### 5.4 `POST /api/dialog/select-folder`
Opens native OS folder picker dialog.
Response on selection:
```json
{ "ok": true, "path": "/selected/folder/path" }
```
Response on cancel or headless environment:
```json
{ "ok": false, "cancelled": true, "error": "已取消选择或当前环境不支持系统文件夹弹窗，请直接输入路径。" }
```

### 5.5 `GET /api/preview-filename`
Query params (optional): `save_dir`, `prefix`, `custom_name`.
Computes the exact next collision-free date-based filename (`YYYY-MM-DD.csv`, `YYYY-MM-DD_001.csv`, ...).
Response:
```json
{
  "ok": true,
  "save_dir": "/abs/path/to/recordings",
  "filename": "2026-12-02.csv",
  "full_path": "/abs/path/to/recordings/2026-12-02.csv"
}
```

### 5.6 `POST /api/connect`
Request JSON:
```json
{
  "port": "/dev/ttyUSB0",
  "baudrate": 921600,
  "protocol": "justfloat"
}
```
Behavior:
- Validates `port` (non-empty), `baudrate` (> 0), `protocol` (`"justfloat"` or `"firewater"`).
- Opens serial port (or starts DEMO generator) in read-only mode on a dedicated reader thread.
- Resets session frame counter and elapsed timer.
- Persists `port`, `baudrate`, `protocol` to config.
Response: `{"ok": true}` or `{"ok": false, "error": "..."}`.

### 5.7 `POST /api/disconnect`
Behavior:
- Stops active recording cleanly (flush + close) if recording is in progress.
- Stops reader thread and closes serial port.
Response: `{"ok": true}`.

### 5.8 `POST /api/record/start`
Request JSON:
```json
{
  "save_dir": "/abs/path/to/recordings",
  "prefix": "",
  "custom_name": ""
}
```
Behavior:
- Must ensure `save_dir` exists (creates directories if needed).
- If `custom_name` is empty, generates date-based name `<prefix>YYYY-MM-DD.csv` with `_001`, `_002` collision avoidance. If `custom_name` is provided, ensures `.csv` extension and avoids overwriting existing file by appending `_001` if needed.
- Opens buffered CSV file for streaming write. Writes header row on first received frame (once `channel_count` is known):
  `frame,elapsed_s,time_local,ch0,ch1,...`
  (or uses channel names if provided in optional `channel_names` string array in request JSON!).
- If already recording, returns `ok: false`.
- Recording can be started while connected OR before connecting (waits for frames and writes header on first frame).
Response:
```json
{
  "ok": true,
  "filename": "2026-12-02.csv",
  "file_path": "/abs/path/to/recordings/2026-12-02.csv"
}
```

### 5.9 `POST /api/record/stop`
Behavior:
- Flushes and closes the CSV file.
Response:
```json
{
  "ok": true,
  "file_path": "/abs/path/to/recordings/2026-12-02.csv",
  "frames_written": 1200,
  "bytes_written": 145200
}
```

### 5.10 `GET /api/state`
Lightweight status + latest single frame snapshot:
```json
{
  "ok": true,
  "connected": true,
  "port": "DEMO",
  "baudrate": 921600,
  "protocol": "justfloat",
  "recording": false,
  "record_file": "",
  "record_frames": 0,
  "record_bytes": 0,
  "record_elapsed_s": 0.0,
  "stats": {
    "fps": 100.0,
    "bytes_per_sec": 4800.0,
    "total_frames": 512,
    "bad_frames": 0,
    "channel_count": 11,
    "elapsed_s": 5.12
  },
  "latest": {
    "frame": 512,
    "elapsed_s": 5.12,
    "time_local": "17:20:05.120",
    "values": [0.01, 0.0, 0.0, 1.25, -0.32, 0.11, 12.4, 0.22, 0.22, 48.5, 49.1]
  },
  "last_error": ""
}
```
Note: non-finite float values (`NaN`, `Inf`, `-Inf`) MUST be serialized as JSON `null` (and empty string `""` in CSV) so JSON is always strictly valid.

---

## 6. CSV Format Specification

- Line endings: `\n`
- Header row: `frame,elapsed_s,time_local,<col0>,<col1>,...`
  - `frame`: 1-based monotonic uint64 frame counter for current session.
  - `elapsed_s`: seconds since connection start (formatted to 6 decimal places, e.g. `1.023456`).
  - `time_local`: local wall-clock time `HH:MM:SS.mmm`.
  - Channel columns: float values formatted cleanly (`%.6g` or `%.6f` — prefer `%.6f` or compact `%.7g` with no NaN/Inf).
- If a subsequent frame has more or fewer channels than the header (e.g., SRT switches between 11ch and 13ch), still write all received values on that row cleanly without crashing or reallocating unbounded memory.
