# TASK 2: FILESYSTEM DESIGN

## 1. ARCHITECTURE DECISION
**Native Filesystem: NovFS**
NovOS utilizes NovFS, an advanced 64-bit Copy-on-Write (CoW) B-tree based filesystem designed explicitly for ultra-fast NVMe storage on consumer desktops (Features 10, 11, 13). 

**Justification:**
- Traditional journaling (EXT4/NTFS) incurs overhead when overwriting blocks and makes instant rollbacks complex. CoW fundamentally enables instant snapshots (Feature 11) because taking a snapshot simply means freezing the current B-tree root; new writes go to new blocks.
- **Self-Healing (Feature 10):** NovFS maintains checksums for all metadata and data blocks. If a bit flip or corruption is detected on read, the OS automatically retrieves the redundant copy or triggers the healing agent.
- **Multi-FS Compatibility:** To support legacy drives (Feature 14), NovOS runs a Virtual Filesystem (VFS) server. Native NTFS and EXT4 drivers are loaded as isolated user-mode services, providing near-native Read/Write speeds. APFS is supported as Read-Only via a reverse-engineered APFS container parser.

## 2. TECHNICAL SPEC
**Inode Structure & Block Allocation**
- Highly compact 128-byte inodes.
- **Inline limits:** Files smaller than 60 bytes are stored directly inside the inode, avoiding a secondary NVMe block fetch (crucial for small config files and OS metadata).
- **Extent-based:** Large files allocate contiguous extents rather than single blocks, drastically reducing metadata overhead for massive game files or video assets.

**Snapshots & One-Click Rollback (Feature 11)**
- Updates are applied on a live clone of the system subvolume (Feature 7).
- If an update fails or the user triggers a rollback, `nov-bootloader` is instructed to mount the previous snapshot ID as the root (`/`). Rollbacks are instantaneous pointer swaps and require only a reboot.

**Encryption Integration (Feature 65)**
- File-Based Encryption (FBE) rather than Full-Disk Encryption (FDE).
- Every file can be encrypted with a unique key. The keys are managed by a local hardware enclave (TPM 2.0 or Pluton) and are handed exclusively to the specific native container (NovPod) that has rights to that file. 
- The OS boots without a password because the base system files are unencrypted, fulfilling the sub-5-second boot requirement, while user files remain securely locked until login.

**Multi-FS Compatibility Layer**
The `nov-vfs` daemon implements a uniform translation layer. When a USB drive formatted as NTFS is inserted:
1. `nov-udev` detects the partition.
2. `nov-vfs` spawns an isolated `fs-ntfs` capability server.
3. The server translates NTFS MFT entries into temporary NovOS virtual inodes.

## 3. DATA STRUCTURES
```c
// NovFS Core Inode Structure
struct novfs_inode {
    uint64_t inode_number;
    uint32_t uid; 
    uint32_t gid;
    uint64_t size;
    uint32_t flags;         // Is encrypted? Is snapshot?
    uint64_t access_time;
    uint64_t modify_time;
    
    // Inline data optimization
    union {
        uint8_t  inline_data[60]; // If size < 60
        struct {
            uint64_t extent_tree_root;
            uint32_t encryption_key_id;
        } blocks;
    } storage;
    
    uint32_t checksum_crc32c;
};
```

## 4. PERFORMANCE TARGETS
- **Sequential Overhead:** Maintain > 98% of raw NVMe bandwidth (NTFS typically sits at ~80-85%).
- **Random 4K Reads:** +20% faster than EXT4 and +35% faster than NTFS due to aggressive B-tree caching mapping directly to the microkernel's memory manager.
- **Snapshot Creation:** < 10 milliseconds (O(1) complexity).
- **Rollback Execution:** < 2 seconds (pointer swap + OS restart).

## 5. RISKS + MITIGATIONS
- **Risk:** Copy-on-Write causes severe free-space fragmentation over time, especially with databases or large P2P game downloads.
  - *Mitigation:* A background E-core defragmentation daemon dynamically relocates heavily fragmented extents into contiguous blocks while the system is idle or the user is not gaming/working heavily.
- **Risk:** FBE encryption degrades sequential read speeds.
  - *Mitigation:* Aggressively utilize AES-NI or ARM Cryptography Extensions to ensure encryption overhead does not bottleneck PCIe Gen4/Gen5 SSDs.

## 6. DEPENDENCIES
- **Kernel Memory Manager (Task 1):** NovFS relies heavily on the kernel page cache and NovZRAM for metadata caching.
- **Privacy Model (Task 5):** Requires secure token/key passing for FBE decryption per application.
- **App Ecosystem (Task 7):** Package manager utilizes the snapshot feature prior to installing new, untrusted software.
