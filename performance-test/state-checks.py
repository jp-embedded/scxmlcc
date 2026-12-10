"""Generate C++ state queries from the shared chart for the scxmlcc adapter."""

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path


def main(chart, output):
    prefix = "{http://www.w3.org/2005/07/scxml}"
    entries = []
    for element in ET.parse(chart).iter():
        if element.tag not in {
            prefix + kind for kind in ("state", "parallel", "final")
        }:
            continue
        state = element.attrib["id"]
        if not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", state):
            raise SystemExit(f"Non-portable state identifier: {state}")
        entries.append(
            f'if (state == "{state}") return machine.model.In<Chart::state_{state}>();\n'
        )
    Path(output).write_text("".join(entries), encoding="utf-8")


if __name__ == "__main__":
    main(*sys.argv[1:])
