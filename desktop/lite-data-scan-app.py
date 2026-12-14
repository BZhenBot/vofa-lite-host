#!/usr/bin/python3
"""Run the embedded web UI in a single GTK application window."""

import argparse
import atexit
import http.client
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

APP_ID = "org.litedatascan.app"
APP_NAME = "Lite Data Scan"
HERE = Path(__file__).resolve().parent
HOST = "127.0.0.1"


def resolve_paths(config=None, data_dir=None):
    config_home = Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config")
    data_home = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
    config = Path(config) if config else config_home / "lite-data-scan/config.json"
    data_dir = Path(data_dir) if data_dir else data_home / "lite-data-scan"
    return config.expanduser().absolute(), data_dir.expanduser().absolute()


def find_backend(backend=None):
    override = backend or os.environ.get("LITE_DATA_SCAN_BIN")
    candidates = ([Path(override).expanduser()] if override else
                  [HERE / "vofa_lite_host", HERE.parent / "build/vofa_lite_host"])
    for path in candidates:
        if path.is_file() and os.access(path, os.X_OK):
            return path.absolute()
    raise FileNotFoundError("找不到可执行的采集后端：" + "、".join(map(str, candidates)))


def pick_free_port():
    with socket.socket() as sock:
        sock.bind((HOST, 0))
        return sock.getsockname()[1]


def _owns_listener(pid, port):
    # /proc/net/tcp lists the whole network namespace. Match the LISTEN inode
    # to a descriptor in our child before sending any HTTP requests to the port.
    try:
        targets = (os.readlink(fd) for fd in Path(f"/proc/{pid}/fd").iterdir())
        sockets = {target for target in targets if target.startswith("socket:[")}
    except (FileNotFoundError, ProcessLookupError):
        # The child can close its config file or exit during enumeration.
        return False
    if not sockets:
        return False
    address = int.from_bytes(socket.inet_aton(HOST), sys.byteorder)
    endpoint = f"{address:08X}:{port:04X}"
    with open("/proc/net/tcp", encoding="ascii") as table:
        for line in table:
            fields = line.split()
            if fields[1] == endpoint and fields[3] == "0A":
                return f"socket:[{fields[9]}]" in sockets
    return False


def _get_api(port, path, timeout):
    connection = http.client.HTTPConnection(HOST, port, timeout=timeout)
    try:
        connection.request("GET", path)
        response = connection.getresponse()
        if response.status != 200:
            raise http.client.HTTPException(f"{path} 返回 HTTP {response.status}")
        return json.loads(response.read())
    finally:
        connection.close()


def query_state(port):
    return _get_api(port, "/api/state", 0.5)


def is_recording(port):
    return query_state(port)["recording"]


class BackendController:
    def __init__(self, backend, config=None, data_dir=None, port=0, web_dir=None):
        self.backend = Path(backend).absolute()
        self.config, self.data_dir = resolve_paths(config, data_dir)
        self.requested_port = port
        self.web_dir = Path(web_dir).expanduser().absolute() if web_dir else None
        self.port = None
        self.process = None

    def start(self):
        if self.process and self.process.poll() is None:
            raise RuntimeError("采集后端已运行")
        self.config.parent.mkdir(parents=True, exist_ok=True)
        self.data_dir.mkdir(parents=True, exist_ok=True)
        retries = 0 if self.requested_port else 3
        for attempt in range(retries + 1):
            self.port = self.requested_port or pick_free_port()
            args = [self.backend, "--host", HOST, "--port", str(self.port),
                    "--no-browser", "--config", self.config]
            if self.web_dir:
                args.extend(["--web-dir", self.web_dir])
            with tempfile.TemporaryFile(dir=self.data_dir) as errors:
                self.process = subprocess.Popen(args, cwd=self.data_dir,
                                                stdout=subprocess.DEVNULL, stderr=errors)
                ready = False
                try:
                    ready = self._wait_ready()
                    if ready:
                        return f"http://{HOST}:{self.port}/"
                finally:
                    if not ready:
                        self.stop()
                errors.seek(0)
                detail = errors.read().decode(errors="replace").strip()
                # The port is unreserved between pick_free_port() and the child's bind().
                if attempt == retries or "Cannot bind/listen on HTTP address" not in detail:
                    raise RuntimeError(f"采集后端退出（{self.process.returncode}）：{detail}")

    def _wait_ready(self):
        deadline = time.monotonic() + 5
        while self.process.poll() is None:
            listening = _owns_listener(self.process.pid, self.port)
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"采集后端在 5 秒内未就绪（{HOST}:{self.port}）")
            if listening:
                try:
                    _get_api(self.port, "/api/config", min(0.3, remaining))
                except (ConnectionRefusedError, ConnectionResetError, socket.timeout,
                        http.client.HTTPException, json.JSONDecodeError):
                    pass
                else:
                    return self.process.poll() is None
            time.sleep(0.05)
        return False

    def stop(self):
        if self.process is None or self.process.poll() is not None:
            return
        self.process.terminate()
        try:
            self.process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


def show_error(message, gtk=None):
    print(f"{APP_NAME}: {message}", file=sys.stderr)
    if gtk is not None:
        dialog = gtk.MessageDialog(modal=True, message_type=gtk.MessageType.ERROR,
                                   buttons=gtk.ButtonsType.CLOSE, text=APP_NAME)
        dialog.format_secondary_text(message)
        dialog.run()
        dialog.destroy()
    elif shutil.which("zenity"):
        subprocess.run(["zenity", "--error", "--no-markup", "--title", APP_NAME,
                        "--text", message], check=False)


def run_gui(args):
    try:
        import gi
        gi.require_version("Gtk", "3.0")
        from gi.repository import Gio, GLib
        GLib.set_prgname(APP_ID)
        GLib.set_application_name(APP_NAME)
        from gi.repository import Gtk, Gdk
    except (ImportError, ValueError, OSError) as error:
        show_error(f"无法加载 PyGObject 或 GTK 3。\n{error}")
        return 1

    if not Gtk.init_check([])[0]:
        show_error("无法连接图形显示服务器，请在桌面会话中启动。")
        return 1

    try:
        gi.require_version("WebKit2", "4.1")
        from gi.repository import WebKit2
    except (ImportError, ValueError, OSError) as error:
        show_error(f"无法加载 WebKit2 4.1。\n{error}", Gtk)
        return 1

    class Application(Gtk.Application):
        def __init__(self):
            super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.FLAGS_NONE)
            self.window = None
            self.dialog = None
            self.backend = None
            self.failed = False

        def do_activate(self):
            if self.dialog is not None:
                self.dialog.present()
                return
            if self.window is not None:
                self.window.present()
                return
            try:
                self.backend = BackendController(find_backend(args.backend), args.config, args.data_dir,
                                                 args.port, args.web_dir)
                atexit.register(self.backend.stop)
                url = self.backend.start()
                window = Gtk.ApplicationWindow(application=self, title=APP_NAME)
                window.set_default_size(1280, 820)
                window.set_size_request(960, 640)
                if args.icon.is_file():
                    window.set_icon_from_file(str(args.icon))
                else:
                    window.set_icon_name("lite-data-scan")
                view = WebKit2.WebView()
                view.set_background_color(Gdk.RGBA(0.047, 0.063, 0.086, 1.0))
                view.get_settings().set_enable_developer_extras(
                    os.environ.get("LITE_DATA_SCAN_DEBUG") == "1")
                window.add(view)
                window.connect("delete-event", self.on_delete)
                self.window = window
                view.load_uri(url)
                window.show_all()
                window.present()
                GLib.timeout_add_seconds(1, self.check_backend)
            except (OSError, RuntimeError, ValueError, http.client.HTTPException, GLib.Error) as error:
                self.fail(f"无法启动 {APP_NAME}", str(error))

        def check_backend(self):
            if self.dialog is not None:
                return GLib.SOURCE_CONTINUE
            code = self.backend.process.poll()
            if code is None:
                return GLib.SOURCE_CONTINUE
            self.fail("采集后端意外退出", f"退出代码：{code}")
            return GLib.SOURCE_REMOVE

        def run_dialog(self, dialog):
            self.dialog = dialog
            try:
                return dialog.run()
            finally:
                dialog.destroy()
                self.dialog = None

        def fail(self, title, detail):
            self.failed = True
            if self.backend:
                self.backend.stop()
            print(f"{title}：{detail}", file=sys.stderr)
            dialog = Gtk.MessageDialog(transient_for=self.window, modal=True,
                                       message_type=Gtk.MessageType.ERROR,
                                       buttons=Gtk.ButtonsType.CLOSE, text=title)
            dialog.format_secondary_text(detail)
            self.run_dialog(dialog)
            self.quit()

        def on_delete(self, window, event):
            try:
                if not is_recording(self.backend.port):
                    return False
                message = "正在录制，确定停止录制并退出吗？"
            except (OSError, http.client.HTTPException, ValueError, KeyError) as error:
                print(f"{APP_NAME}: {error}", file=sys.stderr)
                message = "无法确认录制状态，退出会停止采集。确定退出吗？"
            dialog = Gtk.MessageDialog(transient_for=window, modal=True,
                                       message_type=Gtk.MessageType.QUESTION, text=message)
            dialog.add_button("继续录制", Gtk.ResponseType.CANCEL)
            dialog.add_button("停止并退出", Gtk.ResponseType.ACCEPT)
            dialog.set_default_response(Gtk.ResponseType.CANCEL)
            return self.run_dialog(dialog) != Gtk.ResponseType.ACCEPT

        def on_signal(self):
            # Gtk.Dialog.run() has its own main loop, independent of Application.quit().
            if self.dialog is not None:
                self.dialog.response(Gtk.ResponseType.CANCEL)
            if self.backend:
                self.backend.stop()
            self.quit()
            return GLib.SOURCE_REMOVE

    app = Application()
    for sig in (signal.SIGINT, signal.SIGTERM):
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, sig, app.on_signal)
    try:
        result = app.run([APP_ID])
        return 1 if app.failed else result
    finally:
        if app.backend:
            app.backend.stop()


def main():
    parser = argparse.ArgumentParser(prog="lite-data-scan", description=APP_NAME)
    parser.add_argument("--backend", type=Path)
    parser.add_argument("--config", type=Path)
    parser.add_argument("--data-dir", type=Path)
    parser.add_argument("--icon", type=Path, default=HERE / "lite-data-scan.svg")
    parser.add_argument("--port", type=int, default=0, help="0 表示自动选择空闲端口")
    parser.add_argument("--web-dir", type=Path)
    args = parser.parse_args()
    if not 0 <= args.port <= 65535:
        parser.error("--port 必须在 0 到 65535 之间")
    return run_gui(args)


if __name__ == "__main__":
    sys.exit(main())
