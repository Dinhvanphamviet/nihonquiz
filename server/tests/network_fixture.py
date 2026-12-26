"""Local TLS server fixture and framing shared by the network checks."""

from contextlib import closing, contextmanager
import json
import os
import signal
from pathlib import Path
import socket
import sqlite3
import ssl
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import time


SERVER_DIR = Path(__file__).resolve().parents[1]
BINARY = SERVER_DIR / "build" / "nihonquiz-server"
HELLO = {"client_name": "Network test", "client_version": "1"}
PASSWORD = "test-only-password-2026"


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


def create_question_key(db, *, transcript=None, active=True, key=None):
    group = db.execute('INSERT INTO bank_question_ids(id) VALUES(?)', (key,)).lastrowid
    db.execute('INSERT INTO bank_question_details(id,transcript,is_active) VALUES(?,?,?)',
               (group, transcript, active))
    return group


def seed_room_stock(database, topic_name="Chủ đề T12 TLS"):
    with closing(sqlite3.connect(database)) as db, db:
        db.execute("PRAGMA foreign_keys=ON")
        topic = db.execute("INSERT INTO topics(name) VALUES(?)", (topic_name,)).lastrowid
        group = create_question_key(db)
        document = '{"blocks":[{"type":"text","text":"T12 TLS"}]}'
        question = db.execute(
            "INSERT INTO questions(group_id,position,topic_id,difficulty,prompt_json,correct_option_position) "
            "VALUES(?,1,?,1,?,1)", (group, topic, document),
        ).lastrowid
        db.executemany("INSERT INTO question_options(question_id,position,content_json) VALUES(?,?,?)",
                       [(question, position, document) for position in (1, 2)])
    return topic, group


class LocalTlsServer:
    def __init__(self, binary, directory, max_clients):
        certificate, private_key = directory / "cert.pem", directory / "key.pem"
        self.database, self.log = directory / "db.sqlite", directory / "server.log"
        subprocess.run([sys.executable, "-B", SERVER_DIR / "sql" / "init_db.py", self.database],
                       check=True, capture_output=True)
        subprocess.run([
            "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
            "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
            "-out", certificate, "-keyout", private_key,
        ], check=True, capture_output=True)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            self.port = reservation.getsockname()[1]
        self.command = [
            binary, "--db", self.database, "--log", self.log, "--host", "127.0.0.1",
            "--port", str(self.port), "--tls-cert", certificate, "--tls-key", private_key,
            "--max-clients", str(max_clients),
        ]
        self.context = ssl.create_default_context(cafile=str(certificate))

    def wait_until_listening(self, process):
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            if process.poll() is not None:
                raise RuntimeError(f"Server exited during startup: {process.returncode}")
            if self.log.exists() and '"server_listening"' in self.log.read_text(encoding="utf-8"):
                return
            time.sleep(0.02)
        raise TimeoutError("Server did not start")

    def connect(self, host="localhost", context=None, timeout=3):
        with socket.create_connection(("127.0.0.1", self.port), timeout=timeout) as transport:
            return (context or self.context).wrap_socket(transport, server_hostname=host)

    @contextmanager
    def paused_in_select(self):
        """Linux/WSL fixture barrier: resume with queued TLS input before the next timer tick."""
        proc = Path(f"/proc/{self.process.pid}")
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                raise RuntimeError("Server exited before the select barrier")
            syscall = (proc / "syscall").read_text()
            waiting = (proc / "wchan").read_text()
            if waiting.startswith(("poll_schedule_timeout", "do_select")):
                os.kill(self.process.pid, signal.SIGSTOP)
                try:
                    _, status = os.waitpid(self.process.pid, os.WUNTRACED)
                    # Verify the stopped process is still in the sampled select syscall.
                    # A race to another point in the loop must retry, not weaken the test.
                    if os.WIFSTOPPED(status) and (proc / "syscall").read_text() == syscall:
                        yield
                        return
                finally:
                    os.kill(self.process.pid, signal.SIGCONT)
            time.sleep(0.01)
        raise TimeoutError("Server did not reach the select barrier")

    @contextmanager
    def running(self):
        # Each process must write its own startup and shutdown records.
        self.log.unlink(missing_ok=True)
        process = self.process = subprocess.Popen(self.command)
        try:
            self.wait_until_listening(process)
            yield self
        finally:
            if process.poll() is None:
                process.terminate()
            try:
                code = process.wait(timeout=4)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                raise
        if code != 0 or '"server_stopped"' not in self.log.read_text(encoding="utf-8"):
            raise AssertionError("Server did not shut down cleanly")


@contextmanager
def local_tls_workspace(binary, max_clients):
    with TemporaryDirectory(prefix="nihonquiz-network-") as workspace:
        yield LocalTlsServer(binary, Path(workspace), max_clients)


@contextmanager
def local_tls_server(binary, max_clients):
    with local_tls_workspace(binary, max_clients) as server, server.running():
        yield server
