#!/usr/bin/env python3
"""Demo xử lý truyền dòng trên server C thật qua TCP/TLS.

Chạy từ thư mục gốc repo trong WSL:
    make -C server test-stream-demo
    python3 -B server/tests/stream_demo_test.py --pause
    python3 -B server/tests/stream_demo_test.py --case 1 2 3 4 --show-json
"""

import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import socket
import ssl
import struct
import subprocess
import sys
import time

from network_fixture import BINARY, local_tls_workspace


MAX_FRAME_BYTES = 1024 * 1024
HELLO = {"client_name": "Demo truyền dòng NihonQuiz", "client_version": "1"}


class DemoFailure(Exception):
    """Điều kiện kiểm tra không đúng; báo FAIL và trả exit code khác 0."""


def require(condition, message):
    # Không dùng assert: phép kiểm tra vẫn hoạt động nếu chạy Python với -O.
    if not condition:
        raise DemoFailure(message)


def encode_request(request_id, action, payload=None):
    """Đóng frame ở phía test; phía nhận vẫn là codec C thật của server.

    ensure_ascii=False giữ nguyên byte tiếng Việt/Nhật để ca UTF-8 kiểm tra
    được việc cắt giữa một ký tự nhiều byte, thay vì chỉ gửi chuỗi escape ASCII.
    """
    message = {"version": 1, "type": "request", "request_id": request_id,
               "action": action, "payload": {} if payload is None else payload}
    body = json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return struct.pack(">I", len(body)) + body


def receive_exact(peer, count):
    """Tự ghép các lần recv: ngay cả phía test cũng không được giả định recv đủ.

    Nếu server đóng khi header/payload còn dở, báo lỗi thay vì chấp nhận JSON
    thiếu hoặc hiểu một phản hồi chưa hoàn chỉnh là thành công.
    """
    result = bytearray()
    while len(result) < count:
        chunk = peer.recv(count - len(result))
        if not chunk:
            raise DemoFailure(f"Server đóng khi mới nhận {len(result)}/{count} byte.")
        result.extend(chunk)
    return bytes(result)


class StreamDemo:
    def __init__(self, server, timeout, show_json):
        self.server = server
        self.timeout = timeout
        self.show_json = show_json

    @contextmanager
    def client(self):
        # Mỗi ca dùng kết nối mới, tránh dùng lại decoder đã lỗi hoặc request_id cũ.
        with self.server.connect(timeout=self.timeout) as peer:
            yield peer

    def send(self, peer, data, explanation):
        print(f"    GỬI  {len(data):>4} byte: {explanation}", flush=True)
        peer.sendall(data)

    def response(self, peer, request_id, action, error=None):
        """Đọc đúng một response, kiểm cả ID/action để phát hiện ghép nhầm frame."""
        size, = struct.unpack(">I", receive_exact(peer, 4))
        require(0 < size <= MAX_FRAME_BYTES, f"Độ dài response sai: {size}.")
        reply = json.loads(receive_exact(peer, size).decode("utf-8"))
        require(isinstance(reply, dict), "Response phải là JSON object.")
        for key, expected in (("version", 1), ("type", "response"),
                              ("request_id", request_id), ("action", action)):
            require(reply.get(key) == expected,
                    f"Sai {key}: mong {expected!r}, nhận {reply.get(key)!r}.")
        require(type(reply.get("server_time")) is int and reply["server_time"] > 0,
                "Response thiếu server_time hợp lệ.")
        require(reply.get("ok") is (error is None), f"Sai trạng thái response: {reply}.")
        if error is not None:
            require(reply.get("error", {}).get("code") == error,
                    f"Mong lỗi {error}, nhận {reply}.")
        else:
            require(isinstance(reply.get("payload"), dict), "Thiếu payload response.")
            if action == "PING":
                require(reply["payload"] == {}, "Payload PING không đúng hợp đồng.")
            if action == "HELLO":
                require(reply["payload"].get("max_frame_bytes") == MAX_FRAME_BYTES,
                        "Giới hạn frame server công bố khác cấu hình test.")
        print(f"    NHẬN response {action}, id={request_id}, "
              f"{'ok=true' if error is None else 'error=' + error}", flush=True)
        if self.show_json:
            # Chỉ HELLO/PING, không đăng nhập và không in mật khẩu/token.
            print("         " + json.dumps(reply, ensure_ascii=False), flush=True)
        return reply

    def no_response(self, peer, *, incomplete=True):
        """Kiểm tra frame dở chưa có response, hoặc không còn response dư.

        Đây là kiểm tra có giới hạn thời gian, không suy ra server sẽ chờ vô hạn.
        Server vẫn có timeout frame dở riêng; ca này gửi tiếp trước timeout đó.
        """
        previous_timeout = peer.gettimeout()
        peer.settimeout(0.20)
        try:
            data = peer.recv(1)
        except socket.timeout:
            reason = "chưa có response khi frame còn thiếu" if incomplete else "không có response dư"
            print(f"    CHỜ  200 ms: {reason}.", flush=True)
        else:
            raise DemoFailure(f"Không mong đợi dữ liệu/EOF lúc này, nhận {data!r}.")
        finally:
            peer.settimeout(previous_timeout)

    def closed(self, peer):
        # Frame lỗi tầng độ dài không còn ranh giới đáng tin cậy: phải đóng.
        # Timeout không được tính là đóng thành công; nó sẽ làm ca kiểm tra FAIL.
        try:
            data = peer.recv(1)
        except (ConnectionResetError, ssl.SSLEOFError):
            data = b""
        require(data == b"", f"Mong đóng kết nối, nhận {data!r}.")
        print("    NHẬN EOF/reset: server đã đóng kết nối lỗi.", flush=True)

    def header_split(self):
        frame = encode_request("header-1", "HELLO", HELLO)
        length, = struct.unpack(">I", frame[:4])
        print(f"    Header hex: {frame[:4].hex(' ')}; N={length}; tổng={len(frame)} byte.")
        with self.client() as peer:
            self.send(peer, frame[:1], "1/4 byte header")
            self.no_response(peer)
            self.send(peer, frame[1:3], "thêm 2 byte, header vẫn thiếu byte thứ tư")
            self.no_response(peer)
            self.send(peer, frame[3:4], "đủ header, chưa gửi payload")
            self.no_response(peer)
            self.send(peer, frame[4:], "toàn bộ payload còn lại")
            self.response(peer, "header-1", "HELLO")
            self.no_response(peer, incomplete=False)

    def utf8_split(self):
        payload = {"client_name": "Việt và Quân học 日本語", "client_version": "1"}
        frame = encode_request("utf8-1", "HELLO", payload)
        # 日 có 3 byte UTF-8. Cắt sau byte đầu: không decode riêng từng mảnh.
        split = frame.index("日".encode("utf-8")) + 1
        body = frame[4:]
        print(f"    JSON có {len(body.decode('utf-8'))} ký tự, nhưng {len(body)} byte UTF-8.")
        with self.client() as peer:
            self.send(peer, frame[:split], "header + payload dở, cắt giữa ký tự 日")
            self.no_response(peer)
            self.send(peer, frame[split:], "phần UTF-8 và JSON còn lại")
            self.response(peer, "utf8-1", "HELLO")
            self.no_response(peer, incomplete=False)

    def coalesced(self):
        requests = [("joined-hello", "HELLO", HELLO),
                    ("joined-ping-1", "PING", {}), ("joined-ping-2", "PING", {})]
        frames = [encode_request(*request) for request in requests]
        print("    Độ dài từng frame: " + ", ".join(str(len(frame)) for frame in frames))
        with self.client() as peer:
            self.send(peer, b"".join(frames), "nối HELLO + PING 1 + PING 2 trong một sendall")
            for request_id, action, _ in requests:
                self.response(peer, request_id, action)
            self.no_response(peer, incomplete=False)

    def complete_and_partial(self):
        hello = encode_request("tail-hello", "HELLO", HELLO)
        ping = encode_request("tail-ping", "PING")
        split = len(ping) // 2
        with self.client() as peer:
            self.send(peer, hello + ping[:split], "HELLO đầy đủ + nửa frame PING kế tiếp")
            self.response(peer, "tail-hello", "HELLO")
            self.no_response(peer)
            self.send(peer, ping[split:], "phần còn thiếu của PING")
            self.response(peer, "tail-ping", "PING")
            self.no_response(peer, incomplete=False)

    def byte_by_byte(self):
        frame = encode_request("single-bytes", "HELLO", HELLO)
        with self.client() as peer:
            print(f"    GỬI  {len(frame)} byte bằng các lần sendall 1 byte, giữ lại byte cuối.")
            # Không sleep giữa từng byte: không giả định server recv từng byte.
            for value in frame[:-1]:
                peer.sendall(bytes([value]))
            self.no_response(peer)
            self.send(peer, frame[-1:], "byte cuối cùng để hoàn thành JSON")
            self.response(peer, "single-bytes", "HELLO")
            self.no_response(peer, incomplete=False)

    def zero_length(self):
        with self.client() as peer:
            self.send(peer, struct.pack(">I", 0), "header khai báo payload dài 0 byte")
            self.closed(peer)

    def oversized(self):
        with self.client() as peer:
            self.send(peer, struct.pack(">I", MAX_FRAME_BYTES + 1),
                      "header khai báo 1 MiB + 1 byte; KHÔNG cần gửi payload lớn")
            self.closed(peer)

    def interrupted_client(self):
        with self.client() as observer:
            self.send(observer, encode_request("observer-hello", "HELLO", HELLO),
                      "HELLO của client B sẽ tiếp tục hoạt động")
            self.response(observer, "observer-hello", "HELLO")
            # A và B có decoder riêng. Đóng A khi header đủ nhưng payload còn dở.
            with self.client() as interrupted:
                self.send(interrupted, encode_request("broken-hello", "HELLO", HELLO)[:10],
                          "client A chỉ gửi 10 byte đầu rồi đóng socket")
            print("    ĐÓNG client A khi frame còn dở.", flush=True)
            self.send(observer, encode_request("observer-alive", "PING"), "PING từ client B")
            self.response(observer, "observer-alive", "PING")
            # Client C mới không được nhận trạng thái frame dở của A.
            with self.client() as newcomer:
                self.send(newcomer, encode_request("new-hello", "HELLO", HELLO), "HELLO từ client C mới")
                self.response(newcomer, "new-hello", "HELLO")

    def invalid_payload(self):
        with self.client() as peer:
            self.send(peer, encode_request("bad-hello", "HELLO", {}),
                      "frame đúng độ dài nhưng payload HELLO thiếu trường")
            self.response(peer, "bad-hello", "HELLO", error="INVALID_PAYLOAD")
            self.send(peer, encode_request("fixed-hello", "HELLO", HELLO),
                      "HELLO hợp lệ trên chính kết nối vừa nhận lỗi")
            self.response(peer, "fixed-hello", "HELLO")
            self.send(peer, encode_request("fixed-ping", "PING"), "PING để kiểm tra vẫn dùng được")
            self.response(peer, "fixed-ping", "PING")


# Sắp xếp như một bài thuyết trình: trường hợp bình thường -> phần dở -> lỗi.
# Tên phương thức bên trên cũng là điểm mở code khi thầy hỏi cách tạo tình huống.
CASES = [
    ("Chia header thành 1 + 2 + 1 byte", "Chỉ trả HELLO sau khi nhận đủ cả payload.", "header_split"),
    ("Chia payload giữa ký tự UTF-8", "Ghép byte trước khi giải mã, đọc đúng JSON tiếng Việt/Nhật.", "utf8_split"),
    ("Nối ba frame trong một lần gửi", "Nhận đúng ba response, đúng request_id và không dư frame.", "coalesced"),
    ("Một frame đủ kèm frame kế tiếp còn dở", "Xử lý frame đầu, giữ phần dở để ghép tiếp.", "complete_and_partial"),
    ("Gửi từng byte, giữ lại byte cuối", "Không xử lý sớm; nhận đúng một response khi gửi nốt.", "byte_by_byte"),
    ("Độ dài payload bằng 0", "Đóng kết nối chứa frame không hợp lệ.", "zero_length"),
    ("Độ dài payload vượt 1 MiB", "Từ chối ngay từ header, không chờ payload khổng lồ.", "oversized"),
    ("Ngắt giữa frame, client khác vẫn hoạt động", "Client B nhận PING và client C mới kết nối thành công.", "interrupted_client"),
    ("Phân biệt lỗi payload với lỗi framing", "Lỗi payload có response; cùng kết nối vẫn gửi được HELLO/PING hợp lệ.", "invalid_payload"),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--server", type=Path, default=BINARY, help="Đường dẫn binary server C đã build.")
    parser.add_argument("--case", type=int, nargs="+", choices=range(1, len(CASES) + 1),
                        dest="cases", help="Chỉ chạy các ca chỉ định, ví dụ --case 1 2 3 4.")
    parser.add_argument("--pause", action="store_true", help="Nhấn Enter trước mỗi ca để trình bày.")
    parser.add_argument("--show-json", action="store_true", help="In JSON response HELLO/PING không chứa thông tin đăng nhập.")
    parser.add_argument("--list", action="store_true", help="Liệt kê ca; không khởi động server.")
    parser.add_argument("--timeout", type=float, default=5, help="Timeout socket theo giây, mặc định 5.")
    args = parser.parse_args()
    if args.timeout <= 0 or args.timeout > 60:
        parser.error("--timeout phải lớn hơn 0 và không quá 60 giây.")
    selected = list(dict.fromkeys(args.cases)) if args.cases else list(range(1, len(CASES) + 1))
    if args.list:
        for number in selected:
            print(f"{number}. {CASES[number - 1][0]}")
        return 0
    binary = args.server.resolve()
    if not binary.is_file():
        parser.error(f"Chưa có server: {binary}. Hãy build bằng: make -C server")
    print("NIHONQUIZ — DEMO XỬ LÝ TRUYỀN DÒNG TCP/TLS", flush=True)
    print("Frame: [4 byte độ dài big-endian] [N byte JSON UTF-8]", flush=True)
    print("Dùng server + DB + chứng chỉ + media tạm; tự dọn khi kết thúc.", flush=True)
    failures = []
    started = time.monotonic()
    try:
        with local_tls_workspace(binary, max_clients=16) as server:
            # Chỉ định media tạm rõ ràng thay vì dùng đường dẫn mặc định runtime.
            media = server.database.parent / "media"
            media.mkdir()
            server.command.extend(["--media-root", str(media)])
            with server.running():
                print(f"Server test: 127.0.0.1:{server.port} (cổng tự chọn)", flush=True)
                demo = StreamDemo(server, args.timeout, args.show_json)
                for number in selected:
                    title, expected, method = CASES[number - 1]
                    print(f"\n[CA {number}/{len(CASES)}] {title}", flush=True)
                    print(f"  MONG ĐỢI: {expected}", flush=True)
                    if args.pause:
                        input("  Nhấn Enter để gửi dữ liệu... ")
                    try:
                        getattr(demo, method)()
                    except Exception as error:
                        failures.append(number)
                        print(f"  FAIL: {type(error).__name__}: {error}", flush=True)
                    else:
                        print("  PASS", flush=True)
    except (KeyboardInterrupt, EOFError):
        print("\nĐã dừng demo và dọn tài nguyên tạm.", file=sys.stderr)
        return 130
    except (OSError, RuntimeError, AssertionError, ValueError, subprocess.CalledProcessError) as error:
        print(f"\nLỗi chuẩn bị/dọn môi trường: {error}", file=sys.stderr)
        print("Chạy trong WSL có Python 3, OpenSSL và binary server đã build.", file=sys.stderr)
        return 1
    print(f"\nKẾT QUẢ: {len(selected) - len(failures)}/{len(selected)} ca PASS; "
          f"thời gian toàn lần chạy {time.monotonic() - started:.1f} giây.", flush=True)
    if failures:
        print("Ca FAIL: " + ", ".join(map(str, failures)), flush=True)
    print("Server test đã dừng, thư mục tạm đã được dọn.", flush=True)
    return 1 if failures else 0


if __name__ == "__main__":
    # Hữu ích khi gọi từ PowerShell có encoding mặc định không hỗ trợ tiếng Việt.
    for output in (sys.stdout, sys.stderr):
        if hasattr(output, "reconfigure"):
            output.reconfigure(encoding="utf-8")
    raise SystemExit(main())
