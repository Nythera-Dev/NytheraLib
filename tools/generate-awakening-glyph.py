"""Convert the source glyph's SVG commands into the native renderer's path data."""

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

svg = ET.parse(sys.argv[1]).getroot()
(path,) = svg.findall(".//{http://www.w3.org/2000/svg}path")
x, y, width, height = map(float, svg.attrib["viewBox"].split())
if (x, y) != (0, 0) or any("transform" in element.attrib for element in svg.iter()):
    raise ValueError("Awakening expects an untransformed glyph in a zero-origin viewBox.")

# The reveal maps the current source contours by command index. Reject a
# structural change at build time so those indices can be reviewed together.
# Scientific notation is part of a coordinate, not a separate path command.
commands = re.findall(r"([MCLz])([^MCLz]*)", path.attrib["d"])
expected_types = (
    "MCCCCCCCLLCCCCCCCCCCCCCCCCCCCCLLCCCCCLLCCCCCCCCCCCCCLLCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCLLCCCCCCCCCz"
    "MCCCCCCCCCCCzMCCCCCCLLCLLCCCzMCLLCCCCCCCCCCzMCCCCCCCCCCCCCCz"
)
if "".join(kind for kind, _ in commands) != expected_types:
    raise ValueError("Nythera glyph contours changed. Review the Awakening branch ranges.")

lines = [
    "// Generated from assets/nythera-glyph-vector.svg.",
    f"constexpr Point kViewBox{{{width}, {height}}};",
    "constexpr Command kCommands[]{",
]
for kind, coordinates in commands:
    values = list(map(float, coordinates.split()))
    if len(values) != {"M": 2, "L": 2, "C": 6, "z": 0}[kind]:
        raise ValueError(f"Unexpected coordinates for {kind}")
    values = [repr(value) for value in values]
    values = [f"{{{x}, {y}}}" for x, y in zip(values[::2], values[1::2])]
    if kind in ("M", "L"):
        values = ["{}", "{}", *values]
    if kind == "z":
        values = ["{}", "{}", "{}"]
    lines.append(f"    {{'{kind}', {', '.join(values)}}},")
lines += ["};", ""]
Path(sys.argv[2]).write_text("\n".join(lines), encoding="utf-8")
