/**
 * NovShield - Kernel-Level Security + Privacy Subsystem
 * NovOS Security v0.1 - Phase 2
 *
 * Zero-trust capability sandboxing (NovPods), real-time privacy audit,
 * File-Based Encryption key management via TPM 2.0/Pluton,
 * and the Telemetry Control Ring-0 network filter.
 */

#ifndef NOVSHIELD_H
#define NOVSHIELD_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "../novcore/ipc.h"

/* ─────────────────────────────────────────────────────
   NovPod - Process Namespace Isolation Unit
   ───────────────────────────────────────────────────── */
#define POD_FLAG_NETWORK_NS   (1 << 0)  /* Isolated network namespace    */
#define POD_FLAG_PID_NS       (1 << 1)  /* Isolated PID namespace        */
#define POD_FLAG_MOUNT_NS     (1 << 2)  /* Private filesystem view       */
#define POD_FLAG_IPC_NS       (1 << 3)  /* Isolated IPC namespace        */
#define POD_FLAG_SANDBOXED    (0xF)     /* All isolation flags combined  */
#define POD_FLAG_COMPAT_LINUX (1 << 4)  /* Running a Linux ELF binary    */
#define POD_FLAG_COMPAT_ANDR  (1 << 5)  /* Running Android ART process   */

typedef struct {
    uint32_t         pod_id;
    char             app_id[128];        /* e.g. "com.novos.terminal"    */
    uint32_t         flags;              /* POD_FLAG_* bitmask           */
    uint32_t         pid_root;           /* Root PID inside namespace    */
    char             fs_root[256];       /* Private chroot path          */
    capability_ticket *capabilities;     /* Granted capability array     */
    uint32_t          cap_count;
    uint64_t          ram_quota_bytes;   /* 0 = OS decides dynamically   */
    bool              game_mode_active;
} nov_pod;

/* ─────────────────────────────────────────────────────
   Telemetry Level (ring-0 network filter)
   ───────────────────────────────────────────────────── */
typedef enum {
    TELEMETRY_PARANOIA   = 0, /* Drop ALL OS-initiated outbound traffic */
    TELEMETRY_STRICT     = 1, /* Allow only NTP + security update hashes*/
    TELEMETRY_BALANCED   = 2, /* Default: anon hw surveys + crash dumps  */
    TELEMETRY_OPEN       = 3, /* Beta testers: full diagnostics          */
} nov_telemetry_level;

/* ─────────────────────────────────────────────────────
   File-Based Encryption Key Record
   ───────────────────────────────────────────────────── */
#define FBE_KEY_BYTES 32  /* AES-256 */

typedef struct {
    uint32_t key_id;
    uint8_t  master_key_wrapped[64];  /* Wrapped by TPM/Pluton           */
    uint32_t pod_owner_id;            /* Only this pod can unwrap        */
    uint64_t inode_bound;             /* 0 = pod-wide key                */
} nov_fbe_key;

/* ─────────────────────────────────────────────────────
   Portal File Picker (out-of-process implicit capability)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t requesting_pod_id;
    char     requested_path[256];       /* Populated by user in picker   */
    bool     write_permission;
    bool     used;                      /* One-time token: expires after use */
} nov_portal_request;

/* ─────────────────────────────────────────────────────
   NovShield Public API
   ───────────────────────────────────────────────────── */

/**
 * novshield_create_pod - Spawn a new isolated NovPod for an application.
 * @app_id:     Reverse-DNS app identifier from the .nba manifest.
 * @flags:      POD_FLAG_* combination.
 * Returns a new pod or NULL if resource limits exceeded.
 */
nov_pod *novshield_create_pod(const char *app_id, uint32_t flags);

/**
 * novshield_destroy_pod - Terminate all threads; release namespaces and memory.
 */
void novshield_destroy_pod(nov_pod *pod);

/**
 * novshield_grant_portal - User manually selected a file via the Portal picker.
 * The kernel implicitly grants a one-time capability token to the requesting pod.
 */
int novshield_grant_portal(nov_pod *pod, nov_portal_request *req);

/**
 * novshield_set_telemetry - Installs/updates the ring-0 network filter rule.
 * Changing the level takes effect within one kernel tick (<1ms).
 */
int novshield_set_telemetry(nov_telemetry_level level);

/**
 * novshield_fbe_create_key - Generate a new FBE key and seal it in the TPM.
 * Returns a key_id to store in the NovFS inode.
 */
uint32_t novshield_fbe_create_key(uint32_t pod_id, uint64_t inode_number);

/**
 * novshield_fbe_unlock_key - Unwrap and return the AES key for decryption.
 * Only succeeds if the calling pod owns the key AND the user is authenticated.
 */
int novshield_fbe_unlock_key(uint32_t key_id, uint32_t pod_id,
                              uint8_t key_out[FBE_KEY_BYTES]);

/**
 * novshield_privacy_query - Returns recent audit log entries for the UI dashboard.
 * @since_ns: Return entries newer than this nanosecond timestamp.
 */
int novshield_privacy_query(uint64_t since_ns,
                             nov_audit_entry *out_buf,
                             uint32_t        out_cap);

/**
 * novshield_kill_permission - Revoke a capability and optionally kill the pod.
 * Called from the "one-click kill switch" in the Privacy Monitor UI.
 */
int novshield_kill_permission(uint32_t pod_id, uint32_t resource_type, bool kill_process);

#endif /* NOVSHIELD_H */
