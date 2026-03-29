/**
 * NovCore Microkernel - Memory Manager (NovZRAM + Page Deduplication)
 * NovOS Kernel v0.1 - Phase 1 Foundation
 *
 * Manages virtual memory, page compression (NovZRAM), and background
 * page deduplication for shared libraries across NovPod containers.
 * Target: <2GB idle RAM footprint for full OS.
 */

#ifndef NOVCORE_MEMORY_H
#define NOVCORE_MEMORY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   Memory Zone Tags
   ───────────────────────────────────────────────────── */
#define MEM_ZONE_KERNEL    0   /* NovCore kernel data (locked, never swapped)  */
#define MEM_ZONE_USER      1   /* NovPod application memory                    */
#define MEM_ZONE_SHARED    2   /* Zero-copy IPC shared rings                   */
#define MEM_ZONE_VRAM      3   /* GPU-visible memory (DMA-mapped)              */
#define MEM_ZONE_ZRAM      4   /* Virtual zone — pages in NovZRAM pool         */

/* Page size: 4KiB standard; 2MiB huge-pages for game assets */
#define NOV_PAGE_SIZE      4096UL
#define NOV_HUGE_PAGE_SIZE (2UL * 1024 * 1024)

/* ─────────────────────────────────────────────────────
   Physical Page Descriptor
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t phys_addr;
    uint32_t ref_count;         /* For deduplication: >1 = shared       */
    uint8_t  zone;              /* MEM_ZONE_* tag                       */
    bool     compressed;        /* Resident in NovZRAM?                 */
    uint32_t compressed_size;   /* Bytes used in ZRAM pool              */
    uint64_t dedup_hash;        /* xxHash64 for fast dedup comparison   */
    uint32_t pod_owner_id;      /* Which NovPod allocated this page     */
} nov_page;

/* ─────────────────────────────────────────────────────
   Virtual Address Space (per NovPod)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t    base;           /* Virtual start of region              */
    size_t      length;
    uint32_t    flags;          /* R/W/X flags + COW bit                */
    nov_page  **page_table;     /* Sparse 4-level page table            */
    uint32_t    pod_id;
} nov_vm_region;

/* ─────────────────────────────────────────────────────
   NovZRAM Pool (in-memory compressed swap)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint8_t  *pool_base;        /* Pre-allocated zram memory pool       */
    size_t    pool_size;        /* Total pool bytes                     */
    size_t    used_bytes;       /* Currently occupied bytes             */
    uint32_t  compression_algo; /* 0=LZ4 (fast), 1=ZSTD (dense)        */
    uint64_t  pages_compressed;
    uint64_t  pages_decompressed;
} nov_zram_pool;

/* ─────────────────────────────────────────────────────
   Memory Manager Global State
   ───────────────────────────────────────────────────── */
typedef struct {
    size_t       total_phys_bytes;
    size_t       free_phys_bytes;
    size_t       kernel_reserved_bytes;
    nov_page    *page_array;        /* One entry per physical page      */
    uint64_t     page_count;
    nov_zram_pool zram;
    uint64_t     dedup_saved_bytes; /* Bytes recovered via dedup        */
} nov_mem_manager;

/* ─────────────────────────────────────────────────────
   Public Memory API
   ───────────────────────────────────────────────────── */

/**
 * nov_mem_init - Scan physical memory map (from bootloader) and build page array.
 * Must be called early in boot, before any allocation.
 */
int nov_mem_init(nov_mem_manager *mgr,
                 void            *phys_map,
                 size_t           phys_map_len);

/**
 * nov_alloc_pages - Allocate contiguous physical pages.
 * @zone:  Preferred zone (kernel/user/VRAM). Falls back if unavailable.
 * @count: Number of 4KiB pages to allocate.
 * Returns physical start address or 0 on failure.
 */
uint64_t nov_alloc_pages(nov_mem_manager *mgr,
                         uint8_t          zone,
                         uint64_t         count);

/**
 * nov_free_pages - Return pages to the free pool.
 */
void nov_free_pages(nov_mem_manager *mgr, uint64_t phys_addr, uint64_t count);

/**
 * nov_zram_compress - Compress an idle page into the NovZRAM pool.
 * Called automatically when a NovPod is minimized or backgrounded.
 */
int nov_zram_compress(nov_mem_manager *mgr, nov_page *page);

/**
 * nov_zram_decompress - Restore a compressed page on access fault.
 */
int nov_zram_decompress(nov_mem_manager *mgr, nov_page *page);

/**
 * nov_dedup_scan - Background task: scan user pages and merge identical ones.
 * Runs on E-cores only. Saves memory by sharing read-only library pages.
 */
void nov_dedup_scan(nov_mem_manager *mgr);

/**
 * nov_mem_pressure_level - Returns 0..100 indicating memory pressure.
 * Used by the AI subsystem to decide whether to eject LLM weights.
 */
uint8_t nov_mem_pressure_level(const nov_mem_manager *mgr);

#endif /* NOVCORE_MEMORY_H */
