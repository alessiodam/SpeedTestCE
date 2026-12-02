import socket
import socketserver
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

ADDRESS = "127.0.0.1"
GUEST_HOST = bytes([10, 0, 2, 2])
SERVER_LIST = b"""<?xml version="1.0" encoding="UTF-8"?>
<settings>
<servers>
<server url="http://dead.cebox.test:8081/speedtest/upload.php" lat="0" lon="0" name="Nowhere" country="CI" cc="CI" sponsor="Dead" id="1" host="dead.cebox.test:8081" />
<server url="http://speedtest.cebox.test:8080/speedtest/upload.php" lat="0" lon="0" name="Runner" country="CI" cc="CI" sponsor="CEbox" id="2" host="speedtest.cebox.test:8080" />
</servers>
</settings>
"""


def log(*parts):
    print(time.strftime("%H:%M:%S"), *parts, flush=True)


def dns_answer(query):
    end = 12
    while query[end]:
        end += query[end] + 1
    question = query[12:end + 5]
    is_a = query[end + 1:end + 3] == b"\x00\x01"
    header = query[:2] + b"\x81\x80\x00\x01" + (b"\x00\x01" if is_a else b"\x00\x00") + b"\x00\x00\x00\x00"
    answer = b"\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x3c\x00\x04" + GUEST_HOST if is_a else b""
    return header + question + answer


def serve_dns(sock):
    while True:
        query, peer = sock.recvfrom(512)
        try:
            sock.sendto(dns_answer(query), peer)
            log("dns", peer)
        except IndexError:
            log("dns: bad query", query.hex())


class ListHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/speedtest-servers-static.php":
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/xml")
        self.send_header("Content-Length", str(len(SERVER_LIST)))
        self.end_headers()
        self.wfile.write(SERVER_LIST)

    def log_message(self, fmt, *args):
        log("http", fmt % args)


class SpeedHandler(socketserver.StreamRequestHandler):
    def handle(self):
        down = up = 0
        for raw in self.rfile:
            words = raw.decode("ascii", "replace").split()
            if not words:
                continue
            if words[0] == "HI":
                self.wfile.write(b"HELLO 2.9 (2.9.0) 2026-12-02.1 CEbox\n")
            elif words[0] == "PING":
                self.wfile.write(b"PONG %d\n" % int(time.time() * 1000))
            elif words[0] == "DOWNLOAD":
                size = int(words[1])
                body = b"DOWNLOAD " + b"x" * max(size - 10, 0) + b"\n"
                self.wfile.write(body[:size])
                down += size
            elif words[0] == "UPLOAD":
                size = int(words[1])
                start = time.monotonic()
                self.rfile.read(size - len(raw))
                up += size
                self.wfile.write(b"OK %d %d\n" % (size, (time.monotonic() - start) * 1000))
            elif words[0] == "QUIT":
                break
        log("speed", self.client_address, "down", down, "up", up)


class Threaded(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


def main():
    dns = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    dns.bind((ADDRESS, 53))
    threading.Thread(target=serve_dns, args=(dns,), daemon=True).start()
    speed = Threaded((ADDRESS, 8080), SpeedHandler)
    threading.Thread(target=speed.serve_forever, daemon=True).start()
    http = HTTPServer((ADDRESS, 80), ListHandler)
    log("listening on", ADDRESS, "dns 53, http 80, speed 8080")
    http.serve_forever()


if __name__ == "__main__":
    sys.exit(main())
