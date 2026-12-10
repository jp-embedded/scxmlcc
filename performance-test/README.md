# Performance tests

This standalone harness compares scxmlcc-generated C++, uSCXML's `large` and
`fast` interpreters and generated ANSI C, and the Qt SCXML runtime on identical
SCXML charts and event sequences. Nothing here is fetched or built by the regular
scxmlcc build or test suite.

## Run the comparison

The pilot targets Linux. It requires GNU Make, Git, Python 3, CMake, a C compiler
(for `uscxml-c`), and a C++17 compiler, plus the development dependencies for the
engines you select. For example, on Ubuntu 24.04:

```sh
sudo apt install build-essential cmake git python3 libboost-all-dev \
  libcurl4-openssl-dev libevent-dev libssl-dev libxerces-c-dev qt6-base-private-dev

make -C performance-test fetch
make -C performance-test build
make -C performance-test smoke
make -C performance-test run
```

`fetch` checks out pinned uSCXML and Qt SCXML commits. `build`, `smoke`, and
`run` fetch any selected sources they need if not already present. The Qt
source build uses the installed **Qt Base 6.4.2** development SDK, including
private headers; it does not fetch or rebuild Qt Base. An SDK can also be
selected with `QT_SDK=/absolute/path/to/qt`. To compare with an already-built
Qt SCXML 6.4.2 SDK instead, set `QT_SYSTEM_SCXML=1`; the report identifies this
as a system build, not the pinned source build.

Use the same Make settings consistently across commands. For example:

```sh
make -C performance-test run ENGINES=scxmlcc
make -C performance-test run ENGINES='scxmlcc scxmlcc-string' CHARTS=controller SAMPLES=7 CYCLES=20000
make -C performance-test run ENGINES='uscxml-large uscxml-fast uscxml-c'
```

`BUILD` selects the output directory (default: `performance-test/build/`).
Use a fresh `BUILD` directory when changing the toolchain, SDK, or optimization
settings. `JOBS` sets the CMake build parallelism; `SAMPLES` (default 5),
`CYCLES` (default 10,000), and `TIMEOUT` (seconds per process, default 30)
control the run. `SCXMLCC=/absolute/path/to/scxmlcc` uses an existing compiler
instead of building it from the checkout. Use `USCXML_SDK=/absolute/path/to/sdk`
if the uSCXML development dependencies live outside the system search path.

### What the numbers mean

- **Flat switch:** a two-state chart with a targetless `tick` and a state-changing
  `toggle`. **Equipment controller (3 parallel regions):** startup, stop, and fault
  recovery in the control region, alongside independent sensor and communications
  monitors. The trace includes targetless and unhandled events that leave the
  active states unchanged.
- `scxmlcc` uses default generation and dispatches C++ member pointers. The
  runner resolves the trace's event names to pointers before checking or timing
  the trace. `scxmlcc-string` uses `--stringevents` and includes the generated
  machine's string lookup, making it the closer comparison to the named-event
  APIs of the uSCXML interpreters and Qt. For Qt, the adapter pumps the event loop until
  `reachedStableState`; it does not time just `submitEvent()`.
- `uscxml-large` and `uscxml-fast` select the upstream microstep implementations
  explicitly. `uscxml` is an alias for `uscxml-large`.
  `uscxml-c` instead builds and calls the generated C machine, excluding code
  generation and compilation from timing. A small host adapter supplies events
  and matches their names. The upstream transformer may briefly
  open TCP ports 30444 and 30445 during the build; the timed C runner does not.
- Before any timing, the adapters check the expected active/inactive states
  after each event in the trace. Every timed process repeats that check once,
  warms up by replaying the trace, and times only the dispatch loop. Construction,
  parsing, warm-up, and checking are outside the timed interval. All engines
  must pass the same checks to appear in the report.
- `build/results/dispatch.csv` contains the sample times; `summary.md` reports
  the median and range in nanoseconds per processed event. `environment.json`
  records the hardware, toolchain, and revisions. The report represents these
  charts, APIs, and build settings, not a general ranking of SCXML engines.

## Parallel-region dispatch scaling

Run the dedicated scaling suite separately from the shared comparison charts:

```sh
make -C performance-test parallel
```

By default this generates 2-, 4-, 8-, and 16-region charts for both workloads,
builds `scxmlcc`'s pointer-dispatch adapter with `-O3 -DNDEBUG`, and takes seven
samples of 10,000 trace cycles per chart. Results are written to
`performance-test/build/parallel/results/`, leaving the regular comparison
results untouched. To pin the complete run to a CPU, for example:

```sh
taskset -c 4 make -C performance-test parallel
```

Each chart has the same structure: a top-level parallel state with the requested
number of independent regions, each containing an `off` and `on` state.
`toggle_one` changes one region per event, visiting every region and returning
all of them to `off` during each trace cycle. `toggle_all` uses the same chart
shape but each event changes every region. Their cycles contain 2N and 2 events
respectively for N regions; the report normalizes elapsed time per event.

Before timing, the shared checked-trace adapter verifies every state (active and
inactive) after every event, including that the trace returns to its initial
configuration. It then warms up for 64 cycles. Generation and compilation are
outside the timed interval. The checked-trace report, raw CSV, and environment
metadata are saved alongside the generated charts and binaries. To compare
another engine supported by the harness, set `PARALLEL_ENGINES`, for example
`PARALLEL_ENGINES='scxmlcc scxmlcc-string'`. Region counts, workloads, cycles,
and sample count can be overridden with `PARALLEL_REGIONS`,
`PARALLEL_WORKLOADS`, `PARALLEL_CYCLES`, and `PARALLEL_SAMPLES`.

Set `PARALLEL_WORKLOADS=switch_config` to alternate between two parallel
configurations of the same width. Each event exits one configuration and
enters the other at full width. Unlike `toggle_all`, this exercises the path
that removes exited states and inserts newly entered siblings.

### Adding a shared chart

To add another shared chart, use SCXML constructs supported by all selected
engines, give the document a C++-compatible `name` matching the filename stem,
and put a `.trace` file beside it. On each row, list the event followed by all
atomic state IDs; prefix an ID with `!` when it should be inactive. Use `-` for the
initial configuration. The last row must describe the initial configuration
again so the trace can be repeated without resetting the machine.
Use simple identifier names for events in shared traces. Every trace event must
appear on a chart transition so the default scxmlcc runner has a member pointer
for it, even if the event is deliberately unhandled in the active state.

## Capacity stress tests

```sh
make -C performance-test stress STRESS_SIZES='4 16 64' STRESS_SECONDS=5
```

This separate scxmlcc capacity probe fetches the pinned uSCXML
[Transitions and LCCA fixtures](https://github.com/tklab-tud/uscxml/tree/master/test/benchmarks).
They repeatedly enter `mark` through eventless transitions, stressing conflict
resolution and deep exits. They are intentionally large, artificial charts,
not a model of ordinary event dispatch. The benchmark measures `mark` entries/sec
over a five-second window by default, starting at the first entry. Generation and
compilation are excluded from this measurement. They have a separate, adjustable
safety limit of 600 seconds per stage (`STRESS_BUILD_TIMEOUT`). `TIMEOUT` still
limits the total runtime of each test process (30 seconds by default); increase
it if you request a longer sampling window or expect a slow startup.

`build/results/stress.csv` records the runtime rates and any setup failures or
timeouts as separate stages. A timeout is not a throughput result. The default
probe uses sizes 4, 16, and 64; request 256 or 512 explicitly for larger charts.

The pilot does not yet compare these stress fixtures across engines. Apache
Commons SCXML, SCION, and LXSC are not included.

## SCXML conformance probes

`make -C performance-test conformance` checks generated machines against
selected W3C SCXML 1.0 requirements. It prints expected and actual state
configurations and action order, and returns nonzero on any mismatch. This is
separate from the normal tests and benchmark state checks. See the
[probe documentation](conformance/README.md) for the covered cases and the
optional state-only cross-checks against other engines.
