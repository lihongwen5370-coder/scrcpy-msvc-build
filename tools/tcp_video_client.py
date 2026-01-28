#!/usr/bin/env python3
import socket
import struct
import sys


MAGIC = 0x5343  # 'S''C'

TYPE_VIDEO_FRAME = 0x01
TYPE_META = 0x02

FLAG_KEYFRAME = 1 << 0
FLAG_CONFIG = 1 << 1
FLAG_DISCONTINUITY = 1 << 2
FLAG_EOS = 1 << 3


def recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise EOFError("socket closed")
        buf += chunk
    return bytes(buf)


def recv_header(sock: socket.socket):
    # Simple resync: scan for 'S''C'
    b0 = recv_exact(sock, 1)
    while b0 != b"S":
        b0 = recv_exact(sock, 1)
    b1 = recv_exact(sock, 1)
    while b1 != b"C":
        b0 = b1
        if b0 != b"S":
            b0 = recv_exact(sock, 1)
            continue
        b1 = recv_exact(sock, 1)

    rest = recv_exact(sock, 14)
    header = b"SC" + rest
    magic, typ, flags, pts, length = struct.unpack(">HBBQI", header)
    if magic != MAGIC:
        raise RuntimeError("bad magic after resync")
    return typ, flags, pts, length


def flags_to_str(flags: int) -> str:
    parts = []
    if flags & FLAG_KEYFRAME:
        parts.append("keyframe")
    if flags & FLAG_CONFIG:
        parts.append("config")
    if flags & FLAG_DISCONTINUITY:
        parts.append("discontinuity")
    if flags & FLAG_EOS:
        parts.append("eos")
    return "|".join(parts) if parts else "-"


def main():
    host = "127.0.0.1"
    port = 27183
    if len(sys.argv) >= 2:
        host = sys.argv[1]
    if len(sys.argv) >= 3:
        port = int(sys.argv[2])

    sock = socket.create_connection((host, port))
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    print(f"connected to {host}:{port}", flush=True)
    sys.stdout.flush()

    try:
        while True:
            typ, flags, pts, length = recv_header(sock)
            payload = recv_exact(sock, length) if length else b""

            if typ == TYPE_META:
                try:
                    text = payload.decode("utf-8", errors="replace")
                except Exception:
                    text = repr(payload)
                print(f"META pts={pts} len={length} payload={text}", flush=True)
                sys.stdout.flush()
            elif typ == TYPE_VIDEO_FRAME:
                print(
                    f"VIDEO_FRAME flags={flags_to_str(flags)} pts={pts} len={length}",
                    flush=True
                )
                sys.stdout.flush()
                if flags & FLAG_EOS:
                    break
            else:
                print(f"UNKNOWN type=0x{typ:02x} flags=0x{flags:02x} pts={pts} len={length}")
    except EOFError:
        print("socket closed")
    finally:
        sock.close()


if __name__ == "__main__":
    main()

