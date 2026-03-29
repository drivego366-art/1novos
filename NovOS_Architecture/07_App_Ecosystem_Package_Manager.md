# TASK 7: APP ECOSYSTEM + PACKAGE MANAGER

## 1. ARCHITECTURE DECISION
**App Ecosystem: NovPack API & `.nba` (NovOS Bundle Archive)**
NovOS discards the concept of complex installers (`.exe`/`.msi`) and centralized Windows-style registries. Instead, it utilizes an immutable, containerized bundle format (`.nba`), tightly integrated with NovFS snapshotting and block deduplication (Features 76-80, 85).

**Justification:**
- **No Registry (Feature 78):** A system registry inevitably corrupts, bloats, and slows down boot times over years of use. NovOS mandates strictly human-readable configuration files stored transparently.
- **One-Click Uninstall (Feature 77):** Removing an app simply unmounts its bundle and deletes its user-data folder. There are no DLLs left stranded in `System32` or orphan registry keys.

## 2. TECHNICAL SPEC
**Package Manager Internals (Feature 76, 79)**
- **Installation:** When the user double-clicks an `.nba` file (or types `nov install appname`), the OS simply copies the archive to `/System/Apps/` and mounts it as a read-only filesystem overlay. Wait time is < 1 second.
- **Sandboxing (Feature 80, 85):** Every app gets its own isolated `~/Apps/<AppName>` folder containing `config/` and `data/`. If an app attempts to write outside these folders (e.g., trying to write to `~/Documents`), the `nov-vfs` intercepts the syscall and either blocks it or prompts the Privacy Portal (Task 5).
- **Portable Apps (Feature 79):** Running an app from a USB stick mounts the `.nba` file directly into a temporary RAM-overlay. When the app is closed, all traces vanish instantly unless the user chooses to save the state.

**Cross-Platform Linux Compatibility Layer (Feature 83)**
- **`nov-linux-compat`**: Instead of a heavy hypervisor (like WSL2), NovOS implements a syscall translation layer (akin to WSL1 or Wine). Linux ELF binaries make standard Linux kernel syscalls; `nov-linux-compat` intercepts and translates them synchronously to native NovCore IPC capability messages. This yields near 100% native I/O and networking performance.

**Android Runtime Support (Feature 84)**
- **AOSP ART integration:** NovOS embeds a minimal build of the Android Runtime (ART) contained within a heavily stripped NovPod.
- **Display Server bypass:** Android's internal display buffer (SurfaceFlinger) bypasses standard compositing and leverages Wayland-like protocols to talk directly to Prism Compositor. Android apps appear as fully native, resizable windows, casting Liquid Glass shadows alongside PC apps.

## 3. DATA STRUCTURES / CONFIG LAYOUT
Instead of a Windows Registry, state is organized transparently:
```text
~/Apps/Spotify/
├── Spotify.nba         (The signed, read-only binary bundle + libraries)
├── config/
│   └── settings.toml   (Human-readable, JSON/TOML configs; user can edit directly)
└── data/
    └── Cache/          (Temporary files automatically managed by NovMind AI)
```

## 4. PERFORMANCE TARGETS
- **Install/Uninstall Speed:** < 2.0 seconds regardless of application size (10MB vs 150GB game).
- **Storage Bloat Prevention:** Identical Electron/Qt frameworks packed inside different `.nba` bundles are instantly identified by NovFS and deduplicated at the block level on NVMe, keeping storage usage tiny.
- **Android App Launch:** < 3.0 seconds from click to usable UI (framework preloading).

## 5. RISKS + MITIGATIONS
- **Risk:** Developers bundling massive web frameworks (Electron) in `.nba` files causing huge disk overhead.
  - *Mitigation:* While NovFS deduplicates storage silently, the RAM footprint is also minimized via strict enforcement of NovCore's background process throttling (Feature 81). E-cores are aggressively utilized to compress idle Electon web-views into NovZRAM.
- **Risk:** Malicious Linux/Android apps escaping the compatibility layers.
  - *Mitigation:* The compatibility layers themselves run as capability-restricted NovPods. A Linux binary exploiting the translation layer is still trapped within the NovPod's strict kernel namespace sandbox.

## 6. DEPENDENCIES
- **Filesystem (Task 2):** `.nba` mounting requires NovFS subvolumes and B-tree optimization.
- **Security Sandbox (Task 5):** Capability tokens ensure apps don't bridge namespaces.
- **AI Subsystem (Task 4):** "Auto Junk Cleaner" AI scans the `data/` directories of uninstalled/idle apps for residual bloat.
