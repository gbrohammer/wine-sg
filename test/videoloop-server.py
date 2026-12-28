# videoloop-server.py DIR PORTFILE: an HLS clip whose segments are byte ranges of one file, at /MODE/v.m3u8:
#   ok     served whole
#   cut    the first connection for the pictures breaks half way
#   twice  it breaks, and so does the next one, further on
#   down   it breaks, then the server refuses for five seconds
import http.server, os, re, sys, time
state = {}
class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *args): pass
    def do_GET(self):
        mode, name = self.path.strip('/').split('/')
        data = open(os.path.join(sys.argv[1], os.path.basename(name)), 'rb').read()
        first, last = 0, len(data) - 1
        m = re.match(r'bytes=(\d+)-(\d*)', self.headers.get('Range') or '')
        if m: first, last = int(m[1]), min(int(m[2] or last), last)
        end = last + 1
        if name.endswith('.m4s') and first:
            cuts = {'cut': [0.5], 'twice': [0.45, 0.8], 'down': [0.5]}.get(mode, [])
            count, broken = state.get(mode, (0, 0))
            if mode == 'down' and count and time.time() < broken + 5:
                self.send_response(503); self.send_header('Content-Length', '0'); self.end_headers(); return
            if count < len(cuts) and last >= len(data) * cuts[count]:
                end = max(first, int(len(data) * cuts[count]))
                state[mode] = (count + 1, time.time())
        self.send_response(206 if m else 200)
        self.send_header('Content-Length', str(last + 1 - first))
        if m: self.send_header('Content-Range', f'bytes {first}-{last}/{len(data)}')
        self.end_headers()
        self.wfile.write(data[first:end])
        if end <= last: self.close_connection = True
server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
with open(sys.argv[2] + '.new', 'w') as f: f.write(str(server.server_port))
os.rename(sys.argv[2] + '.new', sys.argv[2])
server.serve_forever()
