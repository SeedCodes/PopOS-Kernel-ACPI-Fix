#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/config/upstream.env"

if [[ $# -ne 2 ]]; then
    echo "Usage: $0 SOURCE_ARCHIVE ORIGINAL_AML_DIRECTORY"
    exit 1
fi

ARCHIVE="$(realpath "$1")"
FIRMWARE="$(realpath "$2")"
WORK="$ROOT/build"

if [[ -e "$WORK" ]]; then
    echo "STOP: Build directory already exists."
    exit 1
fi

echo "$SOURCE_SHA256  $ARCHIVE" | sha256sum -c -

mkdir -p "$WORK"/{source,corrected,generated,output}

tar -xJf "$ARCHIVE" \
    --strip-components=1 \
    -C "$WORK/source"

python3 "$ROOT/scripts/correct_firmware.py" \
    --original "$FIRMWARE" \
    --output "$WORK/corrected"

python3 "$ROOT/scripts/generate_headers.py" \
    --original "$FIRMWARE" \
    --corrected "$WORK/corrected" \
    --output "$WORK/generated"

patch -d "$WORK/source" -p1 \
    < "$ROOT/patches/0001-e01-v6.patch"

cp "$WORK/generated/"*.h \
    "$WORK/source/drivers/acpi/acpica/"

cp "$ROOT/config/kernel.config" \
    "$WORK/output/.config"

make -C "$WORK/source" \
    O="$WORK/output" \
    LOCALVERSION=-e01-exp4 \
    olddefconfig

ACTUAL="$(make -s -C "$WORK/source" \
    O="$WORK/output" \
    LOCALVERSION=-e01-exp4 \
    kernelrelease)"

if [[ "$ACTUAL" != "$KERNEL_RELEASE" ]]; then
    echo "Unexpected kernel release: $ACTUAL"
    exit 1
fi

make -C "$WORK/source" \
    O="$WORK/output" \
    LOCALVERSION=-e01-exp4 \
    -j"${JOBS:-$(nproc)}" \
    bzImage modules

sha256sum "$WORK/output/arch/x86/boot/bzImage"

echo "Build completed. Nothing has been installed."
