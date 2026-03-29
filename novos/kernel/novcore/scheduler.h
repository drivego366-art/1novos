/**
 * NovCore Microkernel - Hardware-Aware Dual-Mode Scheduler
 * NovOS Kernel v0.1 - Phase 1 Foundation
 *
 * Topology-aware scheduler with real-time + interactive + background
 * priority classes. Integrates Intel Thread Director / AMD CPPC.
 * Dual-mode: Normal and Battery-Saver (E-core only for background).
 */

#ifndef NOVCORE_SCHEDULER_H
#define NOVCORE_SCHEDULER_H

#include <stdint.h>
#include <stdbool.h>
#include "ipc.h"

/* ─────────────────────────────────────────────────────
   CPU Core Classes (discovered at boot via CPUID/ACPI)
   ───────────────────────────────────────────────────── */
#define CORE_CLASS_P   0   /* Performance core (Intel Big / AMD Fast) */
#define CORE_CLASS_E   1   /* Efficiency core (Intel Small / AMD Slow) */
#define CORE_CLASS_UNK 2   /* Unknown / symmetric CPU                 */

/* ─────────────────────────────────────────────────────
   Scheduler Operating Modes
   ───────────────────────────────────────────────────── */
#define SCHED_MODE_NORMAL      0   /* Default                               */
#define SCHED_MODE_BATTERY     1   /* Parks P-cores; lowest tick rate       */
#define SCHED_MODE_PERFORMANCE 2   /* All cores at max freq; gaming/compile */

/* ─────────────────────────────────────────────────────
   CPU Topology Descriptor
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t core_id;
    uint8_t  core_class;      /* CORE_CLASS_P or CORE_CLASS_E             */
    uint32_t base_freq_mhz;
    uint32_t boost_freq_mhz;
    uint8_t  numa_node;
    bool     online;
} nov_cpu_core;

/* ─────────────────────────────────────────────────────
   Run Queue (per-core; lock-free ring)
   ───────────────────────────────────────────────────── */
#define RQ_MAX_THREADS 1024

typedef struct {
    uint32_t      core_id;
    nov_thread   *threads[RQ_MAX_THREADS];
    uint32_t      head;
    uint32_t      tail;
    uint64_t      total_ticks;
} nov_run_queue;

/* ─────────────────────────────────────────────────────
   Global Scheduler State
   ───────────────────────────────────────────────────── */
typedef struct {
    uint8_t       mode;                /* SCHED_MODE_* */
    uint32_t      num_cores;
    nov_cpu_core *cores;
    nov_run_queue *run_queues;         /* One per physical core */
    uint64_t      tick_rate_hz;        /* 1000 normal, 100 battery-saver */
    bool          hybrid_cpu_present;  /* True = Intel-12th+ or Zen5 hybrid */
} nov_scheduler;

/* ─────────────────────────────────────────────────────
   CPU Affinity Masks (bit-per-core, up to 64 cores)
   ───────────────────────────────────────────────────── */
#define MASK_ALL_P_CORES   0x0000FFFFFFFFFFFFull  /* Caller fills from topology */
#define MASK_E_CORES_ONLY  0xFFFFFFFF00000000ull
#define MASK_ALL_CORES     0xFFFFFFFFFFFFFFFFull

/* ─────────────────────────────────────────────────────
   Scheduler API
   ───────────────────────────────────────────────────── */

/**
 * nov_sched_init - Discover CPU topology and build run queues.
 * Must be called before any thread creation.
 */
int nov_sched_init(nov_scheduler *sched);

/**
 * nov_sched_set_mode - Switch operating mode (e.g. on AC/battery event).
 * In BATTERY mode: P-cores are idled for BACKGROUND tasks; tick drops.
 */
int nov_sched_set_mode(nov_scheduler *sched, uint8_t mode);

/**
 * nov_thread_spawn - Create and enqueue a new thread.
 * @priority_class: PRIO_REALTIME / PRIO_INTERACTIVE / PRIO_BACKGROUND
 * @affinity_mask:  Optional explicit core mask; 0 = auto-assign.
 */
nov_thread *nov_thread_spawn(void   (*entry)(void *),
                             void    *arg,
                             uint8_t  priority_class,
                             uint64_t affinity_mask);

/**
 * nov_pin_threads - Force all threads of a NovPod onto a core mask.
 * Used by Game Mode to pin game threads to P-cores; companions to E-cores.
 */
int nov_pin_threads(uint32_t pod_id, uint64_t core_mask);

/**
 * nov_thread_yield - Voluntarily yield the current time slice.
 */
void nov_thread_yield(void);

/**
 * nov_sched_tick - Called by the hardware timer ISR. Picks next thread.
 * Returns the thread to switch to.
 */
nov_thread *nov_sched_tick(nov_scheduler *sched, uint32_t current_core_id);

#endif /* NOVCORE_SCHEDULER_H */
