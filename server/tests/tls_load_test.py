"""Measure 50 concurrent clients against a disposable loopback TLS server."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from functools import partial
from math import ceil
from pathlib import Path
from statistics import median
from threading import Barrier, Event
from time import perf_counter
from typing import NamedTuple

from network_fixture import BINARY, HELLO, PASSWORD, local_tls_server, make_frame, receive_frame


CLIENTS = 50
TIMEOUT_SECONDS = 20
BASELINE_PINGS = 10
PINGS_PER_CLIENT = 5


class ProtocolError(Exception):
    pass


class Sample(NamedTuple):
    value: object
    milliseconds: float
    error: str = ""


def measure(operation):
    start = perf_counter()
    try:
        value = operation()
    except (OSError, EOFError, ValueError, AssertionError, ProtocolError) as error:
        detail = str(error) if isinstance(error, ProtocolError) else type(error).__name__
        return Sample(None, (perf_counter() - start) * 1000, detail)
    return Sample(value, (perf_counter() - start) * 1000)


def request(peer, action, request_id, payload=None, *, on_event=None, on_sent=None):
    peer.sendall(make_frame(request_id, action, payload))
    if on_sent is not None:
        on_sent()
    reply = receive_frame(peer)
    while on_event is not None and isinstance(reply, dict) and reply.get("type") == "event":
        on_event(reply)
        reply = receive_frame(peer)
    if not isinstance(reply, dict) or (
        reply.get("version"), reply.get("type"), reply.get("request_id"), reply.get("action")
    ) != (1, "response", request_id, action):
        raise ProtocolError(f"{action}: unexpected response")
    if reply.get("ok") is not True or not isinstance(reply.get("payload"), dict):
        raise ProtocolError(f"{action}: request failed")
    return reply["payload"]


def login(peer, username, *, on_sent=None):
    payload = request(peer, "LOGIN", "login", {"username": username, "password": PASSWORD}, on_sent=on_sent)
    user = payload.get("user")
    if not isinstance(user, dict) or user.get("username") != username:
        raise ProtocolError("LOGIN: unexpected account")
    return user


def ping(peer, request_id):
    if request(peer, "PING", request_id) != {}:
        raise ProtocolError("PING: unexpected payload")


def pings(peer, prefix, count):
    return [measure(partial(ping, peer, f"{prefix}-{index}")) for index in range(count)]


def parallel(pool, operation, items, on_start=None):
    ready = Barrier(len(items), action=on_start, timeout=TIMEOUT_SECONDS)

    def run(item):
        ready.wait()
        return operation(item)

    return list(pool.map(run, items))


def report(label, samples):
    times = sorted(sample.milliseconds for sample in samples if not sample.error)
    errors = Counter(sample.error for sample in samples if sample.error)
    print(f"{label:<25} {len(times):>3}/{len(samples):<3} OK, {sum(errors.values())} errors", end="")
    if times:
        p95 = times[ceil(len(times) * 0.95) - 1]
        print(f" | p50 {median(times):8.2f} | p95 {p95:8.2f} | max {times[-1]:8.2f} ms", end="")
    print()
    for error, count in errors.items():
        print(f"  {count} x {error}")
    return bool(times) and not errors


def register_accounts(server, usernames):
    with server.connect(timeout=TIMEOUT_SECONDS) as setup:
        request(setup, "HELLO", "hello", HELLO)
        for index, username in enumerate(usernames):
            request(setup, "REGISTER", f"seed-{index}", {
                "username": username, "password": PASSWORD, "display_name": username,
            })
        # Wait for the server to release the setup connection's slot.
        with setup.unwrap():
            pass


def run_load(server):
    usernames = [f"tls-load-{index:02}" for index in range(CLIENTS)]
    register_accounts(server, usernames)

    def connect(_):
        return measure(partial(server.connect, timeout=TIMEOUT_SECONDS))

    with ExitStack() as sockets, ThreadPoolExecutor(max_workers=CLIENTS) as pool:
        handshakes = parallel(pool, connect, usernames)
        peers = [sockets.enter_context(sample.value) for sample in handshakes if not sample.error]
        if not report("TCP + verified TLS", handshakes):
            return False

        hellos = parallel(pool, lambda peer: measure(partial(request, peer, "HELLO", "hello", HELLO)), peers)
        if not report("HELLO", hellos):
            return False

        observer = peers[0]
        if not report("LOGIN (observer)", [measure(partial(login, observer, usernames[0]))]):
            return False
        baseline = pings(observer, "baseline", BASELINE_PINGS)

        login_started, login_finished = Event(), Event()

        def observe_logins():
            if not login_started.wait(TIMEOUT_SECONDS):
                raise RuntimeError("LOGIN workers did not start")
            samples = []
            while True:
                samples.append(measure(partial(ping, observer, f"probe-{len(samples)}")))
                if login_finished.wait(0.05):
                    return samples

        probe = pool.submit(observe_logins)
        try:
            burst = parallel(pool, lambda pair: measure(partial(login, *pair)),
                             list(zip(peers[1:], usernames[1:])), on_start=login_started.set)
        finally:
            login_finished.set()

        during_login = probe.result()
        after_login = parallel(pool, lambda peer: pings(peer, "batch", PINGS_PER_CLIENT), peers)
        return all((
            report("LOGIN (concurrent)", burst),
            report("PING (idle baseline)", baseline),
            report("PING (during LOGIN)", during_login),
            report("PING (50 clients)", [sample for client in after_login for sample in client]),
        ))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    print(f"TLS load on loopback: {CLIENTS} clients, {PINGS_PER_CLIENT} PINGs each after LOGIN")
    with local_tls_server(args.server.resolve(), max_clients=CLIENTS) as server:
        return 0 if run_load(server) else 1


if __name__ == "__main__":
    raise SystemExit(main())
