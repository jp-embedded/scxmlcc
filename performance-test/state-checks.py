"""Generate C++ state queries or event lookups for the scxmlcc adapter."""

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path


PREFIX = "{http://www.w3.org/2005/07/scxml}"


def state_queries(chart):
    entries = []
    for element in ET.parse(chart).iter():
        if element.tag not in {
            PREFIX + kind for kind in ("state", "parallel", "final")
        }:
            continue
        state = element.attrib["id"]
        if not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", state):
            raise SystemExit(f"Non-portable state identifier: {state}")
        entries.append(
            f'if (state == "{state}") return machine.model.In<Chart::state_{state}>();\n'
        )
    return entries


def event_lookups(chart):
    events = set()
    for transition in ET.parse(chart).iter(PREFIX + "transition"):
        for descriptor in transition.get("event", "").split():
            if re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", descriptor):
                events.add(descriptor)
    return [
        f'if (event == "{e}") return &Chart::state::event_{e};\n'
        for e in sorted(events)
    ]


def main(chart, output, mode="states"):
    entries = {"states": state_queries, "events": event_lookups}[mode](chart)
    Path(output).write_text("".join(entries), encoding="utf-8")


if __name__ == "__main__":
    main(*sys.argv[1:])
