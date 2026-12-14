"""Headless Linux desktop installation and real backend lifecycle tests."""
import csv
import http.client
import importlib.util
import io
import json
import os
from pathlib import Path
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from unittest.mock import Mock, mock_open, patch
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
BINARY = Path(sys.argv[1]).resolve()
SCRIPT = ROOT / "desktop/lite-data-scan-app.py"
INSTALLER = ROOT / "scripts/install-linux-app.sh"


def load_launcher(script):
    spec = importlib.util.spec_from_file_location("launcher", script)
    module = importlib.util.module_from_spec(spec)
    with patch.dict(sys.modules, {"gi": None}):
        spec.loader.exec_module(module)
    return module


def check_missing_webkit(app):
    gi = Mock()
    repository = Mock()
    gtk = repository.Gtk
    gtk.init_check.return_value = (True, [])

    def require_version(name, version):
        if name == "WebKit2":
            raise ValueError("WebKit2 typelib missing")

    gi.require_version.side_effect = require_version
    with patch.dict(sys.modules, {"gi": gi, "gi.repository": repository}), \
            patch.object(shutil, "which", return_value=None), \
            patch.object(sys, "stderr", new_callable=io.StringIO) as stderr:
        assert app.run_gui(None) == 1
    gtk.init_check.assert_called_once()
    dialog = gtk.MessageDialog.return_value
    detail = dialog.format_secondary_text.call_args[0][0]
    assert "WebKit2 4.1" in detail and "typelib missing" in detail
    assert detail in stderr.getvalue()
    dialog.run.assert_called_once()
    dialog.destroy.assert_called_once()


def check_icon(icon):
    svg = ET.parse(icon).getroot()
    assert svg.tag == "{http://www.w3.org/2000/svg}svg"
    assert svg.get("width") == svg.get("height") == "128"
    if Path("/usr/bin/python3").exists():
        subprocess.run(["/usr/bin/python3", "-c", """
import sys
try:
    import gi
    gi.require_version("Rsvg", "2.0")
    from gi.repository import Rsvg
except (ImportError, ValueError):
    print("librsvg bindings unavailable, checked SVG XML only")
else:
    pixbuf = Rsvg.Handle.new_from_file(sys.argv[1]).get_pixbuf()
    assert (pixbuf.get_width(), pixbuf.get_height()) == (128, 128)
""", icon], check=True)


def check_install(root, config):
    prefix = root / "100% installed"
    desktop = root / "Desktop"
    seed = root / "seed.json"
    seed.write_text('{"port":"DEMO"}')
    options = ["--prefix", prefix, "--desktop-dir", desktop]
    subprocess.run([INSTALLER, *options, "--prebuilt", BINARY, "--seed-config", seed], check=True)
    lib = prefix / "lib/lite-data-scan"
    launcher = prefix / "bin/lite-data-scan"
    icon = prefix / "share/icons/hicolor/scalable/apps/lite-data-scan.svg"
    entry = prefix / "share/applications/lite-data-scan.desktop"
    shortcut = desktop / "Lite Data Scan.desktop"
    installed = [lib / BINARY.name, lib / SCRIPT.name, lib / icon.name, launcher, icon, entry, shortcut]
    for path in installed:
        assert path.is_file() and not path.is_symlink(), path
    for path in [lib / BINARY.name, lib / SCRIPT.name, launcher, shortcut]:
        assert path.stat().st_mode & 0o777 == 0o755, path
    assert config.read_bytes() == seed.read_bytes()
    assert icon.read_bytes() == (lib / icon.name).read_bytes()
    check_icon(icon)
    assert (lib / SCRIPT.name).read_bytes() == SCRIPT.read_bytes()
    assert load_launcher(lib / SCRIPT.name).find_backend() == lib / BINARY.name
    assert shlex.split(launcher.read_text(), comments=True) == [
        "exec", "/usr/bin/python3", str(lib / SCRIPT.name), "$@"]
    if Path("/usr/bin/python3").exists():
        subprocess.run([launcher, "--help"], check=True, stdout=subprocess.DEVNULL)
    assert shortcut.read_bytes() == entry.read_bytes()
    fields = entry.read_text().splitlines()
    # Exec has both desktop string escaping and quoted command escaping.
    escapes = str.maketrans({"%": "%%", "\\": "\\" * 4, '"': '\\\\"', "$": r"\\$", "`": r"\\`"})
    expected_exec = str(launcher).translate(escapes)
    expected_icon = str(icon).replace("\\", "\\\\")
    assert sorted(fields) == sorted([
        "[Desktop Entry]", "Type=Application", "Name=Lite Data Scan",
        "StartupWMClass=org.litedatascan.app", f'Exec="{expected_exec}"', f"Icon={expected_icon}",
        "Terminal=false", "Categories=Utility;Development;Electronics;", "StartupNotify=true",
    ]), fields
    if shutil.which("desktop-file-validate"):
        subprocess.run(["desktop-file-validate", entry, shortcut], check=True)

    # Reinstall from a release layout without the source tree or a build step.
    release = root / "release"
    for source in [INSTALLER, SCRIPT, SCRIPT.with_name(icon.name)]:
        target = release / source.relative_to(ROOT)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
    shutil.copy2(BINARY, release / BINARY.name)
    shortcut.unlink()
    seed.write_text('{"port":"different"}')
    subprocess.run([release / "scripts" / INSTALLER.name, *options, "--no-desktop",
                    "--seed-config", seed], check=True)
    assert not shortcut.exists()
    assert json.loads(config.read_text()) == {"port": "DEMO"}
    subprocess.run([INSTALLER, *options, "--prebuilt", BINARY], check=True)
    assert shortcut.exists()
    subprocess.run([INSTALLER, *options, "--uninstall"], check=True)
    for path in installed:
        assert not path.exists(), path
    assert json.loads(config.read_text()) == {"port": "DEMO"}


def request(port, path, body=None):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=2)
    try:
        if body is None:
            connection.request("GET", path)
        else:
            connection.request("POST", path, json.dumps(body), {"Content-Type": "application/json"})
        response = connection.getresponse()
        content = response.read()
        assert response.status == 200, content
        return json.loads(content) if path.startswith("/api/") else content.decode()
    finally:
        connection.close()


def check_start_failure(app, root):
    # --web-dir is checked before the backend opens a socket.
    controller = app.BackendController(BINARY, port=8765, web_dir=root / "missing")
    try:
        controller.start()
    except RuntimeError as error:
        assert "Cannot find web directory" in str(error), error
        assert controller.process.returncode == 1
    else:
        raise AssertionError("backend accepted a missing web directory")
    finally:
        controller.stop()


def check_listener_ownership(app):
    # Exercise the Linux socket table check even when the sandbox denies bind().
    address = "0100007F" if sys.byteorder == "little" else "7F000001"
    table = (f"0: {address}:1F90 00000000:0000 0A 0:0 00:0 0 1000 0 12345\n"
             f"1: {address}:1F91 00000000:0000 0A 0:0 00:0 0 1000 0 67890\n")
    controller = app.BackendController(BINARY)
    controller.port = 8080
    controller.process = Mock(pid=42)
    controller.process.poll.return_value = None
    with patch.object(Path, "iterdir", return_value=[Path("/proc/42/fd/3")]), \
            patch.object(os, "readlink", side_effect=["socket:[67890]", "socket:[12345]"]) as link, \
            patch("builtins.open", mock_open(read_data=table)), \
            patch.object(app, "_get_api", return_value={"ok": True}) as get_api:
        assert controller._wait_ready()
        assert link.call_count == 2
        get_api.assert_called_once()
        assert get_api.call_args[0][:2] == (8080, "/api/config")


def check_port_collision(app, root):
    try:
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            probe.listen()
            with socket.create_connection(probe.getsockname(), timeout=1):
                pass
    except PermissionError as error:
        print("SKIP: sandbox forbids local sockets:", error)
        sys.exit(77)

    # A second real backend already serves valid JSON while the child is
    # still initializing. exec preserves the PID when it finally tries bind().
    delayed = root / "delayed-backend"
    delayed.write_text(f'#!/bin/sh\nsleep 0.3\nexec {shlex.quote(str(BINARY))} "$@"\n')
    delayed.chmod(0o755)
    other = app.BackendController(BINARY, root / "other.json", root / "other")
    try:
        other.start()
        busy = other.port
        assert request(busy, "/api/config")["ok"]
        fixed = app.BackendController(delayed, port=busy)
        try:
            fixed.start()
        except RuntimeError as error:
            assert "Cannot bind/listen" in str(error), error
        else:
            raise AssertionError("backend accepted occupied fixed port")
        finally:
            fixed.stop()

        controller = app.BackendController(delayed)
        try:
            with patch.object(app, "pick_free_port", side_effect=[busy, app.pick_free_port()]):
                url = controller.start()
            port = controller.port
            assert port and port != busy and url == f"http://127.0.0.1:{port}/"
            assert request(port, "/api/config")["ok"]
        finally:
            controller.stop()
    finally:
        other.stop()


def check_backend(app, config, data):
    controller = app.BackendController(BINARY, config, data)
    try:
        controller.start()
        port = controller.port
        assert request(port, "/api/config")["config"]["save_dir"] == str(data / "recordings")
        assert "<h1>Lite Data Scan</h1>" in request(port, "/")
        assert not app.is_recording(port)
        request(port, "/api/connect", {"port": "DEMO"})
        assert json.loads(config.read_text())["port"] == "DEMO"
        request(port, "/api/record/start", {"custom_name": "first"})
        assert app.is_recording(port)
        request(port, "/api/record/stop", {})
        assert not app.is_recording(port)
        active = request(port, "/api/record/start", {"custom_name": "shutdown"})
        deadline = time.monotonic() + 4
        while app.query_state(port)["record_frames"] < 3:
            assert time.monotonic() < deadline, "no DEMO frames"
            time.sleep(0.02)
    finally:
        controller.stop()
        controller.stop()
    assert controller.process.returncode == 0
    recording = Path(active["file_path"])
    assert recording.parent == data / "recordings"
    with recording.open(newline="") as stream:
        rows = list(csv.reader(stream))
    assert rows[0][:3] == ["frame", "elapsed_s", "time_local"]
    assert len(rows) >= 4 and all(len(row) == 14 for row in rows[1:])


sys.dont_write_bytecode = True
for key in ("DISPLAY", "WAYLAND_DISPLAY", "LITE_DATA_SCAN_BIN", "XDG_CONFIG_HOME", "XDG_DATA_HOME"):
    os.environ.pop(key, None)
with tempfile.TemporaryDirectory(dir=Path.cwd()) as directory:
    root = Path(directory)
    os.environ.update(HOME=str(root), XDG_CACHE_HOME=str(root / "cache"), GIO_USE_VFS="local")
    app = load_launcher(SCRIPT)
    check_missing_webkit(app)
    assert app.resolve_paths() == (root / ".config/lite-data-scan/config.json",
                                   root / ".local/share/lite-data-scan")
    with patch.dict(os.environ, LITE_DATA_SCAN_BIN=sys.executable):
        assert app.find_backend() == Path(sys.executable)
        assert app.find_backend(BINARY) == BINARY

    os.environ["XDG_CONFIG_HOME"] = str(root / "installer-config")
    check_install(root, app.resolve_paths()[0])
    os.environ.update(XDG_CONFIG_HOME=str(root / "config"), XDG_DATA_HOME=str(root / "data"))
    config, data = app.resolve_paths()
    assert config == root / "config/lite-data-scan/config.json"
    assert data == root / "data/lite-data-scan"
    assert not config.exists()
    check_start_failure(app, root)
    check_listener_ownership(app)
    check_port_collision(app, root)
    check_backend(app, config, data)
    print("Desktop launcher tests passed")
