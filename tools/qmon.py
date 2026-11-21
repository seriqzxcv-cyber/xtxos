#!/usr/bin/env python3
"""Send human-monitor commands to a QEMU instance over a unix socket."""
import socket
import sys
import time


def main():
    if len(sys.argv) < 3:
        sys.exit("usage: qmon.py <monitor.sock> <command> [command...]")
    path, commands = sys.argv[1], sys.argv[2:]

    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(2.0)
    s.connect(path)
    time.sleep(0.05)
    try:
        s.recv(65536)
    except socket.timeout:
        pass

    for cmd in commands:
        s.sendall((cmd + "\n").encode())
        time.sleep(0.2)
        try:
            while True:
                data = s.recv(65536)
                if not data:
                    break
                sys.stdout.write(data.decode(errors="replace"))
                if len(data) < 65536:
                    break
        except socket.timeout:
            pass
    s.close()


if __name__ == "__main__":
    main()
