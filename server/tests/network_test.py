"""Round-trip tests against the actual NihonQuiz TLS server on loopback."""

import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import socket
import ssl
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
import unittest


SERVER_DIR = Path(__file__).resolve().parents[1]
BINARY = SERVER_DIR / "build" / "nihonquiz-server"
HELLO = {"client_name": "T04 test", "client_version": "1"}


def make_frame(request_id, action, payload=None, version=1):
    data = json.dumps({
        "version": version, "type": "request", "request_id": request_id,
        "action": action, "payload": {} if payload is None else payload,
    }).encode()
    return struct.pack(">I", len(data)) + data


def receive_exact(peer, size):
    output = bytearray()
    while len(output) < size:
        data = peer.recv(size - len(output))
        if not data:
            raise EOFError("Connection closed before the response was complete")
        output.extend(data)
    return output


def receive_frame(peer):
    size, = struct.unpack(">I", receive_exact(peer, 4))
    assert 0 < size <= 1048576, size
    return json.loads(receive_exact(peer, size))


class NetworkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        workspace = TemporaryDirectory(prefix="nihonquiz-t04-")
        cls.addClassCleanup(workspace.cleanup)
        directory = Path(workspace.name)
        certificate, private_key = directory / "cert.pem", directory / "key.pem"
        database, cls.log = directory / "db.sqlite", directory / "server.log"
        subprocess.run([sys.executable, SERVER_DIR / "sql" / "init_db.py", database],
                       check=True, capture_output=True)
        subprocess.run([
            "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
            "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
            "-out", certificate, "-keyout", private_key,
        ], check=True, capture_output=True)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            cls.port = reservation.getsockname()[1]
        cls.command = [
            BINARY, "--db", database, "--log", cls.log, "--host", "127.0.0.1",
            "--port", str(cls.port), "--tls-cert", certificate, "--tls-key", private_key,
            "--max-clients", "2",
        ]
        cls.process = subprocess.Popen(cls.command)
        cls.addClassCleanup(cls.stop_server)
        cls.context = ssl.create_default_context(cafile=str(certificate))
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            if cls.process.poll() is not None:
                raise RuntimeError(f"Server exited during startup: {cls.process.returncode}")
            if cls.log.exists() and '"server_listening"' in cls.log.read_text():
                return
            time.sleep(0.02)
        raise TimeoutError("Server did not start")

    @classmethod
    def stop_server(cls):
        if cls.process.poll() is None:
            cls.process.terminate()
        try:
            code = cls.process.wait(timeout=4)
        except subprocess.TimeoutExpired:
            cls.process.kill()
            cls.process.wait()
            raise
        if code != 0 or '"server_stopped"' not in cls.log.read_text():
            raise AssertionError("Server did not shut down cleanly")

    @contextmanager
    def client(self, host="localhost", context=None):
        with socket.create_connection(("127.0.0.1", self.port), timeout=3) as transport:
            with (context or self.context).wrap_socket(transport, server_hostname=host) as peer:
                yield peer

    def assert_reply(self, peer, request_id, action, failure=None):
        reply = receive_frame(peer)
        self.assertEqual((reply["version"], reply["type"], reply["request_id"], reply["action"]),
                         (1, "response", request_id, action))
        self.assertGreater(reply["server_time"], 0)
        self.assertEqual(reply["ok"], failure is None)
        if failure is not None:
            self.assertEqual(reply["error"]["code"], failure)
        return reply

    def assert_closed(self, peer):
        try:
            self.assertEqual(peer.recv(1), b"")
        except (ConnectionResetError, ssl.SSLEOFError):
            pass

    def test_split_frame_coalesced_frames_and_router(self):
        with self.client() as peer:
            peer.sendall(make_frame("early", "PING"))
            self.assert_reply(peer, "early", "PING", "HANDSHAKE_REQUIRED")
            peer.sendall(make_frame("early-bad-payload", "GET_EXAM") + make_frame("bad-hello", "HELLO"))
            self.assert_reply(peer, "early-bad-payload", "GET_EXAM", "HANDSHAKE_REQUIRED")
            self.assert_reply(peer, "bad-hello", "HELLO", "INVALID_PAYLOAD")
            hello = make_frame("hello", "HELLO", HELLO)
            peer.sendall(hello[:2])
            peer.sendall(hello[2:19])
            peer.sendall(hello[19:] + make_frame("ping-1", "PING") + make_frame("ping-2", "PING"))
            handshake = self.assert_reply(peer, "hello", "HELLO")
            self.assertEqual(handshake["payload"], {
                "protocol_version": 1, "max_frame_bytes": 1048576,
                "heartbeat_interval_seconds": 20, "idle_timeout_seconds": 60,
            })
            self.assertEqual(self.assert_reply(peer, "ping-1", "PING")["payload"], {})
            self.assert_reply(peer, "ping-2", "PING")
            peer.sendall(make_frame("repeat", "HELLO", HELLO)
                         + make_frame("unknown", "UNLISTED_ACTION")
                         + make_frame("restricted", "GET_EXAM"))
            self.assert_reply(peer, "repeat", "HELLO", "INVALID_STATE")
            self.assert_reply(peer, "unknown", "UNLISTED_ACTION", "UNKNOWN_ACTION")
            self.assert_reply(peer, "restricted", "GET_EXAM", "AUTH_REQUIRED")

    def test_protocol_version_error_is_sent_before_close(self):
        with self.client() as peer:
            peer.sendall(make_frame("old", "HELLO", HELLO, version=2) + make_frame("late", "PING"))
            self.assert_reply(peer, "old", "HELLO", "UNSUPPORTED_VERSION")
            self.assert_closed(peer)

    def test_duplicate_id_closes_connection(self):
        with self.client() as peer:
            peer.sendall(make_frame("same", "HELLO", HELLO))
            self.assert_reply(peer, "same", "HELLO")
            peer.sendall(make_frame("same", "PING"))
            self.assert_closed(peer)

    def test_peer_disconnect_mid_frame_does_not_affect_another_client(self):
        with self.client() as other:
            other.sendall(make_frame("hello", "HELLO", HELLO))
            self.assert_reply(other, "hello", "HELLO")
            with self.client() as interrupted:
                interrupted.sendall(make_frame("unfinished", "HELLO", HELLO)[:10])
            other.sendall(make_frame("still-running", "PING"))
            self.assert_reply(other, "still-running", "PING")

    def test_slow_partial_frame_expires_while_other_peers_can_ping(self):
        with self.client() as slow, self.client() as other:
            start = time.monotonic()
            slow.sendall(make_frame("unfinished", "HELLO", HELLO)[:1])
            other.sendall(make_frame("hello", "HELLO", HELLO) + make_frame("ping", "PING"))
            self.assert_reply(other, "hello", "HELLO")
            self.assert_reply(other, "ping", "PING")
            time.sleep(1)
            slow.sendall(b"\x00")
            slow.settimeout(18)
            self.assert_closed(slow)
            self.assertGreaterEqual(time.monotonic() - start, 14)
            other.sendall(make_frame("after-timeout", "PING"))
            self.assert_reply(other, "after-timeout", "PING")

    def test_certificate_validation_and_plain_tcp(self):
        with self.assertRaises(ssl.SSLCertVerificationError):
            with self.client(host="wrong.local"):
                pass
        with self.assertRaises(ssl.SSLCertVerificationError):
            with self.client(context=ssl.create_default_context()):
                pass
        with socket.create_connection(("127.0.0.1", self.port), timeout=3) as plain:
            plain.sendall(make_frame("raw", "HELLO", HELLO))
            try:
                reply = plain.recv(4096)
            except ConnectionResetError:
                reply = b""
            self.assertNotIn(b'"action":"HELLO"', reply)

    def test_client_limit_preserves_existing_connections(self):
        with self.client() as first, self.client() as second:
            with self.assertRaises(OSError):
                with self.client():
                    pass
            for peer in (first, second):
                peer.sendall(make_frame("hello", "HELLO", HELLO) + make_frame("ping", "PING"))
                self.assert_reply(peer, "hello", "HELLO")
                self.assert_reply(peer, "ping", "PING")
        with self.client() as next_peer:
            next_peer.sendall(make_frame("hello", "HELLO", HELLO))
            self.assert_reply(next_peer, "hello", "HELLO")

    def test_second_listener_cannot_bind_same_port(self):
        command = [self.log.with_name("second-server.log") if arg == self.log else arg
                   for arg in self.command]
        result = subprocess.run(command, text=True, capture_output=True, timeout=4)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Cannot bind server listen socket", result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    BINARY = args.server.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
