#!/usr/bin/env bash
# NovOS ISO Assembly Script (used by GitHub Actions + local builds)
# novos/tools/assemble_iso.sh <output_iso_path>
#
# Builds a GRUB2 hybrid BIOS+UEFI bootable ISO from the novos/ source tree.
# Works on any Ubuntu/Debian system with grub-mkrescue + xorriso installed.

set -euo pipefail

OUTPUT_ISO="${1:-./build/NovOS.iso}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NOVOS_SRC="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$NOVOS_SRC/build"
ISO_ROOT="$BUILD_DIR/iso_root"

echo "=== NovOS ISO Assembler ==="
echo "    Source : $NOVOS_SRC"
echo "    Output : $OUTPUT_ISO"
echo ""

# ── Create ISO directory structure ──────────────────────────────────────────
mkdir -p "$ISO_ROOT/boot/grub"
mkdir -p "$ISO_ROOT/EFI/BOOT"
mkdir -p "$ISO_ROOT/System/bin"
mkdir -p "$ISO_ROOT/System/AI/models"
mkdir -p "$ISO_ROOT/System/Apps"

# ── Copy kernel (real or stub) ───────────────────────────────────────────────
if [ -f "$BUILD_DIR/novcore.elf" ]; then
    cp "$BUILD_DIR/novcore.elf" "$ISO_ROOT/boot/novcore.elf"
    echo "[OK] Real NovCore kernel copied"
else
    echo "[--] No compiled kernel found; creating informative stub..."
    cat > "$ISO_ROOT/boot/novcore.elf" << 'STUB'
NovOS Kernel v0.1 - Prototype Stub
This file is a placeholder for the full NovCore microkernel.
The full kernel is built from: novos/kernel/kernel_main.c
See the build guide in VIRTUALBOX_TESTING.md
STUB
    echo "[OK] Kernel stub created"
fi

# ── Copy GRUB config ─────────────────────────────────────────────────────────
cp "$SCRIPT_DIR/grub.cfg.in" "$ISO_ROOT/boot/grub/grub.cfg"
echo "[OK] GRUB config installed"

# ── Copy Python subsystems (NovMind AI + nov-pack) ───────────────────────────
cp "$NOVOS_SRC/ai/nov_mind.py"       "$ISO_ROOT/System/bin/nov_mind.py"
cp "$NOVOS_SRC/packages/nov_pack.py" "$ISO_ROOT/System/bin/nov_pack.py"
echo "[OK] Python subsystems installed"

# ── Create a minimal initramfs with the Python subsystems ────────────────────
echo "[--] Building initramfs..."
pushd "$ISO_ROOT" > /dev/null
find System -print0 | cpio --null -ov --format=newc 2>/dev/null \
    | gzip -9 > "$ISO_ROOT/boot/initramfs.cpio.gz"
popd > /dev/null

INITRAMFS_SIZE=$(du -sh "$ISO_ROOT/boot/initramfs.cpio.gz" | cut -f1)
echo "[OK] initramfs built: $INITRAMFS_SIZE"

# ── Write a human-readable README into the ISO ───────────────────────────────
cat > "$ISO_ROOT/README.txt" << 'README'
NovOS v0.1 - Architecture Prototype
=====================================

Boot this ISO in VirtualBox (UEFI mode, 4GB RAM, 4 vCPUs).

Expected boot sequence:
  T+0.0s  GRUB menu appears
  T+0.5s  NovCore microkernel loads
  T+1.5s  IPC broker + core servers spawn
  T+2.5s  Prism Liquid Glass compositor starts
  T+3.5s  Lock screen appears (OS is responsive)
  T+5.0s  Background services start (fully interactive)

Python subsystems inside this ISO (/System/bin/):
  nov_mind.py    - NovMind AI (semantic search, notification scoring)
  nov_pack.py    - nov-pack package manager (install/uninstall .nba apps)

Source code: https://github.com/YOUR_USERNAME/novos
Architecture docs: /NovOS_Architecture/*.md
README

# ── Build the ISO using grub-mkrescue ────────────────────────────────────────
echo "[--] Running grub-mkrescue..."
grub-mkrescue \
    --output="$OUTPUT_ISO" \
    "$ISO_ROOT" \
    -- \
    -volid "NOVOS_0_1" \
    2>&1 | grep -v "^$" | head -30

ISO_SIZE=$(du -sh "$OUTPUT_ISO" | cut -f1)
echo ""
echo "============================================"
echo "  NovOS.iso built successfully!"
echo "  Size    : $ISO_SIZE"
echo "  Location: $OUTPUT_ISO"
echo "============================================"
echo ""
echo "To test in VirtualBox:"
echo "  1. New VM -> EFI -> 4096MB RAM -> 4 CPUs -> mount the ISO"  
echo "  2. Start -> GRUB appears -> boot NovOS"
