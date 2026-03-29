/**
 * nov-boot - NovOS Stage 2 Bootloader
 * NovOS Boot v0.1 - Phase 1
 *
 * Targets: x86_64 UEFI + ARM64 UEFI
 *
 * Boot sequence (target <5s from UEFI handoff to usable desktop):
 *   T+0.00s  UEFI hands off → nov-boot entry
 *   T+0.50s  Load NovCore microkernel + initramfs (NVMe + Display drivers)
 *   T+1.50s  Kernel IPC initialized; core servers spawned in parallel
 *   T+2.50s  Prism compositor starts → renders directly to framebuffer
 *   T+3.50s  Session Manager loads lock screen → OS is responsive
 *   T+5.00s  Background services lazily loaded → fully interactive desktop
 *
 * Snapshot/Rollback: If the ROLLBACK environment variable is set by the
 * recovery shell, nov-boot mounts the previous NovFS snapshot as root (/).
 */

#ifndef NOV_BOOT_H
#define NOV_BOOT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   UEFI Memory Map Entry (from EFI_MEMORY_DESCRIPTOR)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t type;
    uint32_t pad;
    uint64_t phys_start;
    uint64_t virt_start;
    uint64_t num_pages;   /* 4KiB pages */
    uint64_t attr;
} nov_mem_map_entry;

/* ─────────────────────────────────────────────────────
   Boot Information Block (passed to the microkernel)
   Placed at a fixed physical address for the kernel to read.
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t          magic;            /* 0x4E425354 = 'NBST' */
    uint32_t          version;          /* Should be 1          */

    /* Physical memory map */
    nov_mem_map_entry *mem_map;
    uint32_t           mem_map_count;

    /* Kernel image location */
    uint64_t           kernel_phys_addr;
    uint64_t           kernel_size;
    uint64_t           kernel_entry;    /* Physical entry point */

    /* Initial RAM disk (contains minimal NVMe + display drivers) */
    uint64_t           initramfs_phys_addr;
    uint64_t           initramfs_size;

    /* Framebuffer (for early console + Prism bootstrap) */
    uint64_t           fb_phys_addr;
    uint32_t           fb_width;
    uint32_t           fb_height;
    uint32_t           fb_stride;       /* Bytes per row        */
    uint32_t           fb_format;       /* 0=BGRA8, 1=RGBA8     */

    /* ACPI / SMBIOS for hardware enumeration */
    uint64_t           acpi_rsdp_phys;
    uint64_t           smbios_phys;

    /* Boot options */
    bool               recovery_mode;
    bool               verbose_boot;
    uint64_t           rollback_snapshot_id; /* 0 = boot latest snapshot */

    /* Secure Boot state */
    bool               secure_boot_active;
    uint8_t            kernel_hash[32]; /* SHA-256 of kernel image */
} nov_boot_info;

/* ─────────────────────────────────────────────────────
   Boot Stage Identifiers (for the progress indicator)
   ───────────────────────────────────────────────────── */
typedef enum {
    BOOT_STAGE_UEFI_HANDOFF  = 0,
    BOOT_STAGE_KERNEL_LOAD   = 1,
    BOOT_STAGE_IPC_INIT      = 2,
    BOOT_STAGE_COMPOSITOR    = 3,
    BOOT_STAGE_LOCK_SCREEN   = 4,
    BOOT_STAGE_BACKGROUND    = 5,
    BOOT_STAGE_COMPLETE      = 6,
} nov_boot_stage;

/* ─────────────────────────────────────────────────────
   Early Framebuffer Console (pre-compositor)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t *fb;           /* Pointer to framebuffer memory             */
    uint32_t  width;
    uint32_t  height;
    uint32_t  stride;
    uint32_t  cursor_x;
    uint32_t  cursor_y;
    uint32_t  fg_color;     /* ARGB                                      */
    uint32_t  bg_color;
} nov_early_console;

/* ─────────────────────────────────────────────────────
   Nov-Boot API
   ───────────────────────────────────────────────────── */

/**
 * nov_boot_entry - UEFI EFI_MAIN entry point.
 * Collects memory map, framebuffer, ACPI table pointers from UEFI.
 * Loads the NovCore kernel from NovFS partition.
 * Builds nov_boot_info and jumps to kernel entry.
 */
void nov_boot_entry(void *uefi_image_handle, void *uefi_system_table);

/**
 * nov_boot_load_kernel - Find, verify (SHA-256+Secure Boot), and map the kernel.
 * @info: Boot info block to populate with kernel addresses.
 */
int nov_boot_load_kernel(nov_boot_info *info);

/**
 * nov_boot_load_initramfs - Load the compressed initramfs into contiguous RAM.
 * Contains: NVMe driver, display driver, basic VFS server.
 */
int nov_boot_load_initramfs(nov_boot_info *info);

/**
 * nov_boot_select_snapshot - Determine which NovFS snapshot to boot.
 * Reads the bootloader configuration from the EFI system partition.
 * On rollback mode, returns the previous snapshot ID.
 * @info: Boot info to fill rollback_snapshot_id.
 */
int nov_boot_select_snapshot(nov_boot_info *info);

/**
 * nov_boot_draw_logo - Render the NovOS "N" wordmark to the framebuffer.
 * Called immediately from UEFI, before the kernel even loads.
 * Provides a premium "instant on" feel.
 */
void nov_boot_draw_logo(nov_early_console *con);

/**
 * nov_boot_update_progress - Animate the minimal boot progress bar.
 * @stage: Current boot stage (BOOT_STAGE_*).
 */
void nov_boot_update_progress(nov_early_console *con, nov_boot_stage stage);

/**
 * nov_boot_panic - Unrecoverable boot failure.
 * Renders a readable error screen and freezes the system safely.
 * Does NOT print a cryptic kernel panic; provides recovery instructions.
 */
void nov_boot_panic(nov_early_console *con, const char *msg) __attribute__((noreturn));

/**
 * nov_boot_verify_kernel - Verify Secure Boot signature.
 * Checks the kernel hash against the db signature list.
 * If verification fails and Secure Boot is active: halt.
 * If Secure Boot is disabled: warn but continue.
 */
bool nov_boot_verify_kernel(const nov_boot_info *info);

#endif /* NOV_BOOT_H */
