"""Measure scxmlcc capacity on pinned uSCXML eventless fixtures, not dispatch latency."""

import argparse
import csv
import os
import re
import shlex
import signal
import subprocess
import time
from pathlib import Path


RUNNER = r"""#include "machine.h"
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using clock_type = std::chrono::steady_clock;
std::chrono::seconds sample_duration;
}

template<> void sc_benchmark::state_actions<sc_benchmark::state_mark>::enter(sc_benchmark::data_model &)
{
    static const auto start = clock_type::now();
    static auto last_check = start;
    static std::uint64_t entries = 0;
    static std::uint64_t stride = 1;
    static std::uint64_t next_check = 2;
    if (++entries < next_check) return;

    const auto now = clock_type::now();
    const auto elapsed = now - start;
    if (elapsed >= sample_duration) {
        // The first entry started the sample, so count only subsequent entries.
        std::cout << "entries_per_sec=" << (entries - 1) / std::chrono::duration<double>(elapsed).count() << '\n';
        std::exit(0);
    }

    // Avoid reading the clock on each entry in fast charts. Slow charts still
    // check often enough to finish the sample without waiting for a large batch.
    const auto since_check = now - last_check;
    if (since_check < std::chrono::milliseconds(1) && stride < 1024) stride *= 2;
    if (since_check > std::chrono::milliseconds(10) && stride > 1) stride /= 2;
    last_check = now;
    next_check = entries + stride;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    sample_duration = std::chrono::seconds(std::stoll(argv[1]));
    sc_benchmark machine;
    machine.init();
    return 1;
}
"""


def stage(args, timeout, log):
    started = time.monotonic()
    with log.open("w") as output:
        with subprocess.Popen(
            args, stdout=output, stderr=subprocess.STDOUT, start_new_session=True
        ) as process:
            try:
                result = process.wait(timeout=timeout)
                status = "ok" if result == 0 else f"exit {result}"
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(process.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                status = "timeout"
    return status, time.monotonic() - started


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--scxmlcc", required=True)
    parser.add_argument("--cxx", required=True)
    parser.add_argument("--cxxflags", required=True)
    parser.add_argument("--timeout", type=int, required=True)
    parser.add_argument("--build-timeout", type=int, required=True)
    parser.add_argument("--seconds", type=int, required=True)
    parser.add_argument("--sizes", nargs="+", type=int, default=[4, 16, 64])
    opts = parser.parse_args()
    if opts.build_timeout < 1:
        parser.error("build timeout must be positive")
    if not 0 < opts.seconds < opts.timeout:
        parser.error(
            "sample duration must be positive and shorter than the runtime timeout"
        )
    results = opts.build / "results"
    results.mkdir(parents=True, exist_ok=True)
    fixture_dir = opts.source / "test" / "benchmarks"
    charts = [
        fixture_dir / f"{family}.{size}.scxml"
        for family in ("Transitions", "LCCA")
        for size in opts.sizes
    ]
    for chart in charts:
        if not chart.is_file():
            parser.error(f"upstream fixture not found: {chart}")
    with (results / "stress.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(("chart", "stage", "status", "elapsed_s", "entries_per_sec"))
        for chart in charts:
            work = opts.build / "stress" / chart.stem
            work.mkdir(parents=True, exist_ok=True)
            (work / "runner.cpp").write_text(RUNNER)
            stages = {
                "generate": [opts.scxmlcc, "-o", work / "machine.h", chart],
                "compile": [
                    *shlex.split(opts.cxx),
                    *shlex.split(opts.cxxflags),
                    "-std=c++17",
                    work / "runner.cpp",
                    "-o",
                    work / "runner",
                ],
                "run": [work / "runner", str(opts.seconds)],
            }
            for name, args in stages.items():
                log = work / (name + ".log")
                timeout = opts.timeout if name == "run" else opts.build_timeout
                status, elapsed = stage(args, timeout, log)
                rate = ""
                if name == "run" and status == "ok":
                    match = re.search(
                        r"^entries_per_sec=(\S+)$", log.read_text(), re.MULTILINE
                    )
                    if match:
                        rate = match[1]
                    else:
                        status = "no entry count reported"
                writer.writerow((chart.stem, name, status, f"{elapsed:.6f}", rate))
                file.flush()
                detail = f" ({rate} mark entries/sec)" if rate else ""
                print(f"{chart.stem} / {name}: {status}{detail}", flush=True)
                if status != "ok":
                    break


if __name__ == "__main__":
    main()
