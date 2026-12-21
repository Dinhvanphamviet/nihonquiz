"""Measure PING while 1, 10, 25 or 49 clients log in on a local TLS server."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from functools import partial
from pathlib import Path
from threading import Barrier, BrokenBarrierError
from time import perf_counter

from network_fixture import BINARY, HELLO, local_tls_server
from tls_load_test import (
    BASELINE_PINGS, CLIENTS, TIMEOUT_SECONDS, ProtocolError, Sample, login,
    measure, parallel, ping, pings, register_accounts, report, request,
)


LEVELS = (1, 10, 25, 49)
ROUNDS = 5


def measure_burst(server, pool, observer, usernames, probe_id):
    sent = Barrier(len(usernames) + 1, timeout=TIMEOUT_SECONDS)

    def wait_until_sent():
        try:
            sent.wait()
        except BrokenBarrierError as error:
            raise ProtocolError("Could not synchronize LOGIN sends and PING") from error

    def observe():
        wait_until_sent()
        started = perf_counter()
        return started, measure(partial(ping, observer, probe_id))

    def timed_login(pair):
        sample = measure(partial(login, *pair, on_sent=wait_until_sent))
        return sample, perf_counter()

    with ExitStack() as sockets:
        # TLS and HELLO are setup for each burst and do not contribute to LOGIN or PING latency.
        peers = [sockets.enter_context(server.connect(timeout=TIMEOUT_SECONDS)) for _ in usernames]
        for peer in peers:
            request(peer, "HELLO", "hello", HELLO)

        probe = pool.submit(observe)
        completed = parallel(pool, timed_login, list(zip(peers, usernames)))
        try:
            probe_started, ping_sample = probe.result()
        except ProtocolError as error:
            ping_sample = Sample(None, 0, str(error))
        else:
            if not ping_sample.error and probe_started >= max(finished for _, finished in completed):
                ping_sample = Sample(None, ping_sample.milliseconds, "All LOGINs finished before PING")

        login_samples = [sample for sample, _ in completed]
        for peer, sample in zip(peers, login_samples):
            if not sample.error:
                # Wait until the server has released the slot before opening the next wave.
                with peer.unwrap():
                    pass
        return login_samples, ping_sample


def run_levels(server):
    usernames = [f"ping-load-{index:02}" for index in range(CLIENTS)]
    register_accounts(server, usernames)
    login_samples = {level: [] for level in LEVELS}
    ping_samples = {level: [] for level in LEVELS}

    with server.connect(timeout=TIMEOUT_SECONDS) as observer, ThreadPoolExecutor(max_workers=CLIENTS) as pool:
        request(observer, "HELLO", "hello", HELLO)
        login(observer, usernames[0])
        baseline = pings(observer, "baseline", BASELINE_PINGS)

        for round_index in range(ROUNDS):
            # Rotate level order to avoid always measuring each load at the same point in the run.
            offset = round_index % len(LEVELS)
            for level in LEVELS[offset:] + LEVELS[:offset]:
                logins, probe = measure_burst(server, pool, observer, usernames[1:level + 1],
                                              f"probe-{round_index}-{level}")
                login_samples[level].extend(logins)
                ping_samples[level].append(probe)
                if probe.error or any(sample.error for sample in logins):
                    report(f"LOGIN level {level}", login_samples[level])
                    report(f"PING level {level}", ping_samples[level])
                    return False

    success = report("PING (idle baseline)", baseline)
    for level in LEVELS:
        login_ok = report(f"LOGIN level {level}", login_samples[level])
        ping_ok = report(f"PING level {level}", ping_samples[level])
        success = success and login_ok and ping_ok
    return success


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    print(f"Local TLS PING under LOGIN load: {ROUNDS} bursts per level, one probe per burst", flush=True)
    with local_tls_server(args.server.resolve(), max_clients=CLIENTS) as server:
        return 0 if run_levels(server) else 1


if __name__ == "__main__":
    raise SystemExit(main())
