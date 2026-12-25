#!/usr/bin/env python3
"""Turns the SVG files in this folder into images.hpp. Run it again after changing an icon.

Needs the Python packages cairosvg and pillow.
"""

import io
import pathlib

import cairosvg
from PIL import Image

SIZE = 24
ICONS = ["webcam", "cloud-outline", "wifi", "home-outline", "tune-vertical", "album", "cog-outline",
         "file-outline", "bell-outline", "lightbulb-outline", "power"]

folder = pathlib.Path(__file__).resolve().parent
output = [
    "// Made by make_images.py from the SVG files in this folder. Do not edit.",
    "// Material Design Icons by Pictogrammers, Apache License 2.0. See LICENSE in this folder.",
    "",
    "#pragma once",
    "",
    "#include <cstdint>",
    "",
    "namespace icons {",
    f"inline constexpr int size = {SIZE};",
    "// How opaque each pixel is, row by row.",
]
for name in ICONS:
    picture = cairosvg.svg2png(url=str(folder / f"{name}.svg"), output_width=SIZE, output_height=SIZE)
    pixels = Image.open(io.BytesIO(picture)).convert("RGBA").getchannel("A").tobytes()
    output.append(f"inline constexpr uint8_t {name.replace('-', '_')}[size * size]{{")
    for row in range(SIZE):
        output.append("    " + ",".join(str(value) for value in pixels[row * SIZE:(row + 1) * SIZE]) + ",")
    output.append("};")
output.append("}")
(folder / "images.hpp").write_text("\n".join(output) + "\n", newline="\n")
