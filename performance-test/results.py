"""Check shared traces and report steady-state event dispatch timing."""

import argparse
import csv
import json
import os
import platform
import re
import shlex
import statistics
import subprocess
from pathlib import Path


def command(args, timeout):
    try:
        result = subprocess.run(
            args, text=True, capture_output=True, timeout=timeout, check=True
        )
    except subprocess.TimeoutExpired as error:
        raise SystemExit(
            f"Timed out after {timeout}s: {shlex.join(map(str, args))}"
        ) from error
    except subprocess.CalledProcessError as error:
        raise SystemExit(
            f"Failed: {shlex.join(map(str, args))}\n{error.stdout}{error.stderr}"
        ) from error
    return result.stdout.strip()


def cpu_name():
    try:
        return next(
            line.split(":", 1)[1].strip()
            for line in Path("/proc/cpuinfo").read_text().splitlines()
            if line.startswith("model name")
        )
    except (OSError, StopIteration):
        return platform.processor() or platform.machine()


def cpu_affinity():
    get_affinity = getattr(os, "sched_getaffinity", None)
    if get_affinity is None:
        return None
    try:
        return sorted(get_affinity(0))
    except OSError:
        return None


def count_events(trace):
    return sum(
        1
        for line in trace.read_text().splitlines()
        if line.strip() and not line.lstrip().startswith(("#", "-"))
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("smoke", "run"))
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--chart-dir", type=Path)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--engines", nargs="+", required=True)
    parser.add_argument("--charts", nargs="+", required=True)
    parser.add_argument("--timeout", type=int, required=True)
    parser.add_argument("--cycles", type=int)
    parser.add_argument("--samples", type=int)
    parser.add_argument("--cxx")
    parser.add_argument("--cxxflags")
    parser.add_argument("--cc")
    parser.add_argument("--cflags")
    parser.add_argument("--scxmlcc", type=Path)
    parser.add_argument("--uscxml-ref")
    parser.add_argument("--qt-ref")
    opts = parser.parse_args()
    if opts.timeout < 1 or (
        opts.mode == "run"
        and (not opts.cycles or opts.cycles < 1 or not opts.samples or opts.samples < 1)
    ):
        parser.error("timeout, cycles and samples must be positive")

    chart_dir = opts.chart_dir or opts.root / "charts"

    workloads = {}
    for chart in opts.charts:
        scxml = chart_dir / (chart + ".scxml")
        trace = scxml.with_suffix(".trace")
        for engine in opts.engines:
            binary = {
                "scxmlcc": f"scxmlcc-pointer-{chart}",
                "scxmlcc-string": f"scxmlcc-string-{chart}",
                "uscxml": "uscxml-large",
                "uscxml-c": f"uscxml-c-{chart}",
            }.get(engine, engine)
            args = [opts.build / "bin" / binary, scxml, trace]
            command(args, opts.timeout)
            print(f"PASS {engine} / {chart}", flush=True)
            workloads[engine, chart] = (args, count_events(trace))
    if opts.mode == "smoke":
        return

    rows = []
    for sample in range(1, opts.samples + 1):
        # Alternate order to distribute the effects of doing one engine first.
        order = list(workloads) if sample % 2 else list(reversed(workloads))
        for engine, chart in order:
            args, events = workloads[engine, chart]
            output = command([*args, str(opts.cycles)], opts.timeout)
            timing = re.search(r"^elapsed_ns=([1-9][0-9]*)$", output, re.MULTILINE)
            if not timing:
                raise SystemExit(
                    f"{engine} / {chart}: adapter did not report a positive elapsed time\n{output}"
                )
            elapsed = int(timing[1])
            events *= opts.cycles
            rows.append((engine, chart, sample, events, elapsed, elapsed / events))

    git = ["git", "-C", opts.root.parent]
    metadata = {
        "platform": platform.platform(),
        "cpu": cpu_name(),
        "cpu_affinity": cpu_affinity(),
        "compiler": command(
            [*shlex.split(opts.cxx), "--version"], opts.timeout
        ).splitlines()[0],
        "adapter_flags": opts.cxxflags,
        "cycles_per_sample": opts.cycles,
        "samples": opts.samples,
        "timeout_seconds": opts.timeout,
        "engines": opts.engines,
        "charts": opts.charts,
        "scxmlcc_revision": command([*git, "rev-parse", "HEAD"], opts.timeout),
        "scxmlcc_tree_status": command([*git, "status", "--short"], opts.timeout),
    }
    if {"scxmlcc", "scxmlcc-string"}.intersection(opts.engines):
        metadata["scxmlcc_version"] = command(
            [opts.scxmlcc, "--version"], opts.timeout
        ).splitlines()[0]
        metadata["scxmlcc_compiler"] = str(opts.scxmlcc.resolve())
    if any(
        engine == "uscxml" or engine.startswith("uscxml-") for engine in opts.engines
    ):
        metadata["uscxml_revision"] = opts.uscxml_ref
    if "uscxml-c" in opts.engines:
        metadata["c_compiler"] = command(
            [*shlex.split(opts.cc), "--version"], opts.timeout
        ).splitlines()[0]
        metadata["c_flags"] = opts.cflags
    if "qt" in opts.engines:
        metadata["qt_scxml_revision"] = opts.qt_ref

    results = opts.build / "results"
    results.mkdir(parents=True, exist_ok=True)
    with (results / "dispatch.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(
            ("engine", "chart", "sample", "events", "elapsed_ns", "ns_per_event")
        )
        writer.writerows(rows)
    (results / "environment.json").write_text(json.dumps(metadata, indent=2) + "\n")
    summary = [
        "# Parallel-region dispatch scaling"
        if all(chart.startswith("parallel_r") for chart in opts.charts)
        else "# Event dispatch to a stable state",
        "",
        f"{metadata['cpu']} · {metadata['compiler']} · {opts.samples} samples of {opts.cycles:,} trace cycles.",
        "",
        "All engines passed the state checks. Setup, warm-up, and checks are outside the timed interval.",
        "`scxmlcc` uses pre-resolved C++ member pointers; `scxmlcc-string` uses named dispatch.",
        "",
        "| Engine | Chart | Median ns/event | Min–max ns/event |",
        "| --- | --- | ---: | ---: |",
    ]
    for engine, chart in workloads:
        data = [row[-1] for row in rows if row[:2] == (engine, chart)]
        summary.append(
            f"| {engine} | {chart} | {statistics.median(data):,.1f} | {min(data):,.1f}–{max(data):,.1f} |"
        )
    summary += [
        "",
        "See `dispatch.csv` for raw samples and `environment.json` for build and revision details.",
        "",
    ]
    (results / "summary.md").write_text("\n".join(summary), encoding="utf-8")
    print(f"Results written to {results}")


if __name__ == "__main__":
    main()
