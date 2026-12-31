# PopOS Kernel ACPI Fix

Experimental firmware-specific Linux kernel correction for
the Lenovo IdeaPad 3 15IAU7 running Pop!_OS.

## Compatibility

| Component | Validated configuration |
|---|---|
| Manufacturer | Lenovo |
| Product identifier | 82RK |
| BIOS | JKCN51WW |
| Operating system | Pop!_OS 26.04 |
| Base kernel | System76 Linux 7.3.9 |
| Experimental kernel | 7.3.9-e01-exp4 |
| Revision | E01 V6 |

## Problem

The tested firmware produces ACPI namespace errors involving
unresolved references and duplicate USB namespace objects.
Brightness-related firmware methods also reference an
undefined WM00 object.

## Approach

V6 performs guarded, in-memory ACPI table replacement before
namespace loading.

It verifies the exact hardware identity and all 18 expected
firmware tables before replacing the DSDT and two SSDTs.

It does not flash or modify the BIOS.

Correction is explicitly enabled using:

    acpi_e01_fix=1

Control mode:

    acpi_e01_fix=0

## Results

| Test | Result |
|---|---|
| ACPI boot error messages | 54 to 0 |
| Function-key ACPI error messages | 234 to 0 |
| Firmware context verification | 18/18 |
| Corrected firmware reproduction | 3/3 |
| Header array reproduction | 21/21 |
| Suspend/resume | Passed one 159-second test |
| Failed system/user units | 0 at validation |

## Build

See docs/BUILD.md.

## Recovery

See docs/RECOVERY.md.

## Limitations

- Validated on one hardware and BIOS configuration.
- Long-term stability is not established.
- Historical intermittent USB errors remain unexplained.
- Other firmware versions are unsupported.
- COSMIC, Bluetooth, AppArmor and updater issues are separate.
- The custom kernel does not automatically inherit upstream
  security updates.
- The packaged build script has not completed a fresh
  end-to-end kernel compilation.
- Bit-identical kernel binaries are not guaranteed.

## Status

Experimental research release, V6.

Not an official Lenovo or System76 product.

Use at your own risk. Preserve a bootable stock kernel.
