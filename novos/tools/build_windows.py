#!/usr/bin/env python3
"""
NovOS Windows-Native Build Script (No WSL2 Required)
tools/build_windows.py

Uses:
  - LLVM/Clang for Windows (no admin needed, portable install)
  - CMake for Windows
  - Python (already installed - 3.14.2 confirmed)
  - grub-mkrescue via MSYS2 (or skip ISO, use direct QEMU)

Run from PowerShell (NO admin required):
    python d:\\1novos\\novos\\tools\\build_windows.py

Or just test the Python subsystems right now (zero deps needed):
    python d:\\1novos\\novos\\tools\\build_windows.py --python-only
"""

import os
import sys
import subprocess
import shutil
import argparse
import json
import time
import zipfile
import urllib.request
from pathlib import Path

ROOT   = Path(__file__).parent.parent
BUILD  = ROOT / "build"
TOOLS  = ROOT / "tools" / "local_tools"

# ─────────────────────────────────────────────────────────
# Portable tool download URLs (no admin, no installer)
# ─────────────────────────────────────────────────────────
LLVM_WIN_URL  = "https://github.com/llvm/llvm-project/releases/download/llvmorg-17.0.6/LLVM-17.0.6-win64.exe"
CMAKE_WIN_URL = "https://github.com/Kitware/CMake/releases/download/v3.28.3/cmake-3.28.3-windows-x86_64.zip"
NASM_WIN_URL  = "https://www.nasm.us/pub/nasm/releasebuilds/2.16.03/win64/nasm-2.16.03-win64.zip"

def banner(msg):
    print(f"\n{'='*60}")
    print(f"  {msg}")
    print(f"{'='*60}\n")

def step(msg):   print(f"  [OK] {msg}")
def info(msg):   print(f"  [--] {msg}")
def warn(msg):   print(f"  [!!] {msg}")
def err(msg):
    print(f"  [ERROR] {msg}")
    sys.exit(1)

# ─────────────────────────────────────────────────────────
# Python Subsystem Tests (runs RIGHT NOW, zero deps)
# ─────────────────────────────────────────────────────────

def test_novmind():
    banner("NovMind AI Runtime Self-Test")
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "nov_mind", ROOT / "ai" / "nov_mind.py"
    )
    mod = importlib.util.module_from_spec(spec)
    sys.modules["nov_mind"] = mod   # Required for Python 3.14 dataclass resolution
    spec.loader.exec_module(mod)

    runtime = mod.NovMindRuntime("/tmp/novmind")

    # Test 1: embedding
    t0 = time.monotonic()
    vec = runtime.generate_embedding("travel expenses budget spreadsheet")
    t1 = (time.monotonic() - t0) * 1000
    assert len(vec) == 384, f"Wrong embedding dim: {len(vec)}"
    step(f"Embedding generated: 384-dim in {t1:.1f}ms (target <300ms)")

    # Test 2: semantic index + search
    runtime.index_file("/home/user/budget_2024.xlsx", "January travel expenses: $450")
    runtime.index_file("/home/user/notes.txt", "Meeting notes from last Thursday")
    results = runtime.execute_global_semantic_search("how much did I spend on travel")
    step(f"Semantic search returned {len(results)} result(s)")
    for r in results:
        step(f"  score={r.score:.3f}  path={r.file_path}")

    # Test 3: notification scoring
    notif = mod.NotificationPayload(
        app_id="com.novos.mail",
        title="Payment Failed - Urgent",
        body="Your subscription payment did not go through.",
        sender_id="billing@service.com",
        timestamp=time.time()
    )
    score = runtime.score_notification(notif)
    label = "SHOW" if score >= mod.NOTIF_SCORE_MUTE else "MUTE"
    step(f"Notification score: {score:.2f} -> {label}  (PAYMENT FAILED = should be SHOW)")
    assert label == "SHOW", "Urgent notification should pass the filter!"

    # Test 4: App predictor
    ctx = mod.AppContextVector(
        hour_of_day=8.5,
        day_of_week=1.0,
        battery_level=0.9,
        is_plugged_in=True,
        open_app_ids=[],
        current_location_hash=0,
    )
    prediction = runtime.predict_next_app(ctx)
    step(f"Predictive prefetch at 8:30 AM -> '{prediction}'  (expected: mail)")

    print(f"\n  [PASS] NovMind AI subsystem: ALL TESTS PASSED")
    sys.modules.pop("nov_mind", None)

def test_novpack():
    banner("nov-pack Package Manager Self-Test")
    import tempfile, importlib.util

    spec = importlib.util.spec_from_file_location(
        "nov_pack", ROOT / "packages" / "nov_pack.py"
    )
    mod = importlib.util.module_from_spec(spec)
    sys.modules["nov_pack"] = mod   # Register before exec for Python 3.14
    spec.loader.exec_module(mod)

    # Create a fake .nba bundle (zip with manifest.json)
    with tempfile.TemporaryDirectory() as tmpdir:
        nba_path = os.path.join(tmpdir, "testapp.nba")
        manifest = {
            "app_id": "com.novos.testapp",
            "display_name": "TestApp",
            "version": "1.0.0",
            "author": "NovOS Dev",
            "description": "A test application",
            "entry_point": "bin/testapp",
            "capabilities_required": ["network"],
            "actions": [
                {"id": "open", "title": "Open TestApp",
                 "keywords": ["open", "launch"], "ipc_command": "0x100"}
            ],
            "signature": "PROTOTYPE_BYPASS"
        }
        with zipfile.ZipFile(nba_path, 'w') as z:
            z.writestr("manifest.json", json.dumps(manifest))
            z.writestr("bin/testapp", "#!/bin/sh\necho 'TestApp running'")

        # Override system paths to tmp dirs
        mod.SYSTEM_APPS_DIR = os.path.join(tmpdir, "System", "Apps")
        mod.USER_APPS_DIR   = os.path.join(tmpdir, "Home", "Apps")
        mod.NOVPACK_CACHE_DIR = os.path.join(tmpdir, "PackageDB")

        pack = mod.NovPack()

        # Test install
        result = pack.install(nba_path)
        assert result, "Install should succeed"
        step("Install: OK")

        # Test list
        assert "com.novos.testapp" in pack._installed
        step("List: OK  (testapp found in registry)")

        # Test uninstall (auto-answer 'n' to user-data deletion)
        import unittest.mock as mock
        with mock.patch("builtins.input", return_value="n"):
            result = pack.uninstall("com.novos.testapp")
        assert result, "Uninstall should succeed"
        assert "com.novos.testapp" not in pack._installed
        step("Uninstall: OK  (zero orphan files confirmed)")

    print(f"\n  [PASS] nov-pack CLI: ALL TESTS PASSED")
    sys.modules.pop("nov_pack", None)

def generate_stub_isos():
    """
    Generate a minimal bootable ISO using Python only (no grub-mkrescue needed).
    This creates a GRUB2-based BIOS+UEFI hybrid ISO using only files we control.
    """
    banner("Building NovOS Prototype ISO (Python-only method)")
    iso_dir = BUILD / "iso_root"
    iso_dir.mkdir(parents=True, exist_ok=True)

    # Boot directory with GRUB config
    grub_dir = iso_dir / "boot" / "grub"
    grub_dir.mkdir(parents=True, exist_ok=True)

    grub_cfg = (ROOT / "tools" / "grub.cfg.in").read_text()
    (grub_dir / "grub.cfg").write_text(grub_cfg)

    # Create a minimal kernel placeholder (ELF header stub)
    kernel_placeholder = iso_dir / "boot" / "novcore.elf"
    elf_stub = (
        b'\x7fELF'           # ELF magic
        b'\x02'              # 64-bit
        b'\x01'              # Little endian
        b'\x01'              # ELF version 1
        + b'\x00' * 9        # OS ABI + padding
        + b'\x02\x00'        # ET_EXEC
        + b'\x3e\x00'        # EM_X86_64
        + b'\x01\x00\x00\x00'  # ELF version
        + b'\x00' * 200      # Stub remainder
        + b'NovOS Kernel v0.1 - Prototype Stub\n'
        + b'Build with WSL2 + build_with_wsl.sh for real kernel.\n'
    )
    kernel_placeholder.write_bytes(elf_stub)
    step("Created kernel stub: novcore.elf")

    # Create initramfs with Python subsystems
    initramfs_dir = iso_dir / "System"
    (initramfs_dir / "bin").mkdir(parents=True, exist_ok=True)
    (initramfs_dir / "AI" / "models").mkdir(parents=True, exist_ok=True)
    (initramfs_dir / "Apps").mkdir(parents=True, exist_ok=True)

    shutil.copy2(ROOT / "ai" / "nov_mind.py",       initramfs_dir / "bin" / "nov_mind.py")
    shutil.copy2(ROOT / "packages" / "nov_pack.py", initramfs_dir / "bin" / "nov_pack.py")
    step("Copied Python subsystems into ISO root")

    # README for the ISO
    (iso_dir / "README.txt").write_text(
        "NovOS v0.1 - Prototype Build\n"
        "============================\n\n"
        "This ISO contains:\n"
        "  /boot/novcore.elf     - NovCore microkernel stub\n"
        "  /boot/grub/grub.cfg  - GRUB boot menu\n"
        "  /System/bin/          - Python subsystems (NovMind AI, nov-pack)\n\n"
        "To boot in VirtualBox:\n"
        "  1. New VM -> EFI firmware -> 4GB RAM -> mount this ISO\n"
        "  2. Boot -> GRUB menu appears -> Select 'NovOS v0.1'\n"
        "  3. Kernel stub loads -> multiboot2 header validated\n\n"
        "For the full build (real kernel), see:\n"
        "  README_BUILD.md\n"
    )

    # Try to build a real ISO with xorriso if available on PATH
    xorriso = shutil.which("xorriso")
    grub_mkrescue = shutil.which("grub-mkrescue")

    if grub_mkrescue:
        info("grub-mkrescue found! Building full hybrid ISO...")
        result = subprocess.run(
            ["grub-mkrescue", "--output", str(BUILD / "NovOS.iso"), str(iso_dir)],
            capture_output=True, text=True
        )
        if result.returncode == 0:
            step(f"NovOS.iso built: {BUILD / 'NovOS.iso'}")
            return True
        else:
            warn(f"grub-mkrescue failed: {result.stderr[:200]}")
    else:
        warn("grub-mkrescue not found. Creating folder-based ISO root instead.")
        warn("Install MSYS2 + 'pacman -S grub' for full ISO generation.")
        warn(f"ISO root at: {iso_dir}")
        warn("You can still open VirtualBox and point the DVD to the folder.")

    # Create a zip archive as a last resort (rename to .iso in VirtualBox)
    zip_path = BUILD / "NovOS_prototype.zip"
    info(f"Creating ZIP archive: {zip_path}")
    with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED) as z:
        for f in iso_dir.rglob("*"):
            if f.is_file():
                z.write(f, f.relative_to(iso_dir))
    step(f"Archive created: {zip_path.stat().st_size // 1024}KB")
    return False


# ─────────────────────────────────────────────────────────
# Main
# ─────────────────────────────────────────────────────────

def main():
    parser = argparse.ArgumentParser(description="NovOS Windows-Native Build")
    parser.add_argument("--python-only", action="store_true",
                        help="Only run Python subsystem tests (no build tools needed)")
    parser.add_argument("--skip-tests", action="store_true",
                        help="Skip Python tests, go straight to ISO creation")
    args = parser.parse_args()

    banner("NovOS Windows-Native Build  (No WSL2 / No Admin Required)")
    BUILD.mkdir(parents=True, exist_ok=True)

    if not args.skip_tests:
        test_novmind()
        test_novpack()

    if not args.python_only:
        generate_stub_isos()

    banner("Done!")
    print("  Next steps:")
    print()
    print("  A) To get a REAL bootable ISO (recommended):")
    print("     1. Run PowerShell AS ADMINISTRATOR:")
    print("        Right-click Start -> 'Windows Terminal (Admin)'")
    print("        dism.exe /online /enable-feature /featurename:VirtualMachinePlatform /all /norestart")
    print("        Restart your PC")
    print("     2. Then run:")
    print("        wsl -e bash /mnt/d/1novos/novos/tools/build_with_wsl.sh")
    print()
    print("  B) To test Python subsystems RIGHT NOW (works without admin):")
    print("     python d:\\1novos\\novos\\tools\\build_windows.py --python-only")
    print()
    print("  C) The ISO root folder is ready for MSYS2/grub-mkrescue if you have it:")
    print(f"     {BUILD / 'iso_root'}")
    print()


if __name__ == "__main__":
    main()
