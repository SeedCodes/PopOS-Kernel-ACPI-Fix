#!/usr/bin/env python3
"""Reproduce the validated E01 V6 firmware corrections locally."""

import argparse
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parent.parent

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--original", required=True, type=Path)
parser.add_argument("--output", required=True, type=Path)
args = parser.parse_args()

manifest = json.loads(
    (root / "config/firmware-manifest.json").read_text()
)
edits = json.loads(
    (root / "config/firmware-edits.json").read_text()
)

def verify(name, data, expected):
    if len(data) != expected["size"]:
        raise ValueError(f"{name}: incorrect size")

    if hashlib.sha256(data).hexdigest() != expected["sha256"]:
        raise ValueError(f"{name}: SHA256 mismatch")

    if int.from_bytes(data[4:8], "little") != len(data):
        raise ValueError(f"{name}: incorrect table length")

    if sum(data) % 256:
        raise ValueError(f"{name}: invalid checksum")

original = {}

for name, expected in manifest["original"].items():
    data = (args.original / f"{name}.aml").read_bytes()
    verify(name, data, expected)
    original[name] = data

results = {}

for name, operations in edits.items():
    data = bytearray(original[name])

    for edit in sorted(
        operations,
        key=lambda item: item["offset"],
        reverse=True
    ):
        offset = edit["offset"]
        remove = edit["remove"]
        data[offset:offset+remove] = bytes.fromhex(
            edit["insert_hex"]
        )

    verify(name, data, manifest["corrected"][name])
    results[name] = data

args.output.mkdir(parents=True, exist_ok=True)

for name, data in results.items():
    (args.output / f"{name}.aml").write_bytes(data)
    print(f"PASS: {name}: corrected and verified")
