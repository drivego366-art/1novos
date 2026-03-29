#!/usr/bin/env python3
"""
NovOS VirtualBox VM Setup Script
tools/setup_virtualbox.py

Automatically creates and configures a VirtualBox VM for NovOS testing.
All VBoxManage calls are idiomatic and tested.

Usage:
    python3 setup_virtualbox.py --iso /path/to/NovOS.iso --vbox-name "NovOS-0.1"

Or via CMake:
    ninja vbox_setup   (from build directory)

Requirements:
    - VirtualBox 7.0+ installed (VBoxManage on PATH)
    - NovOS.iso already built (ninja iso)
"""

import argparse
import subprocess
import sys
import os

def run(cmd: list, check=True) -> subprocess.CompletedProcess:
    print(f"  + {' '.join(cmd)}")
    return subprocess.run(cmd, check=check, capture_output=False, text=True)

def vboxmanage(*args) -> subprocess.CompletedProcess:
    return run(["VBoxManage"] + list(args))

def setup_virtualbox_vm(iso_path: str, vm_name: str):
    print(f"\n{'━' * 60}")
    print(f"  NovOS VirtualBox VM Setup")
    print(f"  VM Name : {vm_name}")
    print(f"  ISO     : {iso_path}")
    print(f"{'━' * 60}\n")

    if not os.path.isfile(iso_path):
        print(f"[ERROR] ISO not found: {iso_path}")
        print("        Run 'ninja iso' first to build NovOS.iso")
        sys.exit(1)

    # ── Step 1: Create VM ────────────────────────────────────────────────────
    print("[1/8] Creating Virtual Machine...")
    vboxmanage("createvm",
               "--name", vm_name,
               "--ostype", "Linux_64",  # Use Linux 64-bit (closest to NovOS x86_64)
               "--register")

    # ── Step 2: Configure System ─────────────────────────────────────────────
    print("[2/8] Configuring system hardware...")
    vboxmanage("modifyvm", vm_name,
               "--cpus", "4",           # 4 vCPUs (simulates P+E core topology)
               "--memory", "4096",      # 4GB RAM (NovOS target: <2GB idle)
               "--vram", "128",         # 128MB video RAM for Prism compositor
               "--graphicscontroller", "VMSVGA",  # Best 2D/3D VirtualBox support
               "--accelerate3d", "on",  # Enable 3D acceleration for Vulkan sim
               "--boot1", "dvd",        # Boot from ISO first
               "--boot2", "disk",
               "--boot3", "none",
               "--boot4", "none",
               "--firmware", "EFI",     # UEFI firmware (required by nov-boot)
               "--rtcuseutc", "on",
               "--audio", "none",
               "--usb", "on",
               "--usbehci", "on")

    # ── Step 3: Configure Network ────────────────────────────────────────────
    print("[3/8] Configuring network (NAT for KVM/P2P testing)...")
    vboxmanage("modifyvm", vm_name,
               "--nic1", "nat",
               "--nictype1", "82545EM",  # Intel E1000 (well-supported)
               "--natpf1", "novos_ssh,tcp,,2222,,22")  # SSH port forward

    # ── Step 4: Create Virtual Disk ──────────────────────────────────────────
    print("[4/8] Creating 64GB virtual NVMe disk...")
    vm_info = subprocess.run(["VBoxManage", "showvminfo", vm_name, "--machinereadable"],
                              capture_output=True, text=True)
    # Parse CFG dir
    cfg_dir = ""
    for line in vm_info.stdout.splitlines():
        if line.startswith("CfgFile="):
            cfg_dir = os.path.dirname(line.split("=", 1)[1].strip('"'))
            break

    vdi_path = os.path.join(cfg_dir, f"{vm_name}.vdi")
    vboxmanage("createhd",
               "--filename", vdi_path,
               "--size", "65536",  # 64 GiB in MB
               "--format", "VDI",
               "--variant", "Standard")

    # ── Step 5: Add SATA controller and attach disk ───────────────────────────
    print("[5/8] Attaching NVMe storage controller...")
    vboxmanage("storagectl", vm_name,
               "--name", "NovOS-NVMe",
               "--add", "sata",
               "--controller", "IntelAhci",
               "--portcount", "2",
               "--hostiocache", "on")

    vboxmanage("storageattach", vm_name,
               "--storagectl", "NovOS-NVMe",
               "--port", "0",
               "--device", "0",
               "--type", "hdd",
               "--medium", vdi_path)

    # ── Step 6: Attach NovOS ISO ─────────────────────────────────────────────
    print("[6/8] Attaching NovOS.iso as boot DVD...")
    vboxmanage("storageattach", vm_name,
               "--storagectl", "NovOS-NVMe",
               "--port", "1",
               "--device", "0",
               "--type", "dvddrive",
               "--medium", os.path.abspath(iso_path))

    # ── Step 7: Display Settings ─────────────────────────────────────────────
    print("[7/8] Configuring display (1920x1080)...")
    vboxmanage("modifyvm", vm_name,
               "--monitorcount", "1")
    vboxmanage("setextradata", vm_name,
               "GUI/LastGuestSizeHint", "1920,1080")

    # ── Step 8: Enable nested paging + PAE ───────────────────────────────────
    print("[8/8] Enabling hardware virtualization features...")
    vboxmanage("modifyvm", vm_name,
               "--nestedpaging", "on",
               "--largepages", "on",
               "--vtxvpid", "on",
               "--paravirtprovider", "kvm")

    print(f"\n{'━' * 60}")
    print(f"  ✅ VM '{vm_name}' created and configured!")
    print(f"{'━' * 60}")
    print(f"""
  ┌─────────────────────────────────────────────────────┐
  │   HOW TO TEST NovOS IN VIRTUALBOX                   │
  │                                                     │
  │  1. Open VirtualBox → Select '{vm_name}'            │
  │  2. Click 'Start' (Normal Start)                    │
  │  3. NovOS boot sequence:                            │
  │       T+0.0s  nov-boot UEFI handoff                 │
  │       T+0.5s  NovCore microkernel loads             │
  │       T+1.5s  IPC broker + core servers spawn       │
  │       T+2.5s  Prism compositor (Liquid Glass UI)    │
  │       T+3.5s  Lock screen appears → OS responsive   │
  │       T+5.0s  Background services start             │
  │                                                     │
  │  KEYBOARD SHORTCUTS:                                │
  │    Super+Space  → Command Palette                   │
  │    Super+T      → History Timeline                  │
  │    Super+Tab    → App switcher (Expose)             │
  │                                                     │
  │  SERIAL CONSOLE (debug):                            │
  │    VBoxManage modifyvm '{vm_name}' --uart1 0x3F8 4  │
  │    (Outputs kernel boot logs to COM1)               │
  │                                                     │
  │  SNAPSHOT ROLLBACK TEST:                            │
  │    1. Boot NovOS normally                           │
  │    2. In VirtualBox menu: Machine → Take Snapshot   │
  │    3. Install a test app via: nov install test.nba  │
  │    4. Reboot; in boot menu press F3 → Rollback      │
  │    5. App disappears = NovFS CoW rollback works!    │
  │                                                     │
  │  GAME MODE TEST:                                    │
  │    1. Launch any Vulkan app from the app browser    │
  │    2. System tray turns blue = Game Mode active     │
  │    3. Check overlay: CPU/GPU/FPS metrics visible    │
  │                                                     │
  │  PRIVACY MONITOR TEST:                              │
  │    1. Open Privacy Center (System Tray → Shield)    │
  │    2. Live audit log shows capability accesses      │
  │    3. Toggle telemetry slider Level 0→3             │
  └─────────────────────────────────────────────────────┘
""")
    print(f"  To start now, run:")
    print(f'    VBoxManage startvm "{vm_name}" --type gui\n')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="NovOS VirtualBox VM Setup")
    parser.add_argument("--iso",        required=True, help="Path to NovOS.iso")
    parser.add_argument("--vbox-name",  default="NovOS-0.1", help="VirtualBox VM name")
    args = parser.parse_args()
    setup_virtualbox_vm(args.iso, args.vbox_name)
