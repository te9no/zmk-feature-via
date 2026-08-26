import json
import lzma
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest


REPOSITORY_ROOT = pathlib.Path(__file__).resolve().parents[1]
GENERATOR = REPOSITORY_ROOT / "scripts" / "generate_vial_definition.py"


class GenerateVialDefinitionTest(unittest.TestCase):
    def test_generated_blob_round_trips_compact_json(self):
        definition = {
            "name": "Pipette test",
            "vendorId": "0x2FE3",
            "productId": "0x0100",
            "matrix": {"rows": 1, "cols": 2},
            "layouts": {
                "keymap": [
                    {"x": 0, "y": 0, "matrix": [0, 0]},
                    {"x": 1, "y": 0, "matrix": [0, 1]},
                ]
            },
        }

        with tempfile.TemporaryDirectory() as directory:
            directory_path = pathlib.Path(directory)
            input_path = directory_path / "vial.json"
            output_path = directory_path / "definition.c"
            input_path.write_text(json.dumps(definition), encoding="utf-8")

            subprocess.run(
                [sys.executable, str(GENERATOR), str(input_path), str(output_path)],
                check=True,
            )

            generated = output_path.read_text(encoding="utf-8")
            blob = bytes(int(value, 16) for value in re.findall(r"0x([0-9A-F]{2})", generated))
            decoded = json.loads(lzma.decompress(blob).decode("utf-8"))

            self.assertEqual(decoded, definition)
            self.assertIn(
                "const uint32_t zmk_vial_keyboard_def_size = sizeof(zmk_vial_keyboard_def);",
                generated,
            )


if __name__ == "__main__":
    unittest.main()
