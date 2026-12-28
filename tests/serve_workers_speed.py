#!/usr/bin/env python3
"""Spec 028 SC-002: throughput scales with workers. A handler that computes (no waiting) serves 2,000
requests from 8 clients with 1 worker and with 4; 4 workers must be at least 3 times faster. The clients
and the accepting process need cores too, so the check uses as many workers as leave two cores free, at
most 4, and wants 75% of linear scaling (3x for 4, as SC-002 says): a GitHub runner has 4 cores, where
4 workers beside the clients measured 2.2x, while 12 cores give 4.6x. Skipped, with a message, below 4
cores. Part of `make gate`."""
import concurrent.futures
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from serve_workers import HEAD, Server, get  # noqa: E402

PROGRAM = HEAD + """
fn setup() -> result[int] {
    return ok(0);
}

fn handle(n: int, r: Request) -> Response {
    var x = 0;
    for i in 0..200000 {
        set x = (x * 31 + i) % 1000003;
    }
    return new Response { status: 200, headers: new list[Header], body: str(x) };
}

fn main() -> result[void] uses serve("PORT") {
    return serve_workers("PORT", 1, setup, handle);
}
"""


def rate(workers):
    """Requests per second with that many workers."""
    with Server(PROGRAM, args=("--workers", str(workers))) as srv:
        for _ in range(20):  # warm up
            get(srv.port, "/")
        t = time.monotonic()
        with concurrent.futures.ThreadPoolExecutor(8) as pool:
            codes = list(pool.map(lambda i: get(srv.port, "/")[0], range(2000)))
        took = time.monotonic() - t
        srv.signal()
        srv.wait()
    if codes.count(200) != 2000:
        sys.exit("FAIL %d of 2000 requests not answered with %d workers" % (2000 - codes.count(200), workers))
    return 2000 / took


def main():
    cores = len(os.sched_getaffinity(0))  # the cores it may use (taskset, a container's cpuset)
    n = min(4, cores - 2)
    if n < 2:
        print("serve_workers_speed: skipped (%d cores; needs 4)" % cores)
        return 0
    one, many = rate(1), rate(n)
    ratio, want = many / one, 0.75 * n
    print("serve_workers_speed: 1 worker %.0f req/s, %d workers %.0f req/s: %.2fx (want >= %.1f; %d cores)"
          % (one, n, many, ratio, want, cores))
    return 0 if ratio >= want else 1


if __name__ == "__main__":
    sys.exit(main())
