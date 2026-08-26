#!/usr/bin/env python3
"""Compress a Vial keyboard definition and emit ZMK linkable C symbols."""

from __future__ import annotations

import json
import lzma
import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: generate_vial_definition.py INPUT_JSON OUTPUT_C", file=sys.stderr)
        return 2

    input_path = pathlib.Path(sys.argv[1])
    output_path = pathlib.Path(sys.argv[2])

    definition = json.loads(input_path.read_text(encoding="utf-8"))
    compact = json.dumps(definition, ensure_ascii=False, separators=(",", ":"))
    compressed = lzma.compress(compact.encode("utf-8"), format=lzma.FORMAT_XZ)

    byte_rows = []
    for start in range(0, len(compressed), 12):
        byte_rows.append("    " + ", ".join(f"0x{value:02X}" for value in compressed[start : start + 12]))

    source = "\n".join(
        [
            "/* Generated from a Vial keyboard definition. Do not edit. */",
            "#include <stdint.h>",
            "",
            "const uint8_t zmk_vial_keyboard_def[] = {",
            ",\n".join(byte_rows),
            "};",
            "const uint32_t zmk_vial_keyboard_def_size = sizeof(zmk_vial_keyboard_def);",
            "",
        ]
    )
    output_path.write_text(source, encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
