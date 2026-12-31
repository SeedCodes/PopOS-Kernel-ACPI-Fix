# V6 validation

Validation date: 2026-12-31.

## Control experiment

- Kernel: 7.3.9-e01-exp4
- Parameter: acpi_e01_fix=0
- ACPI boot error messages: 54
- Kernel taint: 0

## Correction experiment

- Same kernel and initramfs
- Parameter: acpi_e01_fix=1
- ACPI boot error messages: 0
- All 18 expected firmware tables verified
- Three tables replaced
- Kernel taint: 256, expected for ACPI table override

## Functional checks

Brightness, volume, keyboard, touchpad, charger,
audio devices, camera and USB enumeration were checked.

A 159-second s2idle suspend/resume test completed
without new kernel errors.

Bluetooth functionality was not exhaustively tested.
USB sustained transfer integrity was not tested.

## Publication reproduction checks

- Original-to-V6 source patch: byte-identical reproduction.
- Corrected AML tables: 3/3 byte-identical reproduction.
- Embedded firmware arrays: 21/21 byte-identical reproduction.

These results do not establish long-term reliability
or compatibility with other firmware revisions.
