# Installation and recovery precautions

Do not replace the stock kernel or its initramfs.

A custom installation requires:

1. A separate kernel release and matching modules.
2. An initramfs generated for that release.
3. A separate EFI directory and bootloader entry.
4. A verified, independently bootable stock kernel.
5. Recovery media and backups.

The experimental kernel supports:

    acpi_e01_fix=0

This disables the E01 correction while retaining the
experimental kernel itself.

For complete rollback, boot the original stock kernel.

If no stock menu entry is available, restore it from
verified recovery media or the distribution kernel tools.

Do not delete the experimental kernel while it is running.
Do not modify Windows EFI files.

Secure Boot and lockdown restrictions must be respected.
This project does not provide a bypass.

No automated installation script is supplied in this release.
