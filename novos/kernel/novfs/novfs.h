/**
 * NovFS - Copy-on-Write B-tree Filesystem
 * NovOS Filesystem v0.1 - Phase 2
 *
 * 64-bit CoW B-tree filesystem with O(1) snapshots, inline small files,
 * File-Based Encryption (FBE) via AES-256-XTS, and built-in CRC32C checksums.
 * All inode operations surface through the VFS capability server (nov-vfs).
 */

#ifndef NOVFS_H
#define NOVFS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   Filesystem Constants
   ───────────────────────────────────────────────────── */
#define NOVFS_MAGIC         0x4E4F5646 /* 'NOVF' */
#define NOVFS_VERSION       1
#define NOVFS_BLOCK_SIZE    4096U
#define NOVFS_INLINE_LIMIT  60         /* Files ≤60 bytes stored inline   */
#define NOVFS_INODE_SIZE    128        /* Bytes per inode on disk         */

/* Flags for novfs_inode.flags */
#define INODE_FLAG_ENCRYPTED    (1 << 0)
#define INODE_FLAG_SNAPSHOT     (1 << 1)
#define INODE_FLAG_INLINE       (1 << 2)  /* Data stored in inline_data[] */
#define INODE_FLAG_VECTOR_IDX   (1 << 3)  /* Has AI semantic vector data  */
#define INODE_FLAG_IMMUTABLE    (1 << 4)  /* .nba bundle: read-only       */

/* ─────────────────────────────────────────────────────
   Core Inode (128 bytes, NVMe-optimized layout)
   ───────────────────────────────────────────────────── */
typedef struct __attribute__((packed)) {
    uint64_t inode_number;      /* Unique 64-bit inode ID                */
    uint32_t uid;
    uint32_t gid;
    uint64_t size;              /* Logical file size in bytes            */
    uint32_t flags;             /* INODE_FLAG_* bitmask                  */
    uint64_t access_time_ns;
    uint64_t modify_time_ns;
    uint64_t create_time_ns;

    /* Inline data OR extent tree root */
    union {
        uint8_t  inline_data[60];   /* Used when INODE_FLAG_INLINE is set */
        struct {
            uint64_t extent_tree_root;    /* Root block of the B-tree     */
            uint32_t encryption_key_id;   /* Index into TPM key store     */
            uint8_t  _pad[24];
        } blocks;
    } storage;

    uint32_t checksum_crc32c;   /* CRC32C over all above fields          */
} novfs_inode;

/* ─────────────────────────────────────────────────────
   B-tree Extent Node (for large files)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t logical_offset;    /* Byte offset in the file               */
    uint64_t phys_block;        /* Starting NVMe block address           */
    uint64_t length_blocks;     /* Contiguous block run                  */
    uint32_t flags;             /* Compressed? CoW pending?             */
    uint32_t checksum;
} novfs_extent;

/* ─────────────────────────────────────────────────────
   Superblock (first 4096 bytes of the partition)
   ───────────────────────────────────────────────────── */
typedef struct __attribute__((packed)) {
    uint32_t magic;             /* NOVFS_MAGIC                          */
    uint32_t version;           /* NOVFS_VERSION                        */
    uint64_t total_blocks;
    uint64_t free_blocks;
    uint64_t inode_table_root;  /* Root of the global inode B-tree      */
    uint64_t snapshot_tree_root;/* Active snapshot catalog              */
    uint64_t vector_db_root;    /* Semantic vector index root block     */
    uint64_t uuid[2];           /* 128-bit partition UUID               */
    uint32_t block_size;        /* Always NOVFS_BLOCK_SIZE              */
    uint32_t checksum_crc32c;
} novfs_superblock;

/* ─────────────────────────────────────────────────────
   Snapshot Descriptor
   ───────────────────────────────────────────────────── */
typedef struct {
    uint64_t snapshot_id;
    uint64_t creation_time_ns;
    uint64_t btree_root;        /* Frozen copy of the B-tree root ptr   */
    char     label[64];         /* Human-readable name (e.g. "pre-update") */
    bool     is_active_root;    /* True = currently mounted as system / */
} novfs_snapshot;

/* ─────────────────────────────────────────────────────
   Virtual Inode (runtime; wraps novfs_inode)
   ───────────────────────────────────────────────────── */
typedef struct {
    novfs_inode  on_disk;
    uint64_t     snapshot_id;       /* Snapshot this inode belongs to   */
    uint32_t     ref_count;         /* Kernel reference counting        */
    bool         dirty;             /* Modified since last flush?        */
    void        *private_data;      /* FS-type specific extension ptr   */
} novfs_vnode;

/* ─────────────────────────────────────────────────────
   VFS Translation Layer (for NTFS/EXT4 compatibility)
   ───────────────────────────────────────────────────── */
typedef enum {
    FS_TYPE_NOVFS,
    FS_TYPE_NTFS,
    FS_TYPE_EXT4,
    FS_TYPE_APFS,   /* Read-only */
    FS_TYPE_TMPFS,
} novfs_type;

typedef struct {
    novfs_type     type;
    char           mount_point[256];
    void          *driver_ctx;      /* Opaque driver state (NTFS/EXT4)  */
    bool           read_only;
    bool           sandbox_isolated;/* True = NovPod filesystem overlay */
} nov_mount;

/* ─────────────────────────────────────────────────────
   NovFS Public API
   ───────────────────────────────────────────────────── */

int novfs_format(int device_fd, const char *label);
int novfs_mount(nov_mount *mnt, int device_fd, uint64_t flags);
int novfs_unmount(nov_mount *mnt, bool force);

/* Inode operations */
novfs_vnode *novfs_inode_get(nov_mount *mnt, uint64_t inode_number);
novfs_vnode *novfs_create(nov_mount *mnt, uint64_t parent_inode, const char *name, uint32_t flags);
int          novfs_unlink(nov_mount *mnt, uint64_t inode_number);
int          novfs_rename(nov_mount *mnt, uint64_t old_parent, uint64_t new_parent, const char *name);

/* Data I/O */
ssize_t novfs_read(novfs_vnode *vnode, void *buf, size_t len, uint64_t offset);
ssize_t novfs_write(novfs_vnode *vnode, const void *buf, size_t len, uint64_t offset);

/* Snapshots (O(1) pointer-swap) */
novfs_snapshot *novfs_snapshot_create(nov_mount *mnt, const char *label);
int             novfs_snapshot_rollback(nov_mount *mnt, uint64_t snapshot_id);
int             novfs_snapshot_delete(nov_mount *mnt, uint64_t snapshot_id);

/* Integrity */
int  novfs_verify_checksum(novfs_vnode *vnode);
void novfs_defrag_background(nov_mount *mnt);  /* Runs on E-cores idle time */

/* Semantic vector index (for NovMind AI integration) */
int novfs_vector_store(nov_mount *mnt, uint64_t inode, const float *vec, uint32_t dim);
int novfs_vector_search(nov_mount *mnt, const float *query, uint32_t dim, int k, uint64_t *results_out);

#endif /* NOVFS_H */
