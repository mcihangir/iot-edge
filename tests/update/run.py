# SPDX-License-Identifier: Apache-2.0
"""Linux loopback HTTP and FTP peers with simulated H563 flash, clock and MCUboot."""
import errno
import hashlib
import os
from pathlib import Path
import socket
import socketserver
import struct
import subprocess
import tempfile
import threading
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa

here = Path(__file__).resolve().parent
root = here.parents[1]
payload = bytes(range(256)) * 1828 + b"trailer boundary"
body = struct.pack("<IIHHII", 0x96f3b83d, 0, 1024, 0, len(payload), 0) + bytes([0, 4])
body = body.ljust(1024, b"\0") + payload
key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
pss = padding.PSS(mgf=padding.MGF1(hashes.SHA256()), salt_length=32)
signature = key.sign(body, pss, hashes.SHA256())
key.public_key().verify(signature, body, pss, hashes.SHA256())
pub = key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.PKCS1)
tlvs = struct.pack("<HH", 0x10, 32) + hashlib.sha256(body).digest()
tlvs += struct.pack("<HH", 1, 32) + hashlib.sha256(pub).digest()
tlvs += struct.pack("<HH", 0x20, 256) + signature
image = body + struct.pack("<HH", 0x6907, 4 + len(tlvs)) + tlvs

# Optionally exercise an actual unpadded board image for the successful paths.
board_image = os.environ.get("IOT_EDGE_SIGNED_BIN")
success = Path(board_image).read_bytes() if board_image else image

class Peer(socketserver.StreamRequestHandler):
    def handle(self):
        try:
            if self.server.ftp:
                self.ftp()
            else:
                self.http()
        except (ConnectionError, TimeoutError):
            pass

    def http(self):
        request = self.rfile.readline()
        if not request:
            return
        path = request.split()[1][1:].decode()
        while self.rfile.readline() not in (b"\r\n", b""):
            pass
        if path in ("404", "403", "500") or (path == "recover" and self.server.failed < 2):
            self.server.failed += path == "recover"
            code = "503" if path == "recover" else path
            self.wfile.write(f"HTTP/1.1 {code} Error\r\n\r\n".encode())
            return
        data = bytearray(success if path in ("good", "recover", "restart") else image)
        if path == "corrupt":
            data[3333] ^= 1
        if path in ("same", "older"):
            data[21] = 2 if path == "same" else 1
        if path == "magic":
            data[0] ^= 1
        if path == "tlv":
            data[-260] = 1
        if path == "protected":
            data[10:12] = b"\xff\xff"
        if path == "short" or (path == "restart" and not self.server.interrupted):
            self.server.interrupted = True
            data = data[:32000]
        size = 990000 if path == "oversize" else (len(success) if path in ("good", "recover", "restart") else len(image))
        extra = {"duplicate": "Content-Length: 12\r\n", "chunked": "Transfer-Encoding: chunked\r\n"}.get(path, "")
        self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Len")
        self.wfile.write(f"gth: {size}\r\n{extra}\r\n".encode() + data[:13])
        for i in range(13, len(data), 733):
            self.wfile.write(data[i:i+733])

    def ftp(self):
        def send(s):
            self.wfile.write((s + "\r\n").encode())
        send("220-Local test\r\n220 Ready")
        for cmd, reply in [(b"USER anonymous", "331 Password"), (b"PASS iot-edge@example.invalid", "230 OK"), (b"TYPE I", "200 Binary")]:
            assert self.rfile.readline().strip() == cmd
            send(reply)
        path = self.rfile.readline().strip().split()[1]
        if path == b"/missing":
            send("550 Missing")
            return
        send(f"213 {len(success)}")
        assert self.rfile.readline() == b"PASV\r\n"
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            sock.listen()
            sock.settimeout(3)
            port = sock.getsockname()[1]
            send(f"227 Passive (192,0,2,1,{port//256},{port%256})")
            conn, _ = sock.accept()
            with conn:
                assert self.rfile.readline().strip() == b"RETR " + path
                send("150 Opening")
                conn.sendall(success)
            send("426 Aborted" if path == b"/abort" else "226 Done")

class Server(socketserver.ThreadingTCPServer):
    daemon_threads = True
    failed = 0
    interrupted = False

with tempfile.TemporaryDirectory() as tmp:
    for h in ("zephyr/dfu/mcuboot zephyr/types zephyr/storage/flash_map zephyr/sys/atomic "
              "zephyr/sys/reboot zephyr/shell/shell bootutil/bootutil_public zephyr/net/socket "
              "zephyr/kernel zephyr/settings/settings zephyr/sys/fdtable zephyr/sys/byteorder zephyr/logging/log").split():
        p = Path(tmp, h + ".h")
        p.parent.mkdir(exist_ok=True, parents=True)
        p.touch()
    # SHA padding boundaries and all possible final block lengths.
    with Path(tmp, "known.inc").open("w") as output:
        for n in range(129):
            print("{" + ",".join(map(str, hashlib.sha256(bytes(range(n))).digest())) + "},", file=output)
    exe = Path(tmp, "check")
    binary = Path(tmp, "image.bin")
    binary.write_bytes(success)
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-no-pie",
                    "-fsanitize=address,undefined", "-I", tmp, "-I", root/"include", "-I", root/"src",
                    here/"checks.c", "-o", exe], check=True)
    for scheme, cases in [
        ("http", [("good",1,0), ("same",1,errno.EALREADY), ("older",1,errno.EPERM), ("nvs",1,errno.EIO), ("restart",2,0), ("protected",1,errno.EBADMSG), ("recover",3,0), ("short",3,errno.ECONNRESET),
                  ("404",1,errno.ENOENT), ("403",1,errno.EACCES), ("500",3,errno.EAGAIN),
                  ("magic",1,errno.EBADMSG), ("corrupt",1,errno.EBADMSG), ("tlv",1,errno.EBADMSG),
                  ("chunked",1,errno.ENOTSUP), ("duplicate",1,errno.EPROTO), ("oversize",1,errno.EFBIG),
                  ("offline",3,errno.ENETDOWN), ("refused",3,errno.ECONNREFUSED),
                  ("dns",3,errno.EHOSTUNREACH), ("deadline",1,errno.ETIMEDOUT), ("timeout",3,errno.ETIMEDOUT),
                  ("route",3,errno.ENETDOWN), ("flash",1,errno.EIO), ("readback",1,errno.EIO)]),
        ("ftp", [("passive",1,0), ("missing",1,errno.ENOENT), ("abort",3,errno.EAGAIN)])]:
        with Server(("127.0.0.1",0), Peer) as server:
            server.ftp = scheme == "ftp"
            threading.Thread(target=server.serve_forever,daemon=True).start()
            for case,count,error in cases:
                url = f"{scheme}://localhost:{server.server_address[1]}/{case}"
                subprocess.run([exe,case,url,str(count),str(-error),binary],check=True,timeout=10,
                               env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="halt_on_error=1"))
            server.shutdown()
print("PASS HTTP/FTP loopback, staging, rollback guards, retry and error paths")
