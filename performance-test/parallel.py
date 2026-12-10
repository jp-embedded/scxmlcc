"""Generate checked SCXML workloads for parallel-region dispatch scaling."""

import argparse
from pathlib import Path


def active_states(regions, active):
    states = ["all_regions"]
    for region in range(regions):
        states.extend((f"region_{region}", f"r{region}_off", f"r{region}_on"))
    active_states = {"all_regions"}
    for region, is_on in enumerate(active):
        active_states.add(f"region_{region}")
        active_states.add(f"r{region}_{'on' if is_on else 'off'}")
    return " ".join(
        state if state in active_states else "!" + state for state in states
    )


def chart_text(name, regions, workload):
    if workload == "switch_config":
        chunks = [
            f'<scxml name="{name}" version="1.0" datamodel="null" initial="config_a" '
            'xmlns="http://www.w3.org/2005/07/scxml">',
        ]
        for side, other in (("a", "b"), ("b", "a")):
            chunks.append(f'  <parallel id="config_{side}">')
            for region in range(regions):
                state = f"{side}_r{region}"
                if region == 0:
                    chunks.append(
                        f'    <state id="{state}">'
                        f'<transition event="swap_config" target="{other}_r0" /></state>'
                    )
                else:
                    chunks.append(f'    <state id="{state}" />')
            chunks.append("  </parallel>")
        return "\n".join((*chunks, "</scxml>", ""))

    transition_events = [
        "toggle" if workload == "toggle_all" else f"toggle_r{region}"
        for region in range(regions)
    ]
    chunks = [
        f'<scxml name="{name}" version="1.0" datamodel="null" initial="all_regions" '
        'xmlns="http://www.w3.org/2005/07/scxml">',
        '  <parallel id="all_regions">',
    ]
    for region, event in enumerate(transition_events):
        off = f"r{region}_off"
        on = f"r{region}_on"
        chunks.extend(
            (
                f'    <state id="region_{region}" initial="{off}">',
                f'      <state id="{off}"><transition event="{event}" target="{on}" /></state>',
                f'      <state id="{on}"><transition event="{event}" target="{off}" /></state>',
                "    </state>",
            )
        )
    chunks.extend(("  </parallel>", "</scxml>", ""))
    return "\n".join(chunks)


def trace_text(regions, workload):
    if workload == "switch_config":

        def configuration(side):
            return " ".join(
                ("" if group == side else "!") + state
                for group in ("a", "b")
                for state in (
                    f"config_{group}",
                    *(f"{group}_r{i}" for i in range(regions)),
                )
            )

        config_a, config_b = (configuration(side) for side in ("a", "b"))
        return f"- {config_a}\nswap_config {config_b}\nswap_config {config_a}\n"

    active = [False] * regions
    lines = ["- " + active_states(regions, active)]
    order = range(regions) if workload == "toggle_one" else (None,)
    for region in order:
        event = f"toggle_r{region}" if region is not None else "toggle"
        if region is None:
            active = [not state for state in active]
        else:
            active[region] = True
        lines.append(event + " " + active_states(regions, active))

    order = reversed(range(regions)) if workload == "toggle_one" else (None,)
    for region in order:
        event = f"toggle_r{region}" if region is not None else "toggle"
        if region is None:
            active = [not state for state in active]
        else:
            active[region] = False
        lines.append(event + " " + active_states(regions, active))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--regions", nargs="+", type=int, required=True)
    parser.add_argument(
        "--workloads",
        nargs="+",
        choices=("toggle_one", "toggle_all", "switch_config"),
        required=True,
    )
    args = parser.parse_args()
    if any(regions < 2 for regions in args.regions):
        parser.error("parallel charts need at least two regions")
    if len(set(args.regions)) != len(args.regions):
        parser.error("region counts must not contain duplicates")
    if len(set(args.workloads)) != len(args.workloads):
        parser.error("workloads must not contain duplicates")

    args.output_dir.mkdir(parents=True, exist_ok=True)
    for regions in args.regions:
        for workload in args.workloads:
            name = f"parallel_r{regions}_{workload}"
            (args.output_dir / f"{name}.scxml").write_text(
                chart_text(name, regions, workload), encoding="utf-8"
            )
            (args.output_dir / f"{name}.trace").write_text(
                trace_text(regions, workload), encoding="utf-8"
            )


if __name__ == "__main__":
    main()
