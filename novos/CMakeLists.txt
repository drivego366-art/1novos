##############################################################################
# NovOS Master Build System
# Top-level CMakeLists.txt
#
# Prerequisites (install via WSL2 Ubuntu or Linux):
#   sudo apt install build-essential clang lld cmake ninja-build nasm
#   sudo apt install grub-pc-bin grub-efi-amd64-bin xorriso
#   sudo apt install libvulkan-dev glslang-tools spirv-tools
#   sudo apt install python3 python3-pip
#   pip3 install onnxruntime scikit-learn numpy
#
# Build instructions:
#   mkdir -p build && cd build
#   cmake .. -G Ninja -DCMAKE_BUILD_TYPE=Debug
#   ninja
#   ninja iso     <- builds NovOS.iso (bootable in VirtualBox)
##############################################################################

cmake_minimum_required(VERSION 3.22)

project(NovOS
    VERSION 0.1.0
    DESCRIPTION "NovOS - Microkernel OS with Liquid Glass UI"
    LANGUAGES C CXX ASM_NASM
)

set(CMAKE_C_STANDARD    17)
set(CMAKE_CXX_STANDARD  20)
set(CMAKE_C_STANDARD_REQUIRED   ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── Toolchain (cross-compile to bare metal x86_64) ──────────────────────────
if(NOT DEFINED NOV_TARGET_ARCH)
    set(NOV_TARGET_ARCH "x86_64")
endif()

# Use clang for everything (better freestanding support + Rust interop)
set(CMAKE_C_COMPILER   clang)
set(CMAKE_CXX_COMPILER clang++)

# Bare-metal freestanding flags
set(NOV_ARCH_FLAGS
    -target ${NOV_TARGET_ARCH}-elf
    -ffreestanding
    -fno-stack-protector
    -fno-builtin
    -mno-red-zone               # x86_64: no red zone (kernel interrupt safety)
    -mno-mmx -mno-sse -mno-sse2 # Disable SSE in kernel (save/restore overhead)
)

set(NOV_WARN_FLAGS
    -Wall -Wextra -Wpedantic
    -Wno-unused-parameter
)

set(NOV_OPTIMIZE_FLAGS_DEBUG   -O0 -g)
set(NOV_OPTIMIZE_FLAGS_RELEASE -O3 -DNDEBUG)

# ── Output directories ───────────────────────────────────────────────────────
set(NOV_OUT_DIR        ${CMAKE_BINARY_DIR}/out)
set(NOV_ISO_DIR        ${CMAKE_BINARY_DIR}/iso)
set(NOV_BOOT_DIR       ${NOV_ISO_DIR}/boot)
set(NOV_GRUB_DIR       ${NOV_BOOT_DIR}/grub)

file(MAKE_DIRECTORY ${NOV_OUT_DIR} ${NOV_ISO_DIR} ${NOV_BOOT_DIR} ${NOV_GRUB_DIR})

# ── Bootloader (nov-boot) ────────────────────────────────────────────────────
add_executable(nov_boot
    boot/nov_boot_entry.asm       # NASM: UEFI handoff, GDT, paging setup
    boot/nov_boot.c               # C: kernel loading, snapshot select
    boot/nov_boot_console.c       # C: early framebuffer console + logo
)
target_include_directories(nov_boot PRIVATE boot)
target_compile_options(nov_boot PRIVATE ${NOV_ARCH_FLAGS} ${NOV_WARN_FLAGS})
set_target_properties(nov_boot PROPERTIES
    OUTPUT_NAME "BOOTX64.EFI"
    SUFFIX ""
)

# ── NovCore Microkernel ───────────────────────────────────────────────────────
add_executable(novcore_kernel
    kernel/kernel_main.c
    kernel/novcore/ipc.c
    kernel/novcore/ipc_audit.c
    kernel/novcore/scheduler.c
    kernel/novcore/memory.c
    kernel/novcore/memory_zram.c
    kernel/novcore/memory_dedup.c
)
target_include_directories(novcore_kernel PRIVATE kernel)
target_compile_options(novcore_kernel PRIVATE ${NOV_ARCH_FLAGS} ${NOV_WARN_FLAGS})
set_target_properties(novcore_kernel PROPERTIES
    OUTPUT_NAME "novcore.elf"
    SUFFIX ""
    LINK_FLAGS "-T ${CMAKE_SOURCE_DIR}/kernel/linker.ld -nostdlib"
)

# ── NovFS Filesystem Server (user-mode daemon) ───────────────────────────────
add_executable(nov_vfs
    kernel/novfs/novfs.c
    kernel/novfs/novfs_btree.c
    kernel/novfs/novfs_snapshot.c
    kernel/novfs/novfs_encryption.c
    kernel/novfs/novfs_vector.c
    kernel/novfs/compat_ntfs.c
    kernel/novfs/compat_ext4.c
)
target_include_directories(nov_vfs PRIVATE kernel)
target_compile_options(nov_vfs PRIVATE ${NOV_WARN_FLAGS})

# ── NovShield Security Server (user-mode daemon) ─────────────────────────────
add_executable(nov_shield
    kernel/novshield/novshield.c
    kernel/novshield/novshield_pods.c
    kernel/novshield/novshield_fbe.c
    kernel/novshield/novshield_telemetry.c
    kernel/novshield/novshield_privacy.c
)
target_include_directories(nov_shield PRIVATE kernel)
target_compile_options(nov_shield PRIVATE ${NOV_WARN_FLAGS})

# ── Prism Compositor (Vulkan-native, user-mode RT server) ────────────────────
# Requires Vulkan SDK and glslang
find_package(Vulkan QUIET)

if(Vulkan_FOUND)
    add_executable(prism_compositor
        compositor/prism/prism.c
        compositor/prism/prism_physics.c
        compositor/prism/prism_vulkan.c
        compositor/prism/prism_tint.c
        compositor/prism/prism_vrr.c
        compositor/prism/prism_theme.c
    )
    target_include_directories(prism_compositor PRIVATE compositor/prism)
    target_link_libraries(prism_compositor Vulkan::Vulkan)
    target_compile_options(prism_compositor PRIVATE ${NOV_WARN_FLAGS})

    # Compile GLSL shaders to SPIR-V
    find_program(GLSLANG glslangValidator)
    if(GLSLANG)
        add_custom_command(
            OUTPUT  ${NOV_OUT_DIR}/liquid_glass.spv
            COMMAND ${GLSLANG} -V
                    ${CMAKE_SOURCE_DIR}/compositor/prism/shaders/liquid_glass.comp.glsl
                    -o ${NOV_OUT_DIR}/liquid_glass.spv
            DEPENDS compositor/prism/shaders/liquid_glass.comp.glsl
            COMMENT "Compiling Liquid Glass compute shader to SPIR-V"
        )
        add_custom_target(shaders ALL DEPENDS ${NOV_OUT_DIR}/liquid_glass.spv)
    endif()
else()
    message(WARNING "Vulkan SDK not found; Prism compositor will not be built. "
                    "Install Vulkan SDK for full compositor support.")
endif()

# ── Gaming Subsystem ─────────────────────────────────────────────────────────
add_library(novgame STATIC
    gaming/novgame.c
    gaming/novgame_gpu_queue.c
    gaming/novgame_shader_sync.c
    gaming/novgame_overlay.c
    gaming/novgame_cloud.c
)
target_include_directories(novgame PRIVATE gaming kernel)
target_compile_options(novgame PRIVATE ${NOV_WARN_FLAGS})

# ── NovPower (power + device management) ─────────────────────────────────────
add_executable(nov_power
    power/novpower.c
    power/novpower_thermal.c
    power/novpower_vrr.c
    power/nov_blue.c
    power/nov_kvm.c
    power/nov_crdt.c
)
target_include_directories(nov_power PRIVATE power kernel)
target_compile_options(nov_power PRIVATE ${NOV_WARN_FLAGS})

# ── NovFlow UI Navigation (user-space, C + SQLite FTS5) ──────────────────────
add_executable(nov_flow
    ui/novflow/novflow.c
    ui/novflow/novflow_search.c
    ui/novflow/novflow_clipboard.c
    ui/novflow/novflow_timeline.c
    ui/novflow/novflow_gestures.c
)
target_include_directories(nov_flow PRIVATE ui/novflow kernel)
target_compile_options(nov_flow PRIVATE ${NOV_WARN_FLAGS})

# ── Python Subsystems (AI + Package Manager) ──────────────────────────────────
# These are installed into the initramfs and run as interpreted daemons.
install(PROGRAMS
    ai/nov_mind.py
    packages/nov_pack.py
    DESTINATION /System/bin
)

# ══════════════════════════════════════════════════════
# ISO Generation Target (bootable VirtualBox image)
# ══════════════════════════════════════════════════════
# Run: ninja iso   to produce NovOS.iso

configure_file(
    ${CMAKE_SOURCE_DIR}/tools/grub.cfg.in
    ${NOV_GRUB_DIR}/grub.cfg
    @ONLY
)

add_custom_target(iso
    COMMENT "Building NovOS.iso bootable image..."
    COMMAND ${CMAKE_COMMAND} -E make_directory ${NOV_ISO_DIR}/EFI/BOOT
    # Copy UEFI bootloader
    COMMAND ${CMAKE_COMMAND} -E copy
            $<TARGET_FILE:nov_boot>
            ${NOV_ISO_DIR}/EFI/BOOT/BOOTX64.EFI
    # Copy kernel
    COMMAND ${CMAKE_COMMAND} -E copy
            $<TARGET_FILE:novcore_kernel>
            ${NOV_BOOT_DIR}/novcore.elf
    # Build ISO with GRUB + UEFI
    COMMAND xorriso -as mkisofs
            -iso-level 3
            -full-iso9660-filenames
            -volid "NOVOS_0_1"
            -eltorito-boot boot/grub/i386-pc/eltorito.img
            -no-emul-boot
            -boot-load-size 4
            -boot-info-table
            --efi-boot EFI/BOOT/BOOTX64.EFI
            -efi-boot-part
            --efi-boot-image
            --protective-msdos-label
            -o ${CMAKE_BINARY_DIR}/NovOS.iso
            ${NOV_ISO_DIR}
    DEPENDS nov_boot novcore_kernel
    VERBATIM
)

# ══════════════════════════════════════════════════════
# VirtualBox .vbox Setup Helper
# ══════════════════════════════════════════════════════
add_custom_target(vbox_setup
    COMMENT "Generating VirtualBox VM configuration..."
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/setup_virtualbox.py
                    --iso ${CMAKE_BINARY_DIR}/NovOS.iso
                    --vbox-name "NovOS-0.1"
    DEPENDS iso
)

# ══════════════════════════════════════════════════════
# Quick informational summary after configure
# ══════════════════════════════════════════════════════
message(STATUS "")
message(STATUS "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━")
message(STATUS "  NovOS v${PROJECT_VERSION} Build System Ready")
message(STATUS "  Target architecture : ${NOV_TARGET_ARCH}")
message(STATUS "  Build type          : ${CMAKE_BUILD_TYPE}")
message(STATUS "  Vulkan SDK found    : ${Vulkan_FOUND}")
message(STATUS "")
message(STATUS "  Build commands:")
message(STATUS "    ninja              -> Build all subsystems")
message(STATUS "    ninja iso          -> Build bootable NovOS.iso")
message(STATUS "    ninja vbox_setup   -> Create + register VirtualBox VM")
message(STATUS "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━")
message(STATUS "")
