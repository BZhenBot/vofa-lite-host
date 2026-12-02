"""Real HTTP, persistence, DEMO and POSIX pseudo-terminal contract tests."""
import csv
import datetime
import http.client
import json
import math
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

binary, web = map(lambda p: str(Path(p).resolve()), sys.argv[1:3])
standalone = sys.argv[3:] == ["--standalone"]


def wait_for(fn, timeout=4):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = fn()
        if result:
            return result
        time.sleep(.02)
    raise AssertionError('Timed out')


with tempfile.TemporaryDirectory(prefix='http-test-', dir=None if standalone else Path.cwd()) as temp:
    root = Path(temp)
    try:
        with socket.socket() as probe:
            probe.bind(('127.0.0.1', 0))
            port = probe.getsockname()[1]
    except PermissionError as error:
        print('SKIP: sandbox forbids local sockets:', error)
        sys.exit(77)
    process = None

    def request(path, body=None, method=None, raw=False):
        connection = http.client.HTTPConnection('127.0.0.1', port, timeout=4)
        data = body if raw else (json.dumps(body) if body is not None else None)
        connection.request(method or ('POST' if body is not None else 'GET'), path, data,
                           {'Content-Type': 'application/json'})
        response = connection.getresponse()
        content = response.read()
        headers = dict(response.getheaders())
        status = response.status
        connection.close()
        if path.startswith('/api/'):
            assert headers['Content-Type'] == 'application/json; charset=utf-8'
            assert headers['Cache-Control'] == 'no-store'
            content = json.loads(content, parse_constant=lambda s: (_ for _ in ()).throw(AssertionError(s)))
        return status, content

    def api(path, body=None):
        status, data = request('/api/' + path, body)
        assert status == 200 and data['ok'], (status, data)
        return data

    def start(executable=binary, web_dir=None, cwd=root):
        global process
        args = [executable, '--host', '127.0.0.1', '--port', str(port), '--no-browser']
        if web_dir is not None:
            args += ['--web-dir', web_dir]
        process = subprocess.Popen(args, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        def ready():
            if process.poll() is not None:
                raise AssertionError(process.communicate())
            try:
                return api('config')
            except OSError:
                return None
        wait_for(ready)

    def stop():
        process.terminate()
        try:
            process.wait(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
        if os.name != 'nt':
            assert process.returncode == 0, process.communicate()

    def check_assets():
        for path, filename in [('/', 'index.html'), ('/index.html', 'index.html'),
                               ('/app.css', 'app.css'), ('/app.js', 'app.js')]:
            status, content = request(path)
            assert status == 200 and content == (Path(web)/filename).read_bytes()
    try:
        if standalone:
            # Isolate the executable from both the source tree and the working directory.
            installed = root / Path(binary).name
            shutil.copy2(binary, installed)
            empty = root / 'empty'
            empty.mkdir()
            start(str(installed), None, empty)
            check_assets()
            stop()
            sys.exit(0)

        override = root / 'web-override'
        shutil.copytree(web, override)
        start(web_dir=str(override))
        check_assets()
        replacement = b'// local override\r\n'
        (override / 'app.js').write_bytes(replacement)
        assert request('/app.js') == (200, replacement)
        (override / 'app.css').unlink()
        assert request('/app.css')[0] == 404
        assert request('/../docs/API_SPEC.md')[0] == 404
        assert request('/%2e%2e/config.json')[0] == 404
        assert api('ports')['ports'][0]['device'] == 'DEMO'
        assert not api('state')['connected']
        for bad in ['{', '[]', '{"baudrate":0}', '{"protocol":"unknown"}', '{"port":""}',
                    '{"baudrate":1.5}', '{"filename_prefix":"../"}', '{"save_dir":false}']:
            status, data = request('/api/config', bad, 'POST', True)
            assert status == 400 and not data['ok']
        recordings = root/'records'
        api('config', {'save_dir': str(recordings), 'filename_prefix': 'test-', 'channel_preset': 'srt_balance'})
        preview = api('preview-filename')
        assert preview['filename'] == 'test-' + datetime.date.today().isoformat() + '.csv'
        Path(preview['full_path']).write_text('existing')
        assert api('preview-filename')['filename'].endswith('_001.csv')
        assert request('/api/preview-filename?custom_name=..%2Fescape')[0] == 400
        for protocol in ['justfloat', 'firewater']:
            # Recording before connection must defer header creation until the first frame.
            recording = api('record/start', {'custom_name': protocol, 'channel_names': ['dt,seconds', 'vx"speed']})
            assert request('/api/record/start', {})[0] == 400
            api('connect', {'port': 'DEMO', 'baudrate': 921600, 'protocol': protocol})
            assert request('/api/connect', {'port': 'DEMO'})[0] == 400
            state = wait_for(lambda: (lambda s: s if s['stats']['total_frames'] >= 15 else None)(api('state')))
            assert state['connected'] and state['stats']['channel_count'] == 11
            assert len(state['latest']['values']) == 11 and state['stats']['bad_frames'] == 0
            stopped = api('record/stop', {})
            assert stopped['frames_written'] >= 15
            assert stopped['bytes_written'] == Path(recording['file_path']).stat().st_size
            with open(recording['file_path'], newline='') as f:
                rows = list(csv.reader(f))
            assert rows[0][:5] == ['frame', 'elapsed_s', 'time_local', 'dt,seconds', 'vx"speed']
            assert len(rows) == stopped['frames_written'] + 1 and len(rows[1]) == 14
            assert rows[1][0] == '1' and len(rows[1][1].split('.')[1]) == 6
            assert Path(api('record/start', {'custom_name': protocol})['file_path']).stem.endswith('_001')
            api('disconnect', {})
            assert not api('state')['recording'] and not api('state')['connected']
        # Actual serial reads, fragmented binary, malformed frames, nonfinite and varying widths.
        if os.name == 'posix':
            import pty
            master, slave = pty.openpty()
            try:
                device = os.ttyname(slave)
                api('connect', {'port': device, 'baudrate': 123456, 'protocol': 'justfloat'})
                recording = api('record/start', {'custom_name': 'serial'})
                os.write(master, b'x' + b'\0\0\x80\x7f')
                frame = struct.pack('<fff', 1.5, math.nan, -math.inf) + b'\0\0\x80\x7f'
                for byte in frame:
                    os.write(master, bytes([byte]))
                wait_for(lambda: api('state')['stats']['total_frames'] == 1)
                state = api('state')
                assert state['latest']['values'] == [1.5, None, None]
                assert state['stats']['bad_frames'] == 1
                os.write(master, struct.pack('<f', 2.0) + b'\0\0\x80\x7f')
                wait_for(lambda: api('state')['stats']['total_frames'] == 2)
                api('record/stop', {})
                with open(recording['file_path'], newline='') as f:
                    rows = list(csv.reader(f))
                assert rows[1][3:] == ['1.5', '', ''] and rows[2][3:] == ['2']
                api('disconnect', {})
                api('connect', {'port': device, 'baudrate': 115200, 'protocol': 'firewater'})
                os.write(master, b'bad\nsamples:1,2\r\n')
                wait_for(lambda: api('state')['stats']['total_frames'] == 1)
                assert api('state')['stats']['bad_frames'] == 1
                os.close(master)
                master = None
                wait_for(lambda: not api('state')['connected'])
                assert api('state')['last_error']
                api('disconnect', {})
            finally:
                if master is not None:
                    os.close(master)
                os.close(slave)
        assert request('/api/connect', {'port': str(root/'missing'), 'baudrate': 9600})[0] == 400
        api('disconnect', {})
        stop()
        start(web_dir=str(override))
        config = api('config')['config']
        assert config['filename_prefix'] == 'test-' and config['save_dir'] == str(recordings)
        assert Path(preview['full_path']).read_text() == 'existing'
        # Shutdown must finish an active recording as well.
        api('connect', {'port': 'DEMO', 'protocol': 'justfloat'})
        active = api('record/start', {'custom_name': 'shutdown'})
        wait_for(lambda: api('state')['record_frames'] >= 3)
        if os.name == 'nt':
            # Popen.terminate uses TerminateProcess; it cannot exercise graceful shutdown.
            api('record/stop', {})
        stop()
        assert len(Path(active['file_path']).read_text().splitlines()) >= 4
        print('HTTP integration tests passed')
    finally:
        if process is not None and process.poll() is None:
            stop()
