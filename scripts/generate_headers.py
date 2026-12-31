#!/usr/bin/env python3
"""Generate V6 headers from locally supplied firmware tables."""

import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--original", type=Path, required=True)
parser.add_argument("--corrected", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()

manifest = json.loads(
    (ROOT / "config/firmware-manifest.json").read_text()
)

def verify(directory, name, expected):
    path = directory / f"{name}.aml"
    data = path.read_bytes()

    if len(data) != expected["size"]:
        raise ValueError(f"{name}: unexpected size")

    if hashlib.sha256(data).hexdigest() != expected["sha256"]:
        raise ValueError(f"{name}: SHA256 mismatch")

    signature = b"DSDT" if name == "DSDT" else b"SSDT"

    if data[:4] != signature:
        raise ValueError(f"{name}: invalid signature")

    if int.from_bytes(data[4:8], "little") != len(data):
        raise ValueError(f"{name}: invalid table length")

    if sum(data) % 256:
        raise ValueError(f"{name}: invalid checksum")

    print(f"PASS: {path.name}")
    return data

def array(name, data, constant=False):
    qualifier = "const " if constant else ""
    lines = [
        f"static {qualifier}unsigned char "
        f"{name}[] __aligned(8) = {{"
    ]

    for offset in range(0, len(data), 16):
        chunk = data[offset:offset + 16]
        lines.append(
            "    " + ", ".join(f"0x{b:02x}" for b in chunk) + ","
        )

    lines.append("};")
    return "\n".join(lines)

original = {
    name: verify(args.original, name, expected)
    for name, expected in manifest["original"].items()
}

corrected = {
    name: verify(args.corrected, name, expected)
    for name, expected in manifest["corrected"].items()
}

context = [
    "#ifndef E01_ACPI_CONTEXT_V4_H",
    "#define E01_ACPI_CONTEXT_V4_H"
]

for name, data in original.items():
    context.append(array(f"e01_ctx_{name.lower()}", data, True))

context.extend([
    "struct e01_expected_table {",
    "    const unsigned char *data;",
    "    size_t size;",
    "};",
    "static const struct e01_expected_table e01_expected[] = {"
])

for name in original:
    symbol = f"e01_ctx_{name.lower()}"
    context.append(f"    {{ {symbol}, sizeof({symbol}) }},")

context.extend(["};", "#endif", ""])

payloads = [
    "#ifndef E01_ACPI_PAYLOADS_V4_H",
    "#define E01_ACPI_PAYLOADS_V4_H"
]

for name in ("SSDT13", "SSDT14", "DSDT"):
    payloads.append(
        array(f"e01_replacement_{name.lower()}", corrected[name])
    )

payloads.extend(["#endif", ""])

args.output.mkdir(parents=True, exist_ok=True)

(args.output / "e01_acpi_context.h").write_text(
    "\n".join(context)
)
(args.output / "e01_acpi_payloads.h").write_text(
    "\n".join(payloads)
)

print("PASS: Both firmware headers generated")
