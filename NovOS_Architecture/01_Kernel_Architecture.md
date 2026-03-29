# TASK 1: KERNEL ARCHITECTURE

## 1. ARCHITECTURE DECISION
**Microkernel Architecture (Name: NovCore)**
NovOS utilizes a modern, capability-based microkernel design heavily inspired by the L4 family, but optimized for desktop and gaming workloads rather than pure embedded systems. 

**Justification:**
- **Crash-Safe System (Feature 6):** In a monolithic kernel, a GPU or network driver crash panics the entire system. In NovCore, drivers, filesystems, and network stacks run as isolated user-mode servers. If a driver crashes, the microkernel transparently restarts it without taking down the OS.
- **Modular Load (Feature 1):** We only load what is needed. If no Bluetooth device is present, the Bluetooth IPC server is dormant. 
- **Security:** The trusted computing base (TCB) is minimal.

## 2. TECHNICAL SPEC
**Process Isolation & Native Containers (Feature 5)**
Every application runs in a Native Container (called a `NovPod`). This is not Docker; it is integral to the process model. 
- **Namespaces:** IPC, network, mount, and PID namespaces are isolated by default.
- **Capabilities:** Processes cannot perform arbitrary syscalls. They possess cryptographic capabilities (tickets) granted at launch to talk to specific kernel services.

**Memory Management & <2GB Idle RAM (Feature 3)**
- **Aggressive Reclaim & Compression:** Unused pages are not just swapped; they are compressed in memory (NovZRAM) instantly when an app minimizes or goes idle.
- **Page Deduplication:** Background deduplication of shared libraries loaded by different isolated containers.

**Scheduler: Hardware-aware & Dual-mode (Features 12, 15)**
- **Topology Awareness:** The scheduler interfaces directly with CPU features like Intel Thread Director or AMD CPPC. 
- **Priority Classes:** 
  1. *Real-time (Compositor, Input, Audio)* -> Always P-Cores.
  2. *Interactive (Foreground UI)* -> P-Cores.
  3. *Background (Updates, Indexing)* -> Strictly E-Cores.
- **Dual-mode Kernel:** In "Battery-Saver" mode, the scheduler parks all P-cores for background tasks and reduces the tick rate, drastically cutting power consumption.

**Sub-5-Second Boot Sequence (Feature 2)**
- **T+0.00s:** UEFI hands off control to `nov-boot`.
- **T+0.50s:** Microkernel loaded into memory along with the initramfs (contains base NVMe and Display drivers).
- **T+1.50s:** Kernel initializes IPC. Core system servers (VFS, Device Manager) are spawned in parallel.
- **T+2.50s:** `nov-compositor` (Liquid Glass UI) starts rendering directly to the framebuffer.
- **T+3.50s:** Session Manager loads the lock screen. OS is responsive.
- **T+5.00s:** Background services (Network, Audio, Indexer) are lazily loaded. Desktop is fully interactive.

## 3. DATA STRUCTURES / PSEUDOCODE
```c
// Capability-based IPC Message Structure
struct nov_ipc_msg {
    uint64_t sender_id;
    uint32_t capability_token; // Cryptographic proof of permission
    uint32_t operation_code;
    size_t payload_size;
    void* payload_ptr;         // Mapped into receiver's virtual memory
};

// Thread Scheduler Node
struct nov_thread {
    uint32_t tid;
    uint8_t priority_class; // 0=RT, 1=Foreground, 2=Background
    bool allowed_on_p_core;
    bool allowed_on_e_core;
    uint64_t vram_allocation_quota;
    struct nov_ipc_port* active_ports;
};
```

## 4. PERFORMANCE TARGETS
- **Boot Time:** < 5.0 seconds from bootloader handoff to usable desktop.
- **IPC Latency:** < 500 CPU cycles between user-mode servers (critical for microkernel performance).
- **Idle Memory:** Base OS processes consume < 800MB; remaining < 1.2GB reserved for intelligent caching. Total idle footprint strict < 2.0GB.
- **Wake from Sleep:** < 0.8 seconds (S0ix/Modern Standby integration).

## 5. RISKS + MITIGATIONS
- **Risk:** Microkernel IPC overhead slowing down high-throughput I/O (like NVMe or GPU).
  - *Mitigation:* Use zero-copy shared memory rings for bulk data transfer (e.g., graphics buffers, disk reads), using IPC only for control signaling.
- **Risk:** Hardware-aware scheduling heavily relies on modern CPUs, degrading gracefully on older hardware.
  - *Mitigation:* Fallback to standard CFS (Completely Fair Scheduler) heuristics on legacy x86_64 CPUs without asymmetrical cores.

## 6. DEPENDENCIES
- **Filesystem (Task 2):** Requires a fast, modular VFS server that can be restarted independently.
- **Compositor (Task 3):** Needs RT priority class from the scheduler and zero-copy framebuffer access.
- **Gaming Subsystem (Task 6):** Direct GPU scheduling requires bypass mechanisms through the microkernel IPC.
