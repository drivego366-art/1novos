# NOVOS FINAL ARCHITECTURAL SUMMARIES

## 1. ROADMAP (Kernel Bootstrap to Public Beta)

**Phase 1: Foundation (Months 1–3)**
- Bootloader implementation (`nov-boot`) and UEFI handoff.
- Core Microkernel (NovCore) memory primitives and IPC message passing.
- *Milestone:* Booting to a bare framebuffer in < 5.0 seconds.

**Phase 2: Data & Drivers (Months 4–6)**
- NovFS implementation: CoW B-tree, basic subvolumes, and inline metadata logic.
- VFS layer and User-Mode NVMe driver.
- Initial security models: Namespaces and Capability Token logic.
- *Milestone:* Stable read/write loops, instant snapshotting validation.

**Phase 3: Graphics & Interaction (Months 7–9)**
- Liquid Prism Compositor: Vulkan init, physics-based window logic.
- Input drivers (`nov-input`) and basic 120Hz gesture handling.
- *Milestone:* A fully composited, hardware-accelerated desktop UI environment with "Liquid Glass" shaders running at 120Hz.

**Phase 4: Ecosystem & Performance (Months 10–12)**
- App Sandboxing (NovPods), Package Manager (`.nba`), JSON/TOML configurations.
- Game Mode: Direct GPU User-Mode Command Submission (UMCS), Background process pausing (`SIGSTOP` handling).
- *Milestone:* Installing an app from a `.nba` file and running a hardware-direct Vulkan application (game) bypassing the OS CPU overhead.

**Phase 5: Intelligence & Sync (Months 13–15)**
- AI Subsystem (NovMind): Lazy-loading quantization models, semantic vector database integration into NovFS.
- NovPower LSTM thermal learning model.
- P2P Clipboard CRDT (NovSync) and history timeline snap-shotting.
- *Milestone:* Fully working Command Palette and natural-language "Global Search" across files and history.

**Phase 6: Polish & Public Beta (Months 16–18)**
- Aura Theming Engine and GPU Terminal (`nov-term`).
- Linux (`nov-linux-compat`) and Android runtime compatibility layers.
- Bug hunting, telemetry refinement, hardware certification.
- *Milestone:* **NovOS Public Beta 1 Release** for developers and power users.

***

## 2. TECH STACK SUMMARY

The NovOS codebase is built deliberately to avoid legacy constraints. Every choice prioritizes strict performance, predictability, and safety.

| Subsystem | Technology Choice | Justification |
| :--- | :--- | :--- |
| **Microkernel** | C/C++20 (core) + Rust (safety drivers) | C++20 provides raw inline assembly performance required for 500-cycle IPC. Rust prevents use-after-free bugs in complex user-mode drivers. |
| **Filesystem** | NovFS (Custom CoW B-tree) | No existing FS offers the required blend of <5s boot speeds, inline 60B metadata, O(1) snapshots, and built-in FBE encryption. |
| **Compositor** | Vulkan 1.3 / GLSL Compute | Apple's Metal proves that treating the UI as a 3D video game engine yields zero-lag graphics. OpenGL/DirectX overhead is avoided. |
| **Local AI Core** | INT4 MoE (Mixture of Experts) + ONNX | Offers 7B+ reasoning parameters while consuming <2GB of active VRAM. Zero-copy NVMe reading. |
| **Package Format** | `.nba` (SquashFS-inspired overlay) | Immutable, deduplicated on disk block level. No registry API natively exists. |
| **Security/Crypto** | AES-256-XTS + TPM 2.0 / Pluton | Hardware-backed File-Based Encryption. Security is physically tied to the silicon enclave. |
| **Data Sync** | CRDTs + P2P WebRTC / BLE | The only way to securely scale multi-device KVM and clipboards without a centralized corporate cloud broker. |
| **Linux Translation** | Syscall Interception (Wine/WSL1 style) | Running a full hypervisor ruins battery life and memory. A 1:1 API translation is difficult, but necessary for raw speed. |

***

## 3. OPEN QUESTIONS LOG

**Q1: GPU Protection in Console Mode (Game Mode)**
- *Issue:* If we grant a user-mode game application (UMCS) Direct GPU scheduling (Task 6), how do we prevent a malicious or poorly coded game engine from indefinitely locking the GPU memory rings or causing a TDR (Timeout Detection and Recovery) that crashes the Prism Compositor?
- *Research Needed:* Investigate SR-IOV (Single Root I/O Virtualization) support on modern consumer GPUs to guarantee the compositor maintains a reserved, unblockable slice of GPU time independently of the game.

**Q2: FBE vs. Game Load Times (Task 5 vs Task 6)**
- *Issue:* NovFS uses mandatory File-Based Encryption per NovPod. However, decrypting 100GB of 4K game textures block-by-block on the fly might bottleneck even Gen5 NVMe drives, countering our "Zero Latency" philosophy.
- *Research Needed:* Can we create an "Unencrypted, Signed" data partition type for enormous game assets that verifies the signature hash instead of decrypting the block payload?

**Q3: AI Context Purging vs Swap Death (Task 4)**
- *Issue:* If the NovMind LLM is loaded into VRAM/RAM, and a user instantly launches an 8GB Ram-heavy application, the OS claims it will "Eject the AI context to NVMe" instantly. Ejecting gigabytes of memory to an SSD takes hundreds of milliseconds, which will stutter the game launch.
- *Research Needed:* Explore hardware page-pinning features. Can we instruct the MMU to just drop the AI memory entirely (zero write-back) and have the AI recompute its context from scratch next time rather than wasting I/O bandwidth on swap files?

**Q4: Developer Custom Sandboxing (Task 10)**
- *Issue:* Simulating a slow CPU or HDD in the Sandbox Mode via namespace constraints might distort physical caching behaviors inherent to modern x86 chips resulting in inaccurate performance profiling for developers.
- *Research Needed:* Investigate the depth of Intel RDT (Resource Director Technology) to hard-limit L3 Cache allocation algorithmically for a specific NovPod.
