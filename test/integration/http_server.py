"""Exercise the actual Lua runtime with loopback HTTP and ephemeral TLS roots."""
import contextlib
import gzip
import os
import pathlib
import ssl
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, status, data=b'', headers=()):
        self.send_response(status)
        for key, value in headers:
            self.send_header(key, value)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        if self.command != 'HEAD':
            self.wfile.write(data)

    def do_GET(self):
        if self.path == '/stall':
            # Keep the socket open until curl aborts. No sleep-based timing.
            self.connection.settimeout(12)
            self.connection.recv(1)
        elif self.path == '/gzip':
            self.reply(200, gzip.compress(b'x' * 65536), [('Content-Encoding', 'gzip')])
        elif self.path == '/unbounded':
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b'x' * 8192)
        elif self.path == '/headers':
            self.reply(200, headers=[('X-Long', 'a' * 40000)] * 2)
        elif self.path == '/redirect':
            self.reply(302, headers=[('Location', '/data')])
        elif self.path == '/data':
            if self.headers.get('If-None-Match') == '"first"':
                self.reply(304)
            else:
                self.wfile.write(b'HTTP/1.1 103 Early Hints\r\nX-Hint: early\r\n\r\n')
                self.reply(200, b'a\x00b', [('ETag', '"first"'), ('X-Repeat', 'a'), ('x-Repeat', 'b')])
        else:
            self.reply(404, b'missing')

    def do_POST(self):
        body = self.rfile.read(int(self.headers['Content-Length']))
        self.reply(201, self.command.encode() + b':' + body)

    do_PATCH = do_POST
    do_HEAD = do_GET


@contextlib.contextmanager
def server(tls=None):
    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as http:
        if tls:
            http.socket = tls.wrap_socket(http.socket, server_side=True)
        thread = threading.Thread(target=http.serve_forever, daemon=True)
        thread.start()
        try:
            yield str(http.server_port)
        finally:
            http.shutdown()
            thread.join()


def main():
    app, openssl = sys.argv[1:]
    game = pathlib.Path(__file__).resolve().parent / 'engine'
    cert = pathlib.Path.cwd() / 'localhost.pem'
    key = pathlib.Path.cwd() / 'localhost.key'
    subprocess.run([openssl, 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                    '-days', '1', '-subj', '/CN=localhost', '-addext',
                    'subjectAltName=DNS:localhost', '-keyout', key, '-out', cert],
                   check=True, stderr=subprocess.PIPE)
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(cert, key)
    key.unlink()
    with server() as http, server(tls) as https:
        env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
                   LUNA_BACKEND='blend2d', XDG_DATA_HOME=str(pathlib.Path.cwd() / 'data'),
                   no_proxy='*', NO_PROXY='*', TEST_HTTP=http, TEST_HTTPS=https)
        env.pop('SSL_CERT_FILE', None)
        for mode in ('untrusted', 'normal', 'shutdown'):
            if mode == 'normal':
                env['SSL_CERT_FILE'] = str(cert)
            result = subprocess.run([app, '--root', game, '--script', 'http.lua'],
                                    env=dict(env, TEST_MODE=mode), timeout=10,
                                    capture_output=True, text=True)
            if result.returncode or 'HTTP_OK' not in result.stdout or 'runtime error:' in result.stderr:
                raise RuntimeError(f'{mode}: {result.stdout}\n{result.stderr}')


if __name__ == '__main__':
    main()
