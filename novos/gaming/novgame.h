/**
 * NovGame - Gaming Subsystem: Direct GPU Scheduling + Game Mode
 * NovOS Gaming v0.1 - Phase 4
 *
 * Implements Console Mode architecture:
 *   - User-Mode Command Submission (UMCS): Game writes directly to GPU ring buffer
 *   - Process Purge: Background NovPods suspended/moved to E-cores
 *   - Shader Preloading (nov-shader-sync)
 *   - Hardware Overlay (FPS/CPU/Temp via Prism HW plane)
 *   - Cloud/Local Hybrid handoff trigger
 */

#ifndef NOVGAME_H
#define NOVGAME_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "../kernel/novcore/ipc.h"
#include "../kernel/novcore/scheduler.h"

/* ─────────────────────────────────────────────────────
   Game Mode State
   ───────────────────────────────────────────────────── */
typedef enum {
    GAME_MODE_OFF        = 0,
    GAME_MODE_ACTIVE     = 1,
    GAME_MODE_CLOUD_HAND = 2,   /* Cloud/Local hybrid engaged */
} nov_game_mode_state;

/* GPU Submission Mode */
#define GPU_SUBMIT_STANDARD   0  /* Normal kernel-mediated submission      */
#define GPU_SUBMIT_USERMODE   1  /* UMCS: game writes directly to HW queue */

/* ─────────────────────────────────────────────────────
   GPU Hardware Queue Handle
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t  gpu_device_id;
    void     *ring_buffer_vaddr;   /* Mapped into game process's VA space  */
    size_t    ring_buffer_size;
    uint32_t  doorbell_offset;     /* MMIO offset to kick the GPU          */
    uint32_t  fence_id;            /* GPU fence for synchronization        */
    bool      active;
} nov_gpu_queue;

/* ─────────────────────────────────────────────────────
   HW Performance Overlay Data (polled from kernel rings)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t fps;
    float    cpu_usage_pct;        /* 0.0 → 100.0                          */
    float    gpu_usage_pct;
    float    cpu_temp_c;
    float    gpu_temp_c;
    uint64_t vram_used_bytes;
    uint64_t ram_used_bytes;
    float    input_latency_ms;
} nov_perf_overlay;

/* ─────────────────────────────────────────────────────
   Shader Preload Cache Entry
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t pso_hash;             /* Pipeline State Object hash key      */
    void    *compiled_blob;        /* Pre-compiled spirv/dxbc blob        */
    size_t   blob_size;
    bool     from_community_db;    /* Fetched from PSO community cache?   */
} nov_shader_cache_entry;

/* ─────────────────────────────────────────────────────
   Game Session Descriptor
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t              game_pid;
    char                  game_id[128];    /* Reverse-DNS game identifier  */
    nov_game_mode_state   state;
    uint8_t               gpu_submit_mode; /* GPU_SUBMIT_*                */
    nov_gpu_queue         hw_queue;
    uint64_t              p_core_mask;     /* Cores pinned to game thread  */
    uint32_t             *suspended_pods;  /* Array of paused pod IDs      */
    uint32_t              suspended_count;
    uint32_t             *companion_pods;  /* Discord, OBS → E-cores only  */
    uint32_t              companion_count;
    nov_perf_overlay      overlay;
    double                target_fps;
    bool                  shader_sync_done;
} nov_game_session;

/* ─────────────────────────────────────────────────────
   NovGame Public API
   ───────────────────────────────────────────────────── */

/**
 * novgame_enter_game_mode - Full Game Mode activation sequence.
 *
 * Steps:
 *   1. Suspend non-essential NovPods (SIGSTOP → NovZRAM/NVMe swap)
 *   2. Migrate whitelisted companions (Discord, OBS) to E-cores only
 *   3. Grant UMCS GPU queue to the game process
 *   4. Pin game threads to all P-cores
 *   5. Signal Prism for Direct Scanout
 *   6. Engage HW performance overlay on compositor hardware plane
 *
 * @sched:    Pointer to the global scheduler state.
 * @game_pid: PID of the detected game process.
 * @game_id:  Reverse-DNS game identifier (for shader cache lookup).
 * Returns a nov_game_session handle, or NULL on failure.
 */
nov_game_session *novgame_enter_game_mode(nov_scheduler *sched,
                                           uint32_t       game_pid,
                                           const char    *game_id);

/**
 * novgame_exit_game_mode - Restore normal OS state.
 * Resumes all suspended NovPods; returns GPU queue; re-enables compositor.
 */
void novgame_exit_game_mode(nov_game_session *session, nov_scheduler *sched);

/**
 * novgame_grant_gpu_queue - Allocate and map a dedicated GPU HW command queue.
 * Returns the queue handle, or NULL if the GPU doesn't support SR-IOV / queue isolation.
 */
nov_gpu_queue *novgame_grant_gpu_queue(uint32_t game_pid, uint32_t gpu_device_id);

/**
 * novgame_release_gpu_queue - Reclaim the GPU queue from the game process.
 */
void novgame_release_gpu_queue(nov_gpu_queue *queue);

/**
 * novgame_shader_sync - Pre-compile all PSOs for a game before launch.
 * Fetches from the community PSO database first; falls back to local compile.
 * @game_id:       Identifier used to query the PSO database.
 * @out_entry_count: Number of PSO entries compiled.
 * Returns array of cache entries; caller frees.
 */
nov_shader_cache_entry *novgame_shader_sync(const char *game_id,
                                             uint32_t   *out_entry_count);

/**
 * novgame_overlay_update - Poll kernel ring buffers and update perf metrics.
 * Called 4x/second; the Prism HW overlay reads from this struct.
 * Zero overhead on the game process (kernel lockless reads only).
 */
void novgame_overlay_update(nov_game_session *session);

/**
 * novgame_check_cloud_handoff - Evaluate if cloud gaming handoff should engage.
 * If local GPU can't sustain target FPS, triggers nov-stream-agent.
 * @session: Active game session.
 * Returns true if handoff was triggered.
 */
bool novgame_check_cloud_handoff(nov_game_session *session);

/**
 * novgame_detect_process - Called by nov-device on every new process creation.
 * Checks if the process belongs to a known game (via app manifest tag).
 * Returns true if Game Mode should be auto-engaged.
 */
bool novgame_detect_process(uint32_t pid, const char *binary_path);

#endif /* NOVGAME_H */
