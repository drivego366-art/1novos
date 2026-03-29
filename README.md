# NovOS

> A modern, capability-based microkernel OS with a Vulkan-native Liquid Glass UI.

## Quick Start — Get the ISO

**No WSL2, no Linux, no admin rights needed.**

### Option A: Download from GitHub Actions (recommended)

1. Go to the **Actions** tab on this repository
2. Click the latest **"NovOS Build Pipeline"** run
3. Download **`NovOS-ISO-*`** artifact
4. Load it into VirtualBox (EFI, 4GB RAM — see below)

### Option B: Test Python subsystems right now (Windows, zero setup)

```powershell
git clone https://github.com/YOUR_USERNAME/novos.git
cd novos
python novos\tools\build_windows.py --python-only
```

---

## VirtualBox Setup (test the ISO)

| Setting | Value |
|---------|-------|
| Firmware | **EFI** (required) |
| RAM | 4096 MB |
| vCPUs | 4 |
| VRAM | 128 MB |
| Disk | 64 GB VDI |
| ISO | NovOS.iso (from Actions artifact) |

Expected boot: Logo → Kernel → Compositor → Lock screen in **<5 seconds**.

---

## Architecture

NovOS is designed across 10 subsystems — see [`NovOS_Architecture/`](NovOS_Architecture/) for full specs.

| Subsystem | File | Status |
|-----------|------|--------|
| NovCore Kernel (IPC, Scheduler, Memory) | `novos/kernel/novcore/` | Scaffolded |
| NovFS CoW Filesystem | `novos/kernel/novfs/novfs.h` | Scaffolded |
| NovShield Security | `novos/kernel/novshield/novshield.h` | Scaffolded |
| Prism Compositor (Vulkan + Liquid Glass) | `novos/compositor/prism/` | Scaffolded |
| NovMind AI (local LLM + semantic search) | `novos/ai/nov_mind.py` | **Functional** |
| nov-pack Package Manager | `novos/packages/nov_pack.py` | **Functional** |
| NovGame Gaming Subsystem | `novos/gaming/novgame.h` | Scaffolded |
| NovPower + Device Sync | `novos/power/novpower.h` | Scaffolded |
| NovFlow UI Navigation | `novos/ui/novflow/` | Scaffolded |

---

## Build from Source

```bash
# Linux / macOS / GitHub Actions (automatic):
bash novos/tools/assemble_iso.sh build/NovOS.iso

# Windows (Python tests only, no build tools needed):
python novos\tools\build_windows.py --python-only
```

---

## Tech Stack

| Layer | Technology |
|-------|-----------|
| Kernel | C17 + Rust (safety drivers) |
| Filesystem | NovFS — custom CoW B-tree |
| Compositor | Vulkan 1.3 + GLSL compute |
| AI Core | INT4 MoE LLM + ONNX Runtime |
| Package Format | `.nba` — SquashFS-inspired overlay |
| Security | AES-256-XTS + TPM 2.0/Pluton |
| Sync | CRDTs + P2P WebRTC |

---

*NovOS v0.1 — Phase 1 Foundation*
