# TASK 10: DEVELOPER TOOLS + THEMING ENGINE

## 1. ARCHITECTURE DECISION
**Toolchain: NovDev Toolkit & Aura Theming Engine**
NovOS provides first-class developer and customization experiences. Both tools are deeply integrated with the Prism Compositor (Task 3) and the NovShield Sandbox (Task 5), replacing hacky third-party extensions.

**Justification:**
- Developers need deterministic environments. Visual users need deep customization without breaking the system UI (a common issue in Linux).
- **GPU Terminal (Feature 96):** Text rendering is often the slowest part of a developer's workflow. `nov-term` renders natively on the GPU, achieving zero-latency typing.

## 2. TECHNICAL SPEC
**Built-in Terminal (`nov-term`)**
- A Vulkan-rendered terminal built straight into the core OS.
- Supports unlimited native split panes (no `tmux` required) and persistent background sessions. Closing the terminal window does not kill the session; it daemonizes.
- A native Lua JIT plugin system allows modifying the prompt, parsing git status, and drawing native image previews directly into the terminal buffer without relying on legacy ANSI escape hacks.

**System Visualizer (Feature 97)**
- Replaces the traditional "Task Manager" with an interactive 3D node graph.
- The data pipeline utilizes the exact same zero-copy lockless ring buffers as the Privacy Monitor (Task 5).
- Developers can visually trace how many MB/s are flowing from the NVMe Drive (Task 2) into the System RAM, and then over the PCIe bus into the GPU's VRAM. A literal live-action Sankey diagram of system I/O.

**Aura Theming Engine (Feature 98)**
- Themes are packaged as `.nba` files.
- They are not just CSS skins. Aura allows users to inject physics parameters directly into the Prism Compositor. A theme can change:
  1. The mass and friction of dragging a window (Feature 23).
  2. The refractive index and blur depth of the Liquid Glass (Feature 16).
  3. System-wide typography and accent color logic (Feature 22).
- The compositor hot-loads these values at 120Hz; there is never a "Please reboot to apply theme" prompt.

**Custom Workflow Automation (Feature 99)**
- **NovAutomate** is a hybrid System. It offers a visual, block-based editor (like Apple Shortcuts) and a full text-based Python/Lua scripting backend.
- It leverages the "System Actions" API (Task 8). Since every app registers its capabilities (e.g., Mute Discord, Open Figma File), an automation script can safely string these together: `IF Battery < 20% THEN Execute_Action(Discord.Mute) AND Execute_Action(Prism.Dark_Mode)`.

**Developer Sandbox Mode (Feature 100)**
- A massively powerful feature for application testing.
- Launching an app with `nov sandbox run MyApp.nba --throttle-cpu 2 --throttle-ram 4G --simulate-hdd` wraps the process in a strict NovCore namespace.
- The kernel intentionally drops the process's scheduler priority, limits its RAM quota, and introduces artificial latency to NVMe reads. The developer experiences exactly how their app performs on a low-end machine without ever needing a Virtual Machine.

## 3. DATA STRUCTURES / API
```json
// Aura Theme Manifest (theme.json)
{
  "theme_id": "com.novos.aura.cyberpunk",
  "compositor_overrides": {
    "glass_refraction_index": 1.45,
    "blur_radius_max": 32.0,
    "window_physics": {
      "mass": 2.5,
      "spring_stiffness": 150.0,
      "damping": 12.0
    }
  },
  "colors": {
    "accent_extraction_mode": "vibrant_dominant",
    "fallback_accent": "#00FFCC"
  }
}
```

## 4. PERFORMANCE TARGETS
- **Terminal Render Latency:** < 3ms from keystroke to photon.
- **Visualizer Overhead:** The lockless ring buffer data read must cost < 0.5% CPU; the 3D graph render relies on strict Prism optimization.
- **Sandbox Simulation Accuracy:** Within 5% variance of actual physical hardware constraints.

## 5. RISKS + MITIGATIONS
- **Risk:** Poorly written Lua terminal plugins causing `nov-term` to lag or crash.
  - *Mitigation:* Terminal plugins are sandboxed in an asynchronous web-worker-style thread. If a plugin takes more than 10ms to execute a hook, it is forcefully terminated and flagged.

## 6. DEPENDENCIES
- **Compositor (Task 3):** Renders the terminal and processes the Aura physical theme values.
- **UI/UX App Actions (Task 8):** NovAutomate requires the Command Palette's API registry to perform third-party app automations.
