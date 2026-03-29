# TASK 6: GAMING SUBSYSTEM

## 1. ARCHITECTURE DECISION
**Gaming Core: NovGame (Hardware-Direct Pipeline)**
NovOS implements a radical "Console Mode" architecture for PC gaming. The operating system actively shifts resources, suspends background noise, and grants games direct hardware access, treating the PC like a dedicated game console the moment an executable is tagged as a game.

**Justification:**
- Desktop OSs heavily penalize game performance with constant background interrupts, telemetry, and compositing overhead (Features 67, 68).
- **Direct GPU Scheduling (Feature 66):** Bypassing the kernel entirely for draw calls eliminates the CPU bottleneck that plagues DX11/DX12 on standard desktops.

## 2. TECHNICAL SPEC
**Direct GPU Scheduling (User-Mode Command Submission)**
- Once a game is launched, the microkernel provisions a dedicated hardware command queue (Ring Buffer) directly on the GPU's memory.
- The game's engine writes Vulkan/DX commands directly into this queue and rings the GPU doorbell. The CPU kernel is completely bypassed, eliminating thousands of context switches per frame and dropping CPU overhead by up to 30%.

**Zero-Latency Game Mode & Process Killer (Features 67, 68, 70)**
- **The Purge:** When Game Mode engages, the NovCore scheduler iterates over all background NovPods (Browsers, Indexer, Auto-Updater). They receive a `SIGSTOP`-equivalent capability, perfectly freezing their state and paging them heavily into NovZRAM (compressed memory) or physical NVMe swap to free up massive amounts of VRAM and RAM.
- **Whitelist:** Apps flagged by the user as "Game Companions" (e.g., Discord or OBS) are migrated strictly to E-cores, ensuring they never interrupt P-core execution where the game's main thread is pinned.

**Shader Preloading System (Feature 72)**
- To eliminate game stutter caused by on-the-fly shader compilation (a massive issue in modern PC ports), NovOS includes `nov-shader-sync`. 
- Before the game window even opens, NovOS queries a decentralized, community-driven database for the game's Pipeline State Objects (PSOs).
- All available CPU threads and GPU shader cores hammer through compiling these PSOs into a local cache. The game launches perfectly smooth.

**Hardware Overlay (Feature 73)**
- Legacy overlays (RTSS, Steam) hook into the game's swap chain, injecting code that risks anti-cheat bans and causes frame pacing issues.
- NovOS renders its FPS/CPU/Temperatures overlay at the **Compositor Level** (Prism). It draws on a hardware overlay plane strictly above the game's Direct Scanout plane. The metrics are polled from kernel lockless ring buffers—it has literally 0.00% impact on the game's performance.

**Cloud/Local Hybrid Handoff (Feature 75)**
- If the OS detects the local GPU struggling to maintain 60fps at the target resolution, it can seamlessly engage `nov-stream-agent`.
- Local inputs (mouse/keyboard) are sent to a paired cloud-gaming instance (e.g., GeForce Now API integration), and the cloud video stream is seamlessly crossfaded over the local rendering in real-time, functioning as a massive, on-demand hardware upgrade.

## 3. PSEUDOCODE
```c
// Game Mode Initialization Hook
void enter_game_mode(uint32_t active_game_pid) {
    // 1. Suspend non-essential pods to free resources
    foreach(pod in system_pods) {
        if (pod.priority != ESSENTIAL && !is_whitelisted(pod)) {
            nov_pod_suspend(pod.id, SWAP_AGGRESSIVE); 
        } else if (is_whitelisted(pod)) {
            // Migrate Discord/OBS to E-Cores only
            nov_pin_threads(pod.id, MASK_E_CORES_ONLY);
        }
    }
    
    // 2. Grant Direct GPU Submission capability
    nov_grant_hw_queue_access(active_game_pid, GPU_DEVICE_0);
    
    // 3. Pin Game Threads
    nov_pin_threads(active_game_pid, MASK_ALL_P_CORES);
    
    // 4. Engage Prism Compositor Direct Scanout Mode
    prism_enable_direct_scanout();
}
```

## 4. PERFORMANCE TARGETS
- **Traversal Stutter:** 0ms drops during gameplay entirely due to `nov-shader-sync`.
- **Input Latency:** < 10ms click-to-photon (thanks to User-Mode Command Submission + Direct Scanout).
- **Background RAM overhead:** < 800MB total OS + background apps when Game Mode is fully engaged.

## 5. RISKS + MITIGATIONS
- **Risk:** Anti-cheat systems banning users because of NovOS's custom DXVK/Proton-like compatibility layers, or kernel-level memory management triggering heuristics.
  - *Mitigation:* Work directly with EAC, BattlEye, and Vanguard to sign the NovOS hardware abstraction layer. Because NovOS uses hardware TEEs and strict capability sandboxing (Task 5), it actually provides *better* cheat prevention than massive monolithic kernels.

## 6. DEPENDENCIES
- **Kernel Scheduler (Task 1):** Provides the CPU pinning and `SIGSTOP` capabilities.
- **Liquid Glass Compositor (Task 3):** Powers the zero-overhead performance overlay.
