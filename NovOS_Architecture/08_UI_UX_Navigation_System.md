# TASK 8: UI/UX NAVIGATION SYSTEM

## 1. ARCHITECTURE DECISION
**Navigation Layer: NovFlow**
A unified, keyboard-first, and gesture-driven indexing engine integrated securely across the entire OS (Features 31-45). NovFlow eliminates the need to visually hunt for settings, files, or app functions by centralizing them in a single, lightning-fast overlay.

**Justification:**
- **Zero-Lag Discovery (Feature 31):** Traditional desktop search crawls the disk, causing high CPU usage and sluggish results. NovOS embeds the search index directly into the filesystem journal, guaranteeing instantaneous lookups.
- **Workflow State (Feature 40):** Users frequently lose context when closing apps or rebooting. The History Timeline makes the OS state temporal, allowing the user to "rewind."

## 2. TECHNICAL SPEC
**Global Instant Search & Indexing (Feature 31, 37)**
- `nov-indexer` runs entirely on P-cores during active use, switching to E-cores when idle. 
- It uses SQLite FTS5 (Full-Text Search) embedded natively into NovFS. When a file is created or modified, the `nov-vfs` server emits an atomic event directly to the indexer via zero-copy IPC. The disk is never "crawled"—the index simply reacts to delta changes in real-time.
- The search bar queries files, semantic vectors (via NovMind AI), System Settings, and Web simultaneously in < 15ms.

**Command Palette (Feature 32)**
- Invoked via `Super + Space`. Apps register semantic "System Actions" during installation (e.g., Spotify registers "Play/Pause", VSCode registers "New Window").
- The Command Palette fuzzy-matches these actions. Selecting an action sends a direct capability-tokenized IPC message to the app without needing to bring the app's window to the foreground.

**History Timeline (Feature 40)**
- The Prism Compositor (Task 3) continuously captures low-res, VRAM-compressed snapshots of the workspace layout.
- Hitting `Super + T` zooms the user's view out into a 3D timeline (similar to Apple's Time Machine, but for active window states). 
- Because NovFS supports instant snapshotting (Feature 11), "Restoring" a workflow from yesterday at 2:00 PM instantly mounts that filesystem snapshot, opens the saved application PIDs (resumed from NovZRAM), and places the windows exactly where they were.

**Smart Clipboard (Feature 41)**
- Maintains the last 500 items (text strings, Hex codes, images, files). 
- Syncs peer-to-peer across devices (Windows, Android, NovOS) using `nov-sync`, utilizing an end-to-end encrypted WebRTC data channel. Data never touches a central cloud server.

**Gesture Navigation (Feature 33, 34)**
- Input is handled by `nov-input`, standardizing touchscreen and precision trackpads.
- Gestures are not macros that "trigger" an animation. They are 1:1 physics constraints. Example: Swiping 4 fingers up binds the Y-axis velocity of your fingers precisely to the spring-physics mass of the virtual desktop, pulling the Expose view into focus.

## 3. DATA STRUCTURES / API
```json
// Application Action Manifest (registered by app.nba at install)
{
  "app_id": "com.novos.terminal",
  "actions": [
    {
      "id": "new_ssh_session",
      "title": "Start SSH Session",
      "keywords": ["ssh", "connect", "remote", "server"],
      "ipc_command": 0x801,
      "requires_ui": true
    },
    {
      "id": "split_pane_vertical",
      "title": "Vertical Split",
      "keywords": ["split", "pane", "|", "divide"],
      "ipc_command": 0x802,
      "requires_ui": false
    }
  ]
}
```

## 4. PERFORMANCE TARGETS
- **Search Render:** < 15ms from typing to UI population.
- **Index RAM Usage:** < 150MB tightly compressed in RAM (spilling to NVMe if unused).
- **Clipboard Sync Latency:** < 500ms between two devices on the same local network, < 2s over the internet via WebRTC STUN/TURN relays.

## 5. RISKS + MITIGATIONS
- **Risk:** The Smart Clipboard endlessly storing sensitive passwords or OTPs (One-Time Passwords).
  - *Mitigation:* The Kernel Clipboard API enforces a `NOV_SECURE_CLIP` flag. Password managers tag their copies with this flag. Secure clips are held strictly in secure enclaves (TEE/RAM), never synced across the network, excluded from the History UI, and automatically wiped from RAM after 60 seconds.

## 6. DEPENDENCIES
- **Compositor (Task 3):** Powers the 1:1 fluid gesture tracking and the Timeline Expose 3D UI.
- **Microkernel IPC (Task 1):** Routes the Command Palette actions across namespace boundaries without full context switching.
- **Local AI (Task 4):** Enhances the Global Search with semantic phrase matching.
