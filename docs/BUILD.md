# Build instructions

## Requirements

A compatible Linux build environment with Python 3,
GNU Make, GCC, binutils, patch, xz-utils, bison, flex,
dwarves, libelf-dev, libssl-dev, libdw-dev,
liblzma-dev, gawk and standard kernel build dependencies.

Obtain the exact System76 kernel source archive specified
in config/upstream.env through the distribution source
package repository.

The build script verifies its SHA-256 fingerprint.

## Firmware input

Supply locally extracted, unmodified firmware tables:

    DSDT.aml
    SSDT1.aml through SSDT17.aml

The exact expected sizes and hashes are recorded in
config/firmware-manifest.json.

Extract tables while running the unmodified stock kernel.
Tables extracted from an active corrected kernel will not
match the original firmware fingerprints.

The correction utility refuses mismatched input.

## Build

    ./scripts/build.sh /path/to/source.tar.xz /path/to/original-aml

The script prepares and compiles the source without
installing anything.

Kernel image:

    build/output/arch/x86/boot/bzImage

Signing keys are generated or supplied locally.
Never publish private signing keys.

The original V6 build succeeded. This newly packaged
build workflow has not been compilation-tested.
