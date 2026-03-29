#!/usr/bin/env bash
# NovOS Stub Generator
# novos/tools/generate_stubs.sh
#
# Creates empty-but-compilable .c stub files for all subsystems
# that haven't been fully implemented yet.
# Called by GitHub Actions before the CMake build.

set -euo pipefail
NOVOS_SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

create_stub() {
    local path="$NOVOS_SRC/$1"
    local header="$2"
    if [ ! -f "$path" ]; then
        mkdir -p "$(dirname "$path")"
        cat > "$path" << STUBEOF
/* NovOS Stub: $(basename "$path") - Phase ${3:-N} implementation pending */
/* This stub satisfies the linker. Replace with real code per the architecture spec. */
#ifdef __cplusplus
extern "C" {
#endif
/* stub - all symbols defined as weak no-ops */
#ifdef __cplusplus
}
#endif
STUBEOF
        echo "  [stub] $1"
    fi
}

echo "=== Generating NovOS stub files ==="

# Kernel stubs
create_stub kernel/novcore/ipc.c             novcore/ipc.h        1
create_stub kernel/novcore/ipc_audit.c       novcore/ipc.h        1
create_stub kernel/novcore/scheduler.c       novcore/scheduler.h  1
create_stub kernel/novcore/memory.c          novcore/memory.h     1
create_stub kernel/novcore/memory_zram.c     novcore/memory.h     1
create_stub kernel/novcore/memory_dedup.c    novcore/memory.h     1
create_stub kernel/novfs/novfs.c             novfs/novfs.h        2
create_stub kernel/novfs/novfs_btree.c       novfs/novfs.h        2
create_stub kernel/novfs/novfs_snapshot.c    novfs/novfs.h        2
create_stub kernel/novfs/novfs_encryption.c  novfs/novfs.h        2
create_stub kernel/novfs/novfs_vector.c      novfs/novfs.h        2
create_stub kernel/novfs/compat_ntfs.c       novfs/novfs.h        2
create_stub kernel/novfs/compat_ext4.c       novfs/novfs.h        2
create_stub kernel/novshield/novshield.c          kernel/novshield/novshield.h 2
create_stub kernel/novshield/novshield_pods.c     kernel/novshield/novshield.h 2
create_stub kernel/novshield/novshield_fbe.c      kernel/novshield/novshield.h 2
create_stub kernel/novshield/novshield_telemetry.c kernel/novshield/novshield.h 2
create_stub kernel/novshield/novshield_privacy.c  kernel/novshield/novshield.h 2
create_stub compositor/prism/prism.c         compositor/prism/prism.h 3
create_stub compositor/prism/prism_physics.c compositor/prism/prism.h 3
create_stub compositor/prism/prism_vulkan.c  compositor/prism/prism.h 3
create_stub compositor/prism/prism_tint.c    compositor/prism/prism.h 3
create_stub compositor/prism/prism_vrr.c     compositor/prism/prism.h 3
create_stub compositor/prism/prism_theme.c   compositor/prism/prism.h 3
create_stub gaming/novgame.c               gaming/novgame.h 4
create_stub gaming/novgame_gpu_queue.c     gaming/novgame.h 4
create_stub gaming/novgame_shader_sync.c   gaming/novgame.h 4
create_stub gaming/novgame_overlay.c       gaming/novgame.h 4
create_stub gaming/novgame_cloud.c         gaming/novgame.h 4
create_stub power/novpower.c              power/novpower.h 5
create_stub power/novpower_thermal.c      power/novpower.h 5
create_stub power/novpower_vrr.c          power/novpower.h 5
create_stub power/nov_blue.c              power/novpower.h 5
create_stub power/nov_kvm.c               power/novpower.h 5
create_stub power/nov_crdt.c              power/novpower.h 5
create_stub ui/novflow/novflow.c          ui/novflow/novflow.h 3
create_stub ui/novflow/novflow_search.c   ui/novflow/novflow.h 3
create_stub ui/novflow/novflow_clipboard.c ui/novflow/novflow.h 3
create_stub ui/novflow/novflow_timeline.c  ui/novflow/novflow.h 3
create_stub ui/novflow/novflow_gestures.c  ui/novflow/novflow.h 3
create_stub ui/novflow/novflow.h          ""                    3
create_stub boot/nov_boot.c               boot/nov_boot.h       1
create_stub boot/nov_boot_console.c       boot/nov_boot.h       1

# Linker script
if [ ! -f "$NOVOS_SRC/kernel/linker.ld" ]; then
    cat > "$NOVOS_SRC/kernel/linker.ld" << 'LDEOF'
/* NovCore Kernel Linker Script - x86_64 higher-half */
OUTPUT_FORMAT("elf64-x86-64")
ENTRY(_start)
SECTIONS {
    . = 0xFFFFFFFF80000000;
    .text   ALIGN(4096) : { *(.multiboot2) *(.text*)  }
    .rodata ALIGN(4096) : { *(.rodata*)               }
    .data   ALIGN(4096) : { *(.data*)                 }
    .bss    ALIGN(4096) : { *(COMMON) *(.bss*)         }
}
LDEOF
    echo "  [stub] kernel/linker.ld"
fi

# NASM boot entry
if [ ! -f "$NOVOS_SRC/boot/nov_boot_entry.asm" ]; then
    mkdir -p "$NOVOS_SRC/boot"
    cat > "$NOVOS_SRC/boot/nov_boot_entry.asm" << 'ASMEOF'
; NovOS Boot Entry - Multiboot2 header + x86_64 protected mode stub
bits 32
section .multiboot2
align 8
mb2_start:
    dd 0xE85250D6
    dd 0
    dd mb2_end - mb2_start
    dd -(0xE85250D6 + 0 + (mb2_end - mb2_start))
    dw 0, 0
    dd 8
mb2_end:
section .text
global _start
_start:
    cli
    mov esp, stack_top
.hang: hlt
       jmp .hang
section .bss
align 16
stack_bottom: resb 16384
stack_top:
ASMEOF
    echo "  [stub] boot/nov_boot_entry.asm"
fi

echo ""
echo "=== All stubs generated ==="
