/**
 * Prism Compositor - Vulkan-Native Liquid Glass UI Compositor
 * NovOS Graphics v0.1 - Phase 3
 *
 * Core interface for the physics-based, 120Hz+, Vulkan-rendered compositor.
 * Manages the 3D scene graph, window layering, physics simulation, and the
 * Liquid Glass real-time refraction shader pipeline.
 */

#ifndef PRISM_COMPOSITOR_H
#define PRISM_COMPOSITOR_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   Compositor Modes
   ───────────────────────────────────────────────────── */
#define PRISM_MODE_NORMAL       0  /* Full Liquid Glass; 120Hz+           */
#define PRISM_MODE_BATTERY      1  /* Static blur; 60Hz; no aberration    */
#define PRISM_MODE_DIRECT_SCAN  2  /* Game: direct scanout, 0 GPU cost    */
#define PRISM_MODE_SLEEP        3  /* 1Hz heartbeat; display idle         */

/* Layer types in the scene graph */
#define LAYER_TYPE_WALLPAPER    0
#define LAYER_TYPE_WINDOW       1
#define LAYER_TYPE_OVERLAY      2  /* HW overlay: HUD, Privacy Indicator  */
#define LAYER_TYPE_CURSOR       3

/* ─────────────────────────────────────────────────────
   Window Physics Body
   ───────────────────────────────────────────────────── */
typedef struct {
    float x, y;            /* Current position in screen space (pixels) */
    float vx, vy;          /* Velocity (pixels/sec)                     */
    float width, height;
    float mass;            /* Default 1.0; Aura theme can override      */
    float spring_stiffness;/* Higher = snappier bounce                  */
    float damping;         /* Friction; prevents infinite oscillation   */
    bool  grabbed;         /* True while user is dragging               */
    float grab_anchor_x;   /* Cursor offset from window top-left at grab*/
    float grab_anchor_y;
} prism_phys_body;

/* ─────────────────────────────────────────────────────
   Liquid Glass Material Parameters
   ───────────────────────────────────────────────────── */
typedef struct {
    float refraction_index;     /* Simulated glass IOR; 1.0=none, 1.5=glass */
    float blur_radius_max;      /* Max Kawase blur radius (pixels)          */
    float chromatic_aberration; /* Strength of RGB split offset             */
    float opacity;              /* 0.0=fully transparent, 1.0=solid         */
    float edge_highlight;       /* Specular edge light intensity            */
    float tint_strength;        /* How strongly ambient color tints glass   */
} prism_glass_material;

/* ─────────────────────────────────────────────────────
   Scene Layer (node in the compositor's scene graph)
   ───────────────────────────────────────────────────── */
typedef struct prism_layer {
    uint32_t           layer_id;
    uint32_t           pod_id;          /* NovPod that owns this window     */
    uint8_t            type;            /* LAYER_TYPE_*                     */
    uint32_t           z_order;         /* Higher = drawn on top            */
    prism_phys_body    physics;
    prism_glass_material glass;
    uint32_t           framebuffer_id;  /* Vulkan image handle ID           */
    bool               visible;
    bool               minimized;       /* If true, physics body is offscreen*/
    char               title[128];

    struct prism_layer *next;           /* Linked list for fast iteration   */
} prism_layer;

/* ─────────────────────────────────────────────────────
   Compositor Global State
   ───────────────────────────────────────────────────── */
typedef struct {
    uint8_t       mode;                  /* PRISM_MODE_*                   */
    uint32_t      target_hz;             /* 60, 120, 144, 240              */
    uint32_t      current_hz;            /* VRR actual rate (24..240)      */
    prism_layer  *layer_list_head;
    uint32_t      layer_count;
    float         mouse_x, mouse_y;
    float         ambient_r, ambient_g, ambient_b; /* Dominant wallpaper tint */
    bool          dark_mode;
    float         dark_mode_blend;       /* 0.0=light .. 1.0=dark; animated  */

    /* Vulkan handles (opaque pointers) */
    void         *vk_instance;
    void         *vk_device;
    void         *vk_swapchain;
    void         *vk_command_pool;

    /* Performance */
    double        last_frame_ms;
    uint64_t      total_frames_rendered;
    uint64_t      frames_reprojected;    /* Asynchronous reprojection count  */
} prism_compositor;

/* ─────────────────────────────────────────────────────
   Prism Compositor API
   ───────────────────────────────────────────────────── */

/**
 * prism_init - Initialize Vulkan, discover display adapters, create swapchain.
 * @comp:     Pre-allocated compositor state to fill.
 * @target_hz: Requested refresh rate (will use VRR if supported).
 */
int prism_init(prism_compositor *comp, uint32_t target_hz);

/**
 * prism_shutdown - Destroy all Vulkan resources. Safe to call at sleep.
 */
void prism_shutdown(prism_compositor *comp);

/**
 * prism_layer_create - Add a new window/layer to the scene graph.
 * @pod_id: NovPod owning this window.
 * Returns a layer handle, or NULL on failure.
 */
prism_layer *prism_layer_create(prism_compositor *comp,
                                uint32_t          pod_id,
                                uint8_t           type,
                                float             x, float y,
                                float             width, float height);

/**
 * prism_layer_destroy - Remove from scene graph and free Vulkan resources.
 */
void prism_layer_destroy(prism_compositor *comp, prism_layer *layer);

/**
 * prism_frame_tick - Called once per vsync. Steps physics + renders one frame.
 * Must run on a Real-Time priority P-core thread.
 * @dt_sec: Delta time since last tick (seconds).
 */
void prism_frame_tick(prism_compositor *comp, double dt_sec);

/**
 * prism_physics_step - Update all window physics bodies.
 * Called internally by prism_frame_tick at 120Hz.
 */
void prism_physics_step(prism_compositor *comp, double dt_sec);

/**
 * prism_compute_ambient_tint - GPU compute pass: K-Means dominant color sample.
 * Updates comp->ambient_r/g/b. Runs at 60Hz.
 */
void prism_compute_ambient_tint(prism_compositor *comp);

/**
 * prism_enable_direct_scanout - Switch to Game Mode direct scanout.
 * Compositor pauses glass rendering; game framebuffer goes straight to display.
 */
void prism_enable_direct_scanout(prism_compositor *comp, uint32_t game_fb_id);

/**
 * prism_disable_direct_scanout - Return to normal glass compositing.
 */
void prism_disable_direct_scanout(prism_compositor *comp);

/**
 * prism_set_mode - Transition to a new rendering mode (adaptive quality).
 * Smoothly interpolates material params over 500ms.
 */
void prism_set_mode(prism_compositor *comp, uint8_t mode);

/**
 * prism_apply_theme - Hot-load Aura theme physics + material params. No reboot.
 * @glass:   New glass material params.
 * @mass:    New window mass.
 * @spring:  New spring stiffness.
 * @damping: New damping factor.
 */
void prism_apply_theme(prism_compositor *comp,
                       const prism_glass_material *glass,
                       float mass, float spring, float damping);

/**
 * prism_grab_window - Begin physics-based window drag. Cursor stays glued.
 */
void prism_grab_window(prism_compositor *comp, prism_layer *layer,
                       float cursor_x, float cursor_y);

/**
 * prism_release_window - Give window momentum from cursor velocity.
 */
void prism_release_window(prism_compositor *comp, prism_layer *layer,
                           float vx, float vy);

/**
 * prism_vrr_update - Called when the user stops interacting.
 * After 500ms idle, drops display to 24Hz via VRR. Instant restore on input.
 */
void prism_vrr_update(prism_compositor *comp, bool has_ui_activity);

#endif /* PRISM_COMPOSITOR_H */
