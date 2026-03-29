# TASK 9: POWER + DEVICE MANAGEMENT

## 1. ARCHITECTURE DECISION
**Subsystems: NovPower & NovDevice Meshes**
NovOS reimagines power management as a predictive machine-learning problem rather than a reactive thermostat. Device management treats peripherals and other NovOS devices as a seamless, encrypted peer-to-peer mesh.

**Justification:**
- **Predictive Thermals (Feature 86):** Laptops suffer from thermal throttling because fans take seconds to spin up *after* heat is generated. NovPower anticipates the heat.
- **Universal Multi-Device (Feature 93):** Users increasingly work across laptops, desktops, and tablets. The OS must bridge these natively without relying on proprietary hardware dongles (like Logitech Unifying) or cloud subscriptions.

## 2. TECHNICAL SPEC
**AI Thermal Management (Feature 86, 87, 89)**
- A tiny, pre-trained LSTM (Long Short-Term Memory) model runs inside the kernel's ACPI driver interface. 
- It monitors process CPU demands over rolling 3-second windows. If it detects a classic compiler burst (e.g., `make -j16` or opening a massive Photoshop file), it predicts a 95°C thermal spike 4 seconds into the future.
- The kernel instructs the EC (Embedded Controller) to smoothly ramp the fans 2 seconds *before* the heat saturates the heatpipes. Result: Fans stay quieter overall due to preventing the massive heat spike before it happens.
- Battery profiles (Eco/Balanced/Performance) alter the threshold and aggressiveness of this LSTM constraint.

**Adaptive Refresh Rate (Feature 88)**
- NovPower coordinates tightly with the Prism Compositor (Task 3).
- When the user stops moving the mouse and no animated UI elements (like a loading spinner or video) are active for >500ms, the compositor drops its render rate, instructing the display firmware via VRR (Variable Refresh Rate) to drop to 24Hz.
- A mouse movement interrupt causes a `< 5ms` shift back to 120Hz/144Hz. This extends laptop battery life by up to 2.5 hours on OLED and high-refresh panels.

**Device Sync & CRDT Databases (Feature 90)**
- `nov-sync-daemon` operates entirely offline-first (Feature 95). 
- It maintains a CRDT (Conflict-free Replicated Data Type) database. When an iPad-like NovOS tablet and a desktop share the same Wi-Fi, they discover each other via mDNS.
- The clipboard, open browser tabs, and active project states are synchronized continuously over a peer-to-peer WebRTC encrypted tunnel. Because it uses CRDTs, if both devices go offline, change their clipboards, and reconnect, the conflict resolves mathematically without data loss.

**Bluetooth Reconnection Engine (Feature 91, 92)**
- Custom Bluetooth Stack (`nov-blue`). Standard stacks scan all channels waiting for device discovery broadcasts (taking 3-5 seconds).
- `nov-blue` stores the MAC addresses, cryptographic link keys, and precise Frequency Hopping profiles of trusted devices (like AirPods or Xbox Controllers) in NVMe.
- On wake, the OS actively pages those specific devices simultaneously using directed connection requests. Peripherals reconnect in < 800ms.

**Multi-Device KVM (Feature 93)**
- Moving the cursor to the right edge of a laptop screen establishes a low-latency UDP socket to the desktop sitting physically next to it.
- Hide cursor locally -> Render cursor on desktop -> Forward HID inputs (mouse deltas, keystrokes). The latency is strictly < 10ms on a 5GHz network, making it feel like a single contiguous display. Supported natively without installing third-party apps like Synergy.

## 3. DATA STRUCTURES
```cpp
// Conflict-Free Replicated Data Type (CRDT) for Peer Sync (Conceptual)
struct NovCRDT_Clipboard {
    std::string object_id;             // UUID
    std::string payload_encrypted;     // AES-GCM Encrypted payload
    
    // Vector block to handle offline conflicts seamlessly
    std::unordered_map<std::string, uint64_t> vector_clock_nodes;
    
    uint64_t logical_timestamp;
    bool is_tombstone;                 // Set if item is deleted by user
};

// Vector Clock Resolution
bool merge_sync_event(NovCRDT_Clipboard local, NovCRDT_Clipboard remote) {
    // Standard CRDT mathematical merge: longest vector history dominates
    // No central server required to dictate "truth"
}
```

## 4. PERFORMANCE TARGETS
- **Thermal Prediction Accuracy:** > 85% success rate for sustained loads.
- **Refresh Rate Shift:** 24Hz -> 144Hz in < 5ms (imperceptible to human eye).
- **Bluetooth Reconnection:** < 800ms.
- **KVM Handoff Input Latency:** < 10ms over Wi-Fi 6 (UDP datagrams).

## 5. RISKS + MITIGATIONS
- **Risk:** Dropped UDP packets causing the user's mouse to "stick" on the remote KVM machine.
  - *Mitigation:* The KVM protocol implements Forward Error Correction (FEC). Every UDP packet sends its current delta plus the previous two delta inputs. A single dropped packet never causes a jitter, resulting in a wired-like smoothness.

## 6. DEPENDENCIES
- **Kernel Scheduler & IPC (Task 1):** For the KVM UDP input forwarding.
- **Prism Compositor (Task 3):** To handle 24Hz frame pacing seamlessly without screen flickering.
- **Local AI (Task 4):** Provides the inference engine for the LSTM.
