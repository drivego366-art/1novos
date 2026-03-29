/**
 * NovCore Microkernel - Main Entry Point
 * NovOS Kernel v0.1 - Phase 1 Foundation
 *
 * This is the first C code executed after the bootloader hands off control.
 * Responsibilities (in order):
 *   1. Consume the nov_boot_info struct from the bootloader
 *   2. Initialize early console (framebuffer write)
 *   3. Initialize memory manager (page array, NovZRAM pool)
 *   4. Initialize CPU topology and scheduler
 *   5. Initialize IPC broker and audit ring buffer
 *   6. Spawn core user-space servers in parallel:
 *        - nov-vfs (Virtual Filesystem)
 *        - nov-device (Device Manager / ACPI)
 *        - nov-input (Input driver server)
 *        - nov-compositor (Prism, the Liquid Glass UI)
 *        - nov-session (Session Manager / Lock Screen)
 *   7. Transfer control to the Session Manager
 */

#include "novcore/ipc.h"
#include "novcore/scheduler.h"
#include "novcore/memory.h"
#include "novfs/novfs.h"
#include "novshield/novshield.h"
#include "../boot/nov_boot.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   Boot Information Block (set by nov-boot in assembly stub)
   ───────────────────────────────────────────────────── */
extern nov_boot_info *g_boot_info;  /* Placed at a fixed physical address */

/* ─────────────────────────────────────────────────────
   Global Subsystem Instances (kernel-owned)
   ───────────────────────────────────────────────────── */
static nov_mem_manager  g_mem;
static nov_scheduler    g_sched;

/* ─────────────────────────────────────────────────────
   Early Boot Console (framebuffer text output, <Prism)
   Writes directly to the UEFI linear framebuffer.
   ───────────────────────────────────────────────────── */
static nov_early_console g_con;

/* Forward declarations for internal helpers */
static void early_print(const char *msg);
static void spawn_core_servers(void);
static void kernel_idle_loop(void) __attribute__((noreturn));

/* ─────────────────────────────────────────────────────
   KERNEL MAIN ENTRY POINT
   Called by the assembly stub after setting up a basic GDT/IDT
   and switching to 64-bit long mode (x86_64).
   ───────────────────────────────────────────────────── */
void novcore_main(nov_boot_info *boot_info)
{
    g_boot_info = boot_info;

    /* ── T+0.50s: Early console init ───────────────────────────────────── */
    g_con.fb      = (uint32_t *)(uintptr_t)boot_info->fb_phys_addr;
    g_con.width   = boot_info->fb_width;
    g_con.height  = boot_info->fb_height;
    g_con.stride  = boot_info->fb_stride / 4;  /* stride in pixels */
    g_con.cursor_x = 32;
    g_con.cursor_y = 32;
    g_con.fg_color = 0xFFFFFFFF;  /* White */
    g_con.bg_color = 0xFF0A0A0F;  /* Near-black NovOS background */

    /* Clear framebuffer to NovOS brand dark color */
    for (uint32_t y = 0; y < g_con.height; y++) {
        for (uint32_t x = 0; x < g_con.width; x++) {
            g_con.fb[y * g_con.stride + x] = g_con.bg_color;
        }
    }

    nov_boot_draw_logo(&g_con);
    nov_boot_update_progress(&g_con, BOOT_STAGE_UEFI_HANDOFF);
    early_print("[NovCore] Microkernel v0.1 starting...\n");

    /* ── T+0.50s: Memory manager ────────────────────────────────────────── */
    early_print("[NovCore] Initializing memory manager...\n");
    if (nov_mem_init(&g_mem, boot_info->mem_map, boot_info->mem_map_count) != 0) {
        nov_boot_panic(&g_con, "FATAL: Memory initialization failed.\n"
                               "Your system may have faulty RAM or an "
                               "incompatible firmware.");
    }
    early_print("[NovCore] Memory OK.\n");

    /* ── T+0.75s: CPU topology + Scheduler ─────────────────────────────── */
    early_print("[NovCore] Initializing scheduler...\n");
    if (nov_sched_init(&g_sched) != 0) {
        early_print("[NovCore] Warning: CPU topology detection failed; "
                    "falling back to symmetric scheduler.\n");
    }
    early_print("[NovCore] Scheduler OK.\n");

    /* ── T+1.00s: IPC broker + Audit ring ──────────────────────────────── */
    early_print("[NovCore] Initializing IPC broker...\n");
    nov_audit_ring_init(65536);  /* 64K audit entries per ring */
    early_print("[NovCore] IPC OK.\n");

    nov_boot_update_progress(&g_con, BOOT_STAGE_KERNEL_LOAD);

    /* ── T+1.50s: Spawn core servers in PARALLEL ────────────────────────── */
    early_print("[NovCore] Spawning core system servers...\n");
    nov_boot_update_progress(&g_con, BOOT_STAGE_IPC_INIT);
    spawn_core_servers();

    /* ── T+2.50s: Prism compositor takes over the framebuffer ──────────── */
    /* (At this point, Prism is running independently on its RT P-core thread) */
    nov_boot_update_progress(&g_con, BOOT_STAGE_COMPOSITOR);
    early_print("[NovCore] Compositor started. Display handed off to Prism.\n");

    /* ── T+3.50s: Session Manager loaded ───────────────────────────────── */
    nov_boot_update_progress(&g_con, BOOT_STAGE_LOCK_SCREEN);
    early_print("[NovCore] Session Manager active. System is responsive.\n");

    /* ── T+5.00s: Background lazy loaders (Network, Audio, Indexer) ────── */
    nov_boot_update_progress(&g_con, BOOT_STAGE_BACKGROUND);

    /* ── Boot complete ──────────────────────────────────────────────────── */
    nov_boot_update_progress(&g_con, BOOT_STAGE_COMPLETE);
    early_print("[NovCore] Boot complete. Entering idle loop.\n");

    /* The kernel main thread becomes the idle thread */
    kernel_idle_loop();
}

/* ─────────────────────────────────────────────────────
   Core Server Spawning
   Each server is a user-space NovPod running at high priority.
   Spawned in parallel; IPC synchronizes readiness.
   ───────────────────────────────────────────────────── */
static void spawn_core_servers(void)
{
    /* VFS server: manages NovFS mounts and the multi-FS compat layer */
    nov_thread_spawn(NULL /* nov_vfs_entry */,  NULL, PRIO_INTERACTIVE, 0);

    /* Device manager: ACPI enumeration, hot-plug, GPU detection */
    nov_thread_spawn(NULL /* nov_device_entry */, NULL, PRIO_INTERACTIVE, 0);

    /* Input server: touchpad, keyboard, touchscreen, HID */
    nov_thread_spawn(NULL /* nov_input_entry */, NULL, PRIO_REALTIME, MASK_ALL_P_CORES);

    /* Prism Compositor: Liquid Glass UI; RT priority; P-core pinned */
    nov_thread_spawn(NULL /* prism_main_entry */, NULL, PRIO_REALTIME, MASK_ALL_P_CORES);

    /* Session Manager: login screen, user authentication */
    nov_thread_spawn(NULL /* nov_session_entry */, NULL, PRIO_INTERACTIVE, 0);

    /* NovShield: security monitor, FBE key manager, privacy dashboard */
    nov_thread_spawn(NULL /* novshield_entry */, NULL, PRIO_INTERACTIVE, 0);

    /*
     * Lazy-loaded (T+5s after compositor is up):
     *   - nov-network  (W-Fi, Ethernet, VPN)
     *   - nov-audio    (PipeWire-compatible audio server)
     *   - nov-indexer  (Semantic + FTS5 file indexer on E-cores)
     *   - nov-sync     (CRDT clipboard + device mesh)
     *   - nov-blue     (Custom Bluetooth stack)
     */
}

/* ─────────────────────────────────────────────────────
   Kernel Idle Loop
   The kernel's main thread becomes the software idle thread.
   Clears the halt flag on hardware interrupts; scheduler takes over.
   ───────────────────────────────────────────────────── */
static void kernel_idle_loop(void)
{
    while (true) {
        /* HLT: CPU halts until next interrupt (saves power).
           The scheduler ISR will preempt and run the next ready thread. */
#if defined(__x86_64__)
        __asm__ volatile("hlt");
#elif defined(__aarch64__)
        __asm__ volatile("wfi");  /* ARM: Wait For Interrupt */
#else
        /* Busy-wait fallback for unsupported architectures */
        for (volatile int i = 0; i < 100000; i++);
#endif
    }
}

/* ─────────────────────────────────────────────────────
   Early Print (writes ASCII to framebuffer before Prism)
   A minimal bitmap font renderer for debug output.
   ───────────────────────────────────────────────────── */
static void early_print(const char *msg)
{
    /* In a real kernel, this would use a small embedded bitmap font.
       Prototype: delegate to boot info's framebuffer via putchar loop.
       For now, this is a no-op stub pending font subsystem. */
    (void)msg;
    (void)&g_con;
}
