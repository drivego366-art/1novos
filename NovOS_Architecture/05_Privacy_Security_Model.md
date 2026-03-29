# TASK 5: PRIVACY + SECURITY MODEL

## 1. ARCHITECTURE DECISION
**Security Subsystem: NovShield (Zero-Trust Model)**
NovOS treats all applications as inherently untrusted, regardless of where they were downloaded. The entire security model is built on capability-based access control tied to isolated containers (NovPods).

**Justification:**
- **App Sandboxing (Feature 62):** A compromised chat application cannot read ssh keys in `~/.ssh` or access the camera because it does not have the cryptographic capability token to ask the microkernel for those resources. 
- **User Control (Features 56, 57):** The user owns the hardware. A single slider controls global telemetry, right down to cutting off the OS's own NTP sync. No online account is required, ever.

## 2. TECHNICAL SPEC
**Kernel-Level Sandboxing (NovPods)**
- Every app runs in a NovPod. A NovPod is a combination of a PID namespace, network namespace, and a severely restricted root filesystem mount.
- **Portals (Feature 58):** Instead of prompting the user "Can App X access Documents?" (which leads to popup fatigue), the OS provides an out-of-process File Picker. When the user manually selects a file, the kernel *implicitly* hands the app a one-time read/write capability token for strictly that file.

**Telemetry Control Slider (Feature 57)**
- Implemented as a ring-0 kernel network filter rule, completely bypassing user-space.
  - **Level 0 (Paranoia):** Drops all OS-initiated outbound packets. Perfect for air-gapped or hyper-secure environments.
  - **Level 1 (Strict):** Allows NTP time sync and hash-checks for security updates.
  - **Level 2 (Balanced - Default):** Allows anonymized hardware surveys and stack-trace crash dumps (no memory snapshots).
  - **Level 3 (Open):** Detailed diagnostics for beta testers.
  
**Real-Time Privacy Monitor (Feature 60)**
- The microkernel IPC broker emits a lockless, zero-copy audit log of every capability check (e.g., Camera, Mic, Screen Record).
- The `nov-privacy-ui` dashboard reads this ring buffer in real-time, providing a live visualization of EXACTLY which app is currently drawing frames from the webcam or reading the clipboard, with one-click kill switches for both the permission and the process (Feature 59, 63).

**Encrypted Local Storage & TEE Integration (Feature 65)**
- File-Based Encryption (FBE) via AES-256-XTS at the NovFS inode level.
- The TPM 2.0 / Pluton chip generates the Master Key (MK). The MK is wrapped by the user's login PIN/Biometrics.
- The MK derives App Keys (AK) per NovPod. The kernel automatically handles encrypt/decrypt transparently, but an app CANNOT decrypt a file unless it possesses the specific capability token granting it access. Keys never leave RAM.

**Secure Boot Transparency (Feature 61)**
- `nov-trust-manager` is a visual UEFI payload that runs immediately before OS boot.
- It displays the current PK (Platform Key), KEK, and `db` signatures.
- It provides a built-in UI to enroll the user's own self-signed keys from a USB drive, allowing developers to sign custom NovOS kernels without disabling Secure Boot entirely.

## 3. PSEUDOCODE / DATA STRUCTURES
```c
// Capability Check inside the Microkernel IPC Router
bool nov_check_capability(task_t* caller, int resource_type, uint64_t target_id) {
    // 1. Audit log generation for Real-Time Privacy Monitor
    if (resource_type == CAPS_CAMERA || resource_type == CAPS_MIC || resource_type == CAPS_NETWORK) {
        nov_audit_ring_buffer_push(caller->pid, resource_type, target_id);
    }
    
    // 2. Check if caller holds a cryptographically signed ticket for this resource
    struct capability_ticket* ticket = find_ticket_in_task(caller, resource_type, target_id);
    if (!ticket) {
        nov_audit_ring_buffer_push_denial(caller->pid, resource_type);
        return false;
    }
    
    // 3. Verify signature against kernel root capability key
    return verify_signature(ticket, kernel_cap_pubkey);
}
```

## 4. PERFORMANCE TARGETS
- **IPC Capability Check Overhead:** < 2% CPU overhead; deeply cached in the L1/L2 cache since capability checks happen millions of times a second.
- **Audit Logging:** < 1 microsecond per log emission (lockless ring buffer).
- **Encryption Throughput:** > 5 GB/s (saturating PCIe Gen4 NVMe limits utilizing CPU AES-NI instructions).

## 5. RISKS + MITIGATIONS
- **Risk:** Breaking compatibility with legacy Linux/Windows apps that assume they have full root/admin filesystem access.
  - *Mitigation:* The compatibility layer (Task 7) provides a "Dummy FS" view to legacy apps. When `wine` or an older Linux binary asks to scan `C:\` or `/`, it sees a fake structure populated by symlinks pointing only to the specific files the user has explicitly granted.

## 6. DEPENDENCIES
- **Filesystem (Task 2):** FBE requires tight coupling with NovFS layout.
- **Kernel Architecture (Task 1):** The IPC broker is the absolute authority on capability enforcement.
