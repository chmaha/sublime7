#!/usr/bin/env python3
"""download_check.py <Sublime7Dev> <Vapor7.irpack> <Vapor7.irdata> <work folder>: the in-plugin download against a local server."""
import http.server, os, re, subprocess, sys, threading, time

dev, pack, data, work = [os.path.abspath(p) for p in sys.argv[1:5]]
SPEED = 250_000_000


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == '/moved':
            self.send_response(302); self.send_header('Location', '/pack'); self.send_header('Content-Length', '0'); self.end_headers(); return
        if self.path == '/none':
            self.send_error(404); return
        size = 5_000_000 if self.path == '/damaged' else os.path.getsize(pack)
        asked = re.match(r'bytes=(\d+)-', self.headers.get('Range', ''))
        at = int(asked[1]) if asked else 0
        self.send_response(206 if asked else 200)
        self.send_header('Content-Length', str(size - at))
        if asked: self.send_header('Content-Range', f'bytes {at}-{size - 1}/{size}')
        self.end_headers()
        ranges.append(at)
        cut = at + 500_000_000 if self.server.drops else size
        with open(pack, 'rb') as f:
            f.seek(at)
            try:
                while at < min(size, cut):
                    b = f.read(min(1 << 20, min(size, cut) - at)); self.wfile.write(b); at += len(b); time.sleep(len(b) / SPEED)
            except (BrokenPipeError, ConnectionResetError):
                pass

    def log_message(self, *_): pass


ranges = []
server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
server.drops = True
threading.Thread(target=server.serve_forever, daemon=True).start()


def run(name, path, *command, **more):
    home = f'{work}/{name}'; os.makedirs(home)
    env = {**os.environ, 'HOME': home, 'XDG_DATA_HOME': home + '/share', 'XDG_CONFIG_HOME': home + '/config', 'SUBLIME7_PACK_TARGET': home + '/new folder/Vapor7.irpack',
           'SUBLIME7_PACK_URL': f'http://127.0.0.1:{server.server_port}/{path}', **more}
    r = subprocess.run([dev, *command], env=env, cwd=home, capture_output=True, text=True, timeout=300)
    print(f'--- {name}\n{r.stdout}{r.stderr if r.returncode else ""}', end='', flush=True)
    return r.returncode != 0


bad = run('start', 'moved', 'download', '--out', work + '/pictures', SUBLIME7_VAPOR='off')
print('asked for', ranges)
bad |= len(ranges) < 3 or ranges[0] != 0 or not all(ranges[1:]); ranges.clear()
server.drops = False
bad |= run('data', 'pack', 'download', '--out', work + '/pictures', SUBLIME7_VAPOR=data)
print('asked for', ranges)
bad |= run('damaged', 'damaged', 'download-fails')
bad |= run('missing', 'none', 'download-fails')
bad |= run('finds', 'none', 'finds', pack)
print('all passed' if not bad else 'FAILED')
sys.exit(bad)
