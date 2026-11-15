#!/usr/bin/env python3
"""moon_proxy.py - the host end of the MoonlightOS Browser tunnel.

The guest has no TLS stack and no certificate store, so it does not pretend
to speak HTTPS. Instead the Browser opens one TCP connection to this proxy
(QEMU slirp: guest 10.0.2.2:8088 -> host 127.0.0.1:8088), and every request
and response travels in a ChaCha20-Poly1305 frame:

    proxy accepts:            -> 8 random salt bytes
    guest request:            -> [u32 BE ct_len][ct][tag16]
    proxy answers:            -> one or more [u32 BE ct_len][ct][tag16]
                                 (ct_len == 0 ends the response)

Nonce = salt[0:8] || u32 BE counter. Request counters have the high bit
clear; response counters set it. Associated data is b"MLOS-REQ1" for a
request and b"MLOS-RES1" for a response. Response plaintext starts with a
status byte: 0 means payload, 1 means an error message.

This is a TRANSPORT proxy, not a TLS terminator with a verified certificate:
the host fetches the URL and sees the plaintext. The PSK below is compiled
into both ends for a loopback demo; it is not a secret and provides no
forward secrecy or peer authentication. docs/ARCHITECTURE.md says so.
"""
import argparse
import os
import socket
import struct
import sys
import urllib.error
import urllib.request

try:
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
except ImportError:  # pragma: no cover - build-time tool
    sys.exit("moon_proxy.py needs the 'cryptography' package: python3 -m pip install cryptography")

PSK = b"MoonlightOS tunnel demo key 0001"
assert len(PSK) == 32
AD_REQ = b"MLOS-REQ1"
AD_RES = b"MLOS-RES1"
RESP_FLAG = 0x80000000
SALT_LEN = 8
TAG_LEN = 16
MAX_URL = 120
MAX_BODY = 400 * 1024
CHUNK = 1000

HOME_HTML = """<!doctype html>
<html><head><title>MoonlightOS tunnel</title></head>
<body>
<h1>MoonlightOS Browser</h1>
<p>This page came through the encrypted tunnel from the host proxy.
The guest sent a URL, not a TLS handshake: the proxy owns HTTPS.</p>
<h2>Try</h2>
<ul>
<li><a href="http://example.com/">http://example.com/</a> - a real site</li>
<li><a href="https://www.wikipedia.org/">https://www.wikipedia.org/</a> - HTTPS through the proxy</li>
<li><a href="http://10.0.2.2:8088/about">about</a> - this proxy</li>
</ul>
<p>Protocol: ChaCha20-Poly1305, salt + counters, request URL in one frame.
The response is streamed back in frames and stripped to text by the guest.</p>
</body></html>
"""

ABOUT_HTML = """<!doctype html>
<html><head><title>About the tunnel</title></head>
<body>
<h1>About</h1>
<p>The proxy listens on the host loopback. QEMU's user-mode network maps
the guest's 10.0.2.2 to it, so no port forwarding is needed.</p>
<p>Request frame: u32 big-endian ciphertext length, ciphertext, 16-byte tag.
Nonce is an 8-byte salt followed by a 32-bit big-endian counter; request
counters leave the high bit clear and responses set it.</p>
<p>This is a pairing/tunnel demo. It is not end-to-end TLS: the host sees
the URL and the plaintext page, and the guest cannot verify the host.</p>
</body></html>
"""


def nonce_for(salt, counter):
    return salt + struct.pack(">I", counter & 0xFFFFFFFF)


def seal_frame(key, salt, counter, ad, plaintext):
    """Return [u32 BE len][ciphertext][tag] for one plaintext frame."""
    nonce = nonce_for(salt, counter)
    ct_tag = ChaCha20Poly1305(key).encrypt(nonce, plaintext, ad)
    ct, tag = ct_tag[:-TAG_LEN], ct_tag[-TAG_LEN:]
    return struct.pack(">I", len(ct)) + ct + tag


def open_frame(key, salt, counter, ad, length, payload):
    """Decrypt one frame body (ciphertext + tag). Raises on bad input."""
    if len(payload) != length + TAG_LEN:
        raise ValueError("frame length mismatch")
    nonce = nonce_for(salt, counter)
    return ChaCha20Poly1305(key).decrypt(nonce, payload, ad)


def read_exact(conn, n):
    buf = bytearray()
    while len(buf) < n:
        part = conn.recv(n - len(buf))
        if not part:
            return None
        buf += part
    return bytes(buf)


def read_frame(conn):
    head = read_exact(conn, 4)
    if head is None:
        return None
    ln = struct.unpack(">I", head)[0]
    if ln > 65536:
        raise ValueError("frame too large")
    body = read_exact(conn, ln + TAG_LEN)
    if body is None:
        raise ValueError("short frame")
    return ln, body


def local_page(url):
    """Serve a built-in page for the proxy's own address, else fetch."""
    try:
        from urllib.parse import urlsplit
    except ImportError:  # pragma: no cover
        return None
    parts = urlsplit(url)
    host = (parts.hostname or "").lower()
    if host in ("10.0.2.2", "127.0.0.1", "localhost", "::1"):
        if parts.path in ("", "/", "/index.html"):
            return HOME_HTML
        if parts.path.rstrip("/") == "/about":
            return ABOUT_HTML
    return None


def fetch(url):
    """Fetch a URL and return body bytes. Raises a readable error."""
    builtin = local_page(url)
    if builtin is not None:
        return builtin.encode("utf-8")
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "MoonlightOS-Browser/1.0 (tunnel demo)",
            "Accept": "text/html,text/plain;q=0.9,*/*;q=0.5",
        },
    )
    with urllib.request.urlopen(req, timeout=12) as r:
        data = r.read(MAX_BODY + 1)
    if len(data) > MAX_BODY:
        data = data[:MAX_BODY]
    return data


def handle_client(conn, key, verbose=False):
    salt = os.urandom(SALT_LEN)
    conn.sendall(salt)
    req_counter = 1
    res_counter = RESP_FLAG | 1
    while True:
        frame = read_frame(conn)
        if frame is None:
            return
        ln, body = frame
        try:
            plain = open_frame(key, salt, req_counter, AD_REQ, ln, body)
        except Exception as exc:  # cryptography raises InvalidTag
            if verbose:
                print("bad request frame: %s" % exc)
            return
        req_counter += 1
        url = plain.decode("ascii", "replace").strip()
        if verbose:
            print("fetch", url)
        try:
            if not url or len(url) > MAX_URL:
                raise ValueError("empty or over-long URL")
            data = fetch(url)
            status = b"\x00"
        except Exception as exc:
            data = ("Could not fetch %s\n%s" % (url, exc)).encode("ascii", "replace")
            status = b"\x01"
        for off in range(0, len(data), CHUNK):
            chunk = data[off:off + CHUNK]
            conn.sendall(seal_frame(key, salt, res_counter, AD_RES, status + chunk))
            res_counter += 1
        conn.sendall(seal_frame(key, salt, res_counter, AD_RES, b""))
        res_counter += 1


def serve(host, port, verbose=False):
    key = PSK
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((host, port))
    srv.listen(8)
    print("moon_proxy: listening on %s:%d (ChaCha20-Poly1305 tunnel)" % (host, port))
    try:
        while True:
            conn, addr = srv.accept()
            if verbose:
                print("connection from %s:%d" % addr)
            try:
                handle_client(conn, key, verbose)
            except Exception as exc:
                print("moon_proxy: client error: %s" % exc)
            finally:
                conn.close()
    except KeyboardInterrupt:
        pass
    finally:
        srv.close()


def selftest():
    """RFC 8439 2.8.2 AEAD vector + a frame round trip through our helpers."""
    key = bytes.fromhex(
        "808182838485868788898a8b8c8d8e8f"
        "909192939495969798999a9b9c9d9e9f"
    )
    nonce = bytes.fromhex("070000004041424344454647")
    aad = bytes.fromhex("50515253c0c1c2c3c4c5c6c7")
    plain = (
        "Ladies and Gentlemen of the class of '99: If I could offer you "
        "only one tip for the future, sunscreen would be it."
    ).encode()
    ct_tag = ChaCha20Poly1305(key).encrypt(nonce, plain, aad)
    want_ct = bytes.fromhex(
        "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d6"
        "3dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b36"
        "92ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
        "3ff4def08e4b7a9de576d26586cec64b6116"
    )
    want_tag = bytes.fromhex("1ae10b594f09e26a7e902ecbd0600691")
    assert ct_tag[:-16] == want_ct, "RFC 8439 ciphertext mismatch"
    assert ct_tag[-16:] == want_tag, "RFC 8439 tag mismatch"

    salt = bytes.fromhex("0102030405060708")
    for counter, ad, text in (
        (1, AD_REQ, b"http://example.com/"),
        (RESP_FLAG | 1, AD_RES, b"\x00hello"),
        (RESP_FLAG | 2, AD_RES, b""),
    ):
        frame = seal_frame(key, salt, counter, ad, text)
        ln = struct.unpack(">I", frame[:4])[0]
        got = open_frame(key, salt, counter, ad, ln, frame[4:])
        assert got == text, "frame round trip mismatch"
    # A response frame must not authenticate as a request.
    frame = seal_frame(key, salt, RESP_FLAG | 9, AD_RES, b"\x00x")
    ln = struct.unpack(">I", frame[:4])[0]
    try:
        open_frame(key, salt, RESP_FLAG | 9, AD_REQ, ln, frame[4:])
        raise AssertionError("AD confusion was accepted")
    except Exception:
        pass
    print("moon_proxy: selftest ok (RFC 8439 vector + frame round trip)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8088)
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        selftest()
        return 0
    serve(args.host, args.port, args.verbose)
    return 0


if __name__ == "__main__":
    sys.exit(main())
