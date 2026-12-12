#!/usr/bin/env python3
"""A fake greetd for manual greeter tests: wrong password, then right password +
an info message + a visible second prompt, then the session start. Run it, point
GREETD_SOCK at its socket, and drive end4pC-greet with wtype under a compositor.
Every request is logged; exits 0 when the expected conversation completes."""
import json
import os
import socket
import struct
import sys

sock_path = sys.argv[1] if len(sys.argv) > 1 else "/tmp/fake-greetd.sock"
try:
    os.unlink(sock_path)
except FileNotFoundError:
    pass
srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
srv.bind(sock_path)
srv.listen(1)
print("listening", sock_path, flush=True)
conn, _ = srv.accept()
f = conn.makefile("rwb")


def recv():
    head = f.read(4)
    if len(head) < 4:
        raise SystemExit("eof from greeter")
    (n,) = struct.unpack("=I", head)
    body = f.read(n)
    msg = json.loads(body)
    print("greeter>", msg, flush=True)
    return msg


def send(obj):
    body = json.dumps(obj).encode()
    f.write(struct.pack("=I", len(body)) + body)
    f.flush()
    print("fake>", obj, flush=True)


def expect(cond, what):
    if not cond:
        print("FAIL:", what, flush=True)
        sys.exit(1)


# 1: wrong password -> auth_error -> cancel
m = recv()
expect(m["type"] == "create_session" and m["username"], "create 1")
send({"type": "auth_message", "auth_message_type": "secret", "auth_message": "Password: "})
m = recv()
expect(m["type"] == "post_auth_message_response" and m["response"] == "wrong", "wrong answer")
send({"type": "error", "error_type": "auth_error", "description": "nope"})
m = recv()
expect(m["type"] == "cancel_session", "cancel after error")
send({"type": "success"})

# 2: right password, info, visible code prompt, start
m = recv()
expect(m["type"] == "create_session", "create 2")
send({"type": "auth_message", "auth_message_type": "secret", "auth_message": "Password: "})
m = recv()
expect(m["response"] == "right", "right answer")
send({"type": "auth_message", "auth_message_type": "info", "auth_message": "Hello"})
m = recv()
expect(m["response"] is None, f"info answer must be null, got {m.get('response')!r}")
send({"type": "auth_message", "auth_message_type": "visible", "auth_message": "Code: "})
m = recv()
expect(m["response"] == "123456", "code answer")
send({"type": "success"})
m = recv()
expect(m["type"] == "start_session" and m["cmd"], "start_session")
print("session cmd:", m["cmd"], "env:", m["env"], flush=True)
send({"type": "success"})
print("fake greetd: conversation complete", flush=True)
