#!/usr/bin/env python3
"""Standalone SCXML microstep/action-order conformance probes for scxmlcc."""

from __future__ import annotations

import argparse
import re
import shlex
import subprocess
import sys
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path


SCXML_NS = "{http://www.w3.org/2005/07/scxml}"
IDENTIFIER = re.compile(r"[A-Za-z_][A-Za-z_0-9]*\Z")


@dataclass(frozen=True)
class Probe:
    name: str
    events: tuple[str, ...]
    expected_logs: dict[str, tuple[str, ...]]
    expected_active: dict[str, frozenset[str]]
    independent_events: bool = False


PROBES = (
    Probe(
        name="parallel_action_order",
        events=("tick", "reset"),
        expected_logs={
            "init": (
                "left_compound_entry",
                "left_old_entry",
                "right_compound_entry",
                "right_old_entry",
            ),
            "tick": (
                "right_old_exit",
                "left_old_exit",
                "left_transition",
                "right_transition",
                "left_next_entry",
                "right_next_entry",
            ),
            "reset": (
                "right_next_exit",
                "left_next_exit",
                "left_reset_transition",
                "right_reset_transition",
                "left_old_entry",
                "right_old_entry",
            ),
        },
        expected_active={
            "init": frozenset(
                {
                    "running",
                    "regions",
                    "left_region",
                    "left_compound",
                    "left_old",
                    "right_region",
                    "right_compound",
                    "right_old",
                }
            ),
            "tick": frozenset(
                {
                    "running",
                    "regions",
                    "left_region",
                    "left_compound",
                    "left_next",
                    "right_region",
                    "right_compound",
                    "right_next",
                }
            ),
            "reset": frozenset(
                {
                    "running",
                    "regions",
                    "left_region",
                    "left_compound",
                    "left_old",
                    "right_region",
                    "right_compound",
                    "right_old",
                }
            ),
        },
    ),
    Probe(
        name="cross_region_internal_external",
        events=("internal_a2", "external_a2", "both"),
        expected_logs={
            "init": (
                "outer_entry",
                "regions_entry",
                "region_a_entry",
                "a1_entry",
                "region_b_entry",
                "b1_entry",
            ),
            "internal_a2": (
                "b1_exit",
                "region_b_exit",
                "a1_exit",
                "region_a_exit",
                "regions_exit",
                "internal_to_a2",
                "regions_entry",
                "region_a_entry",
                "a2_entry",
                "region_b_entry",
                "b1_entry",
            ),
            "internal_reset": (
                "b1_exit",
                "region_b_exit",
                "a2_exit",
                "region_a_exit",
                "regions_exit",
                "internal_to_a1",
                "regions_entry",
                "region_a_entry",
                "a1_entry",
                "region_b_entry",
                "b1_entry",
            ),
            "external_a2": (
                "b1_exit",
                "region_b_exit",
                "a1_exit",
                "region_a_exit",
                "regions_exit",
                "outer_exit",
                "external_to_a2",
                "outer_entry",
                "regions_entry",
                "region_a_entry",
                "a2_entry",
                "region_b_entry",
                "b1_entry",
            ),
            "external_reset": (
                "b1_exit",
                "region_b_exit",
                "a2_exit",
                "region_a_exit",
                "regions_exit",
                "outer_exit",
                "external_to_a1",
                "outer_entry",
                "regions_entry",
                "region_a_entry",
                "a1_entry",
                "region_b_entry",
                "b1_entry",
            ),
            "both": (
                "b1_exit",
                "region_b_exit",
                "a1_exit",
                "region_a_exit",
                "regions_exit",
                "internal_to_both",
                "regions_entry",
                "region_a_entry",
                "a2_entry",
                "region_b_entry",
                "b2_entry",
            ),
        },
        expected_active={
            "init": frozenset({"outer", "regions", "region_a", "a1", "region_b", "b1"}),
            "internal_a2": frozenset(
                {"outer", "regions", "region_a", "a2", "region_b", "b1"}
            ),
            "internal_reset": frozenset(
                {"outer", "regions", "region_a", "a1", "region_b", "b1"}
            ),
            "external_a2": frozenset(
                {"outer", "regions", "region_a", "a2", "region_b", "b1"}
            ),
            "external_reset": frozenset(
                {"outer", "regions", "region_a", "a1", "region_b", "b1"}
            ),
            "both": frozenset({"outer", "regions", "region_a", "a2", "region_b", "b2"}),
            "both_reset": frozenset(
                {"outer", "regions", "region_a", "a1", "region_b", "b1"}
            ),
        },
        independent_events=True,
    ),
)


def fail(message: str) -> None:
    raise RuntimeError(message)


def get_fixture(name: str, fixture_dir: Path) -> tuple[Path, str, list[str]]:
    path = fixture_dir / f"{name}.scxml"
    root = ET.parse(path).getroot()
    if root.tag != SCXML_NS + "scxml":
        fail(f"{path}: expected an SCXML 1.0 root element")
    machine_name = root.attrib.get("name", "")
    if not IDENTIFIER.fullmatch(machine_name):
        fail(f"{path}: machine name must be a C++ identifier")
    state_ids = []
    for element in root.iter():
        if element.tag not in {
            SCXML_NS + kind for kind in ("state", "parallel", "final")
        }:
            continue
        state_id = element.attrib.get("id")
        if state_id:
            if not IDENTIFIER.fullmatch(state_id):
                fail(f"{path}: state id {state_id!r} is not a portable identifier")
            state_ids.append(state_id)
    return path, machine_name, state_ids


def generated_probe(
    machine_name: str,
    state_ids: list[str],
    events: tuple[str, ...],
) -> str:
    machine = f"sc_{machine_name}"
    lines = [
        f'#include "{machine_name}.hpp"',
        "#include <iostream>",
        "#include <sstream>",
        "#include <string>",
        "",
        f"using Machine = {machine};",
        "",
        "static void report(const char *phase, const std::string &actions, Machine &machine)",
        "{",
        "    std::istringstream input(actions);",
        "    for (std::string line; std::getline(input, line);)",
        '        if (!line.empty()) std::cout << "LOG\\t" << phase << "\\t" << line << \'\\n\';',
    ]
    for state_id in state_ids:
        lines.append(
            f'    std::cout << "STATE\\t" << phase << "\\t{state_id}\\t" '
            f"<< machine.model.In<Machine::state_{state_id}>() << '\\n';"
        )
    lines.append("    std::cout.flush();")
    lines.extend(
        [
            "}",
            "",
            "int main()",
            "{",
            "    Machine machine;",
            "    std::ostringstream actions;",
            "    auto *old_log = std::clog.rdbuf(actions.rdbuf());",
            "    machine.init();",
            '    report("init", actions.str(), machine);',
        ]
    )
    for event in events:
        lines.extend(
            [
                '    actions.str("");',
                "    actions.clear();",
                f"    machine.dispatch(&Machine::state::event_{event});",
                f'    report("{event}", actions.str(), machine);',
            ]
        )
    lines.extend(["    std::clog.rdbuf(old_log);", "    return 0;", "}", ""])
    return "\n".join(lines)


def parse_observation(
    output: str,
) -> tuple[dict[str, tuple[str, ...]], dict[str, frozenset[str]]]:
    logs: dict[str, list[str]] = {}
    active: dict[str, set[str]] = {}
    for line in output.splitlines():
        fields = line.split("\t")
        if fields[0] == "LOG" and len(fields) == 3:
            logs.setdefault(fields[1], []).append(normalize_log(fields[2]))
        elif fields[0] == "STATE" and len(fields) == 4:
            if fields[3] not in {"0", "1"}:
                fail(f"invalid state query output: {line!r}")
            if fields[3] == "1":
                active.setdefault(fields[1], set()).add(fields[2])
            else:
                active.setdefault(fields[1], set())
        else:
            fail(f"unexpected probe output: {line!r}")
    return (
        {phase: tuple(items) for phase, items in logs.items()},
        {phase: frozenset(items) for phase, items in active.items()},
    )


def normalize_log(literal: str) -> str:
    """Normalize only the literal label's known quoting/wrapper forms."""
    label = re.fullmatch(r"\[([A-Za-z_][A-Za-z_0-9]*)\] ?", literal)
    if label:
        return label.group(1)
    quoted = re.fullmatch(
        r"(?:'([A-Za-z_][A-Za-z_0-9]*)'|\"([A-Za-z_][A-Za-z_0-9]*)\")", literal
    )
    if quoted:
        return quoted.group(1) or quoted.group(2)
    return literal


def compile_and_run(
    args: argparse.Namespace,
    probe: Probe,
    events: tuple[str, ...],
    fixture_dir: Path,
) -> tuple[bool, str, dict[str, tuple[str, ...]], dict[str, frozenset[str]]]:
    fixture, machine_name, state_ids = get_fixture(probe.name, fixture_dir)
    output_dir = args.build / probe.name / events[0]
    output_dir.mkdir(parents=True, exist_ok=True)
    header = output_dir / f"{machine_name}.hpp"
    source = output_dir / "probe.cpp"
    executable = output_dir / "probe"

    generated = subprocess.run(
        [args.scxmlcc, "-o", str(header), str(fixture)],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=args.timeout,
        check=False,
    )
    if generated.returncode:
        return (
            False,
            f"scxmlcc failed ({generated.returncode}): {generated.stderr.strip()}",
            {},
            {},
        )

    source.write_text(
        generated_probe(machine_name, state_ids, events),
        encoding="utf-8",
    )
    compile_cmd = shlex.split(args.cxx) + [
        "-std=c++17",
        "-O0",
        "-g0",
        "-I",
        str(output_dir),
        str(source),
        "-o",
        str(executable),
    ]
    compiled = subprocess.run(
        compile_cmd,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=args.timeout,
        check=False,
    )
    if compiled.returncode:
        return (
            False,
            f"C++ compile failed ({compiled.returncode}): {compiled.stderr.strip()}",
            {},
            {},
        )

    run = subprocess.run(
        [str(executable)],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=args.timeout,
        check=False,
    )
    try:
        actual_logs, actual_active = parse_observation(run.stdout)
    except RuntimeError as error:
        return False, str(error), {}, {}
    if run.returncode:
        return (
            False,
            f"probe executable failed ({run.returncode}) {run.stderr.strip()}".strip(),
            actual_logs,
            actual_active,
        )
    if run.stderr:
        return (
            False,
            f"unexpected stderr from probe executable: {run.stderr.strip()}",
            actual_logs,
            actual_active,
        )
    return True, "", actual_logs, actual_active


def expected_for_reference(
    probe: Probe, phases: tuple[str, ...], state_ids: list[str]
) -> str:
    """Produce benchmark.hpp's cyclic state trace for an optional reference engine."""
    rows = [("-", "init")]
    rows.extend((phase, phase) for phase in phases)
    if probe.expected_active[phases[-1]] != probe.expected_active["init"]:
        fail(f"reference trace for {probe.name} must end in its initial configuration")
    text = []
    for event, phase in rows:
        on = probe.expected_active[phase]
        names = [state if state in on else f"!{state}" for state in sorted(state_ids)]
        text.append(" ".join([event, *names]))
    return "\n".join(text) + "\n"


def run_reference(
    engine: str, executable: str, fixture_dir: Path, build_dir: Path, timeout: int
) -> list[tuple[str, bool, str]]:
    results = []
    cases = (
        ("parallel_action_order", ("tick", "reset")),
        ("cross_region_internal_external", ("internal_a2", "internal_reset")),
        ("cross_region_internal_external", ("external_a2", "external_reset")),
        ("cross_region_internal_external", ("both", "both_reset")),
    )

    for name, phases in cases:
        probe = next(item for item in PROBES if item.name == name)
        fixture, _, state_ids = get_fixture(name, fixture_dir)
        case = f"{name}/{phases[0]}"
        trace = build_dir / f"{name}-{phases[0]}-{engine}.trace"
        trace.write_text(
            expected_for_reference(probe, phases, state_ids), encoding="utf-8"
        )
        try:
            result = subprocess.run(
                [executable, str(fixture), str(trace)],
                text=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                timeout=timeout,
                check=False,
            )
        except subprocess.TimeoutExpired:
            results.append((case, False, "timed out"))
            continue
        except OSError as error:
            results.append((case, False, str(error)))
            continue
        if result.returncode:
            detail = (result.stderr or result.stdout).strip()
            results.append((case, False, detail or f"exit status {result.returncode}"))
        else:
            results.append((case, True, "state trace passed"))
    return results


def display_result(
    probe: Probe,
    events: tuple[str, ...],
    passed: bool,
    reason: str,
    actual_logs: dict[str, tuple[str, ...]],
    actual_active: dict[str, frozenset[str]],
) -> None:
    print(f"{probe.name}/{events[0]}: {'PASS' if passed else 'FAIL'}")
    if reason:
        print(f"  reason: {reason}")
    for phase in ("init", *events):
        expected = probe.expected_logs[phase]
        actual = actual_logs.get(phase, ())
        print(f"  {phase} logs expected={list(expected)!r} actual={list(actual)!r}")
        expected_states = probe.expected_active[phase]
        actual_states = actual_active.get(phase, frozenset())
        print(
            f"  {phase} active expected={sorted(expected_states)!r} "
            f"actual={sorted(actual_states)!r}"
        )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--scxmlcc", required=True, help="path to the scxmlcc executable"
    )
    parser.add_argument(
        "--cxx", default="c++", help="C++17 compiler command (default: c++)"
    )
    parser.add_argument(
        "--build", required=True, type=Path, help="independent output directory"
    )
    parser.add_argument(
        "--timeout", type=int, default=30, help="timeout per tool/process in seconds"
    )
    parser.add_argument(
        "--uscxml", help="optional cached benchmark adapter for uSCXML state checks"
    )
    parser.add_argument(
        "--qt", help="optional cached Qt SCXML benchmark adapter for state checks"
    )
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")

    fixture_dir = Path(__file__).resolve().parent
    args.build.mkdir(parents=True, exist_ok=True)
    primary_failures = 0
    reference_failures = 0
    cases = [
        (probe, events)
        for probe in PROBES
        for events in (
            [(event,) for event in probe.events]
            if probe.independent_events
            else [probe.events]
        )
    ]
    for probe, events in cases:
        try:
            executed, reason, logs, states = compile_and_run(
                args, probe, events, fixture_dir
            )
        except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
            executed, reason, logs, states = False, str(error), {}, {}
        passed = executed
        if executed:
            passed = all(
                logs.get(phase, ()) == expected
                for phase, expected in probe.expected_logs.items()
                if phase == "init" or phase in events
            )
            passed &= all(
                states.get(phase, frozenset()) == expected
                for phase, expected in probe.expected_active.items()
                if phase == "init" or phase in events
            )
            if not passed:
                reason = "one or more ordered log or state expectations differ"
        if not passed:
            primary_failures += 1
        display_result(probe, events, passed, reason, logs, states)

    for engine, executable in (("uscxml", args.uscxml), ("qt", args.qt)):
        if not executable:
            continue
        for name, passed, detail in run_reference(
            engine, executable, fixture_dir, args.build, args.timeout
        ):
            print(
                f"{engine} state reference {name}: {'PASS' if passed else 'FAIL'} ({detail})"
            )
            if not passed:
                reference_failures += 1

    total_failures = primary_failures + reference_failures
    print(
        f"summary: {len(cases) - primary_failures}/{len(cases)} generator probes passed, "
        f"{primary_failures} generator probes failed, "
        f"{reference_failures} reference checks failed"
    )
    return 1 if total_failures else 0


if __name__ == "__main__":
    sys.exit(main())
