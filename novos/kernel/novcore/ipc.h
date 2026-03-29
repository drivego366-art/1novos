/**
 * NovCore Microkernel - Capability-Based IPC Interface
 * NovOS Kernel v0.1 - Phase 1 Foundation
 *
 * IPC message passing with cryptographic capability tokens.
 * All inter-process communication goes through this broker.
 */

#ifndef NOVCORE_IPC_H
#define NOVCORE_IPC_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   Capability Resource Types (must match NovShield defs)
   ───────────────────────────────────────────────────── */
#define CAPS_CAMERA        0x01
#define CAPS_MIC           0x02
#define CAPS_NETWORK       0x03
#define CAPS_SCREEN_RECORD 0x04
#define CAPS_CLIPBOARD     0x05
#define CAPS_FILESYSTEM    0x06
#define CAPS_GPU_DIRECT    0x07

/* ─────────────────────────────────────────────────────
   Priority Classes (for the hardware-aware scheduler)
   ───────────────────────────────────────────────────── */
#define PRIO_REALTIME      0   /* Compositor, Input, Audio  -> P-Cores */
#define PRIO_INTERACTIVE   1   /* Foreground UI             -> P-Cores */
#define PRIO_BACKGROUND    2   /* Updates, Indexing         -> E-Cores  */

/* ─────────────────────────────────────────────────────
   Core IPC Message Packet
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t sender_id;
    uint32_t capability_token;   /* Cryptographic proof of permission    */
    uint32_t operation_code;
    size_t   payload_size;
    void    *payload_ptr;        /* Zero-copy: mapped into receiver's VM */
} nov_ipc_msg;

/* ─────────────────────────────────────────────────────
   Thread Scheduler Node
   ───────────────────────────────────────────────────── */
typedef struct nov_ipc_port nov_ipc_port_t;

typedef struct {
    uint32_t         tid;
    uint8_t          priority_class;        /* PRIO_* constants above   */
    bool             allowed_on_p_core;
    bool             allowed_on_e_core;
    uint64_t         vram_allocation_quota; /* bytes; 0 = unlimited      */
    nov_ipc_port_t  *active_ports;
} nov_thread;

/* ─────────────────────────────────────────────────────
   Capability Ticket (cryptographically signed)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t issuer_kernel_id;
    uint64_t grantee_pid;
    uint32_t resource_type;     /* CAPS_* constant                      */
    uint64_t target_id;         /* e.g. specific file or device handle  */
    uint32_t flags;             /* READ, WRITE, ONCE, PERSISTENT        */
    uint8_t  signature[64];     /* Ed25519 signature over above fields  */
} capability_ticket;

/* ─────────────────────────────────────────────────────
   Audit Log Entry (lockless ring buffer)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t timestamp_ns;
    uint32_t caller_pid;
    uint32_t resource_type;
    uint64_t target_id;
    bool     access_granted;
} nov_audit_entry;

/* ─────────────────────────────────────────────────────
   Public IPC API
   ───────────────────────────────────────────────────── */

/**
 * nov_ipc_send - Send a capability-checked IPC message.
 * @msg:   Populated nov_ipc_msg. payload_ptr is zero-copy mapped.
 * @Returns: 0 on success, -EPERM if capability check fails.
 */
int nov_ipc_send(const nov_ipc_msg *msg);

/**
 * nov_ipc_recv - Block until a message arrives on the calling thread's port.
 * @out: Output message buffer. payload_ptr points into shared memory.
 */
int nov_ipc_recv(nov_ipc_msg *out);

/**
 * nov_check_capability - Kernel-internal capability validator.
 * Called by the IPC broker before routing any message.
 * Emits an entry to the lockless audit ring.
 */
bool nov_check_capability(uint32_t caller_pid,
                          int      resource_type,
                          uint64_t target_id);

/**
 * nov_grant_capability - Kernel grants a signed capability ticket.
 * Only callable from ring-0 or a trusted capability server.
 */
capability_ticket *nov_grant_capability(uint64_t grantee_pid,
                                        uint32_t resource_type,
                                        uint64_t target_id,
                                        uint32_t flags);

/**
 * nov_revoke_capability - Immediately invalidates a ticket.
 * The kernel's capability cache is cleared atomically.
 */
void nov_revoke_capability(const capability_ticket *ticket);

/* ─────────────────────────────────────────────────────
   Audit Ring Buffer API (for the Privacy Monitor)
   ───────────────────────────────────────────────────── */
void               nov_audit_ring_init(size_t capacity);
void               nov_audit_ring_push(const nov_audit_entry *entry);
const nov_audit_entry *nov_audit_ring_pop(void);

#endif /* NOVCORE_IPC_H */
