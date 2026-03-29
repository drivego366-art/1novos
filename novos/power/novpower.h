/**
 * NovPower - AI Predictive Thermal Management + Device Sync
 * NovOS Power v0.1 - Phase 5
 *
 * Subsystems:
 *   - LSTM-based thermal prediction (fans spin up BEFORE heat spike)
 *   - Adaptive Refresh Rate (VRR 24Hz idle → 144Hz on input, <5ms)
 *   - CRDT multi-device clipboard/state sync (P2P WebRTC, no cloud)
 *   - Custom Bluetooth stack (nov-blue, <800ms reconnect)
 *   - Multi-Device KVM (mouse/keyboard across NovOS devices, <10ms)
 */

#ifndef NOVPOWER_H
#define NOVPOWER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────
   Battery Profiles
   ───────────────────────────────────────────────────── */
typedef enum {
    PROFILE_ECO         = 0,  /* Conservative; max battery life          */
    PROFILE_BALANCED    = 1,  /* Default; balanced performance            */
    PROFILE_PERFORMANCE = 2,  /* Full speed; plugged in only             */
} nov_power_profile;

/* ─────────────────────────────────────────────────────
   Thermal Sensor Reading
   ───────────────────────────────────────────────────── */
typedef struct {
    float    cpu_temp_c;
    float    gpu_temp_c;
    float    battery_temp_c;
    float    ambient_temp_c;
    uint32_t fan_rpm[4];       /* Up to 4 fans (laptop = typically 2)   */
    uint64_t timestamp_ns;
} nov_thermal_reading;

/* ─────────────────────────────────────────────────────
   LSTM Thermal Prediction State
   Embedded inside the kernel ACPI driver interface.
   ───────────────────────────────────────────────────── */
#define THERMAL_WINDOW_SECS 3
#define THERMAL_HISTORY_LEN 90  /* 90 x 33ms samples = 3-second window   */

typedef struct {
    float    cpu_load_history[THERMAL_HISTORY_LEN]; /* Rolling CPU load % */
    float    temp_history[THERMAL_HISTORY_LEN];     /* Rolling CPU temp   */
    uint32_t history_idx;                           /* Ring buffer index  */

    /* Prediction output */
    float     predicted_temp_c;     /* Expected temp 4s from now         */
    bool      spike_imminent;       /* True if >90°C predicted           */
    uint32_t  target_fan_rpm;       /* Pre-calculated fan speed target   */
    float     prediction_confidence;/* 0.0 → 1.0                        */
} nov_thermal_predictor;

/* ─────────────────────────────────────────────────────
   Variable Refresh Rate Controller
   ───────────────────────────────────────────────────── */
typedef struct {
    uint32_t current_hz;          /* Active display refresh rate         */
    uint32_t max_hz;              /* Display capability max              */
    uint32_t idle_hz;             /* Rate when fully idle (24 default)   */
    uint64_t last_activity_ns;    /* Timestamp of last UI activity       */
    uint64_t idle_threshold_ns;   /* 500ms default before dropping HZ   */
    bool     vrr_supported;       /* VRR/FreeSync/G-Sync available?      */
} nov_vrr_controller;

/* ─────────────────────────────────────────────────────
   CRDT Clipboard Entry (for P2P device sync)
   ───────────────────────────────────────────────────── */
#define CRDT_MAX_NODES 16

typedef struct {
    char     object_id[37];        /* UUID string                        */
    uint8_t  payload_encrypted[4096]; /* AES-256-GCM encrypted payload   */
    uint32_t payload_len;
    uint64_t vector_clock[CRDT_MAX_NODES]; /* Per-node logical clocks    */
    uint32_t node_count;
    uint64_t logical_timestamp;
    bool     is_tombstone;         /* Deleted item marker               */
    bool     is_secure;            /* NOV_SECURE_CLIP: never synced      */
} nov_crdt_clipboard;

/* ─────────────────────────────────────────────────────
   Bluetooth Device Record (nov-blue custom stack)
   ───────────────────────────────────────────────────── */
typedef struct {
    uint8_t  mac_addr[6];
    char     device_name[64];
    uint8_t  link_key[16];         /* Stored cryptographic link key      */
    uint16_t hop_frequencies[79];  /* Pre-computed hopping sequence      */
    uint32_t device_class;
    bool     trusted;
    bool     connected;
    uint64_t last_seen_ns;
} nov_bt_device;

/* ─────────────────────────────────────────────────────
   KVM Session (Multi-Device Mouse/Keyboard sharing)
   ───────────────────────────────────────────────────── */
typedef struct {
    char     remote_device_id[64]; /* mDNS hostname of remote NovOS PC  */
    char     remote_ip[46];        /* IPv4 or IPv6 address               */
    uint16_t remote_port;
    int      udp_socket_fd;
    bool     active;
    float    avg_latency_ms;
} nov_kvm_session;

/* ─────────────────────────────────────────────────────
   NovPower Global State
   ───────────────────────────────────────────────────── */
typedef struct {
    nov_power_profile    profile;
    nov_thermal_predictor thermal;
    nov_vrr_controller   vrr;
    float                battery_level;     /* 0.0 → 1.0            */
    bool                 plugged_in;
    bool                 battery_mode;
} nov_power_state;

/* ─────────────────────────────────────────────────────
   NovPower API
   ───────────────────────────────────────────────────── */

/**
 * novpower_init - Initialize power management subsystem.
 * Discovers battery, thermal sensors, fan controllers via ACPI.
 */
int novpower_init(nov_power_state *state);

/**
 * novpower_set_profile - Switch battery profile. Updates LSTM thresholds.
 */
int novpower_set_profile(nov_power_state *state, nov_power_profile profile);

/**
 * novpower_thermal_tick - Called every 33ms from ACPI timer ISR.
 * Reads sensors, updates LSTM rolling window, predicts next temp.
 * If spike_imminent: instructs EC to pre-spin fans via I2C/SMBus.
 */
void novpower_thermal_tick(nov_power_state *state, const nov_thermal_reading *reading);

/**
 * novpower_fan_target - Return the LSTM-predicted optimal fan RPM.
 * Returns 0 if no prediction is available yet (first 3 seconds of boot).
 */
uint32_t novpower_fan_target(const nov_power_state *state, uint32_t fan_index);

/**
 * novpower_vrr_on_input - Notify VRR controller of user input event.
 * Call this from nov-input on any mouse/keyboard/touch event.
 * Immediately bumps refresh rate back to max_hz.
 */
void novpower_vrr_on_input(nov_vrr_controller *vrr);

/**
 * novpower_vrr_tick - Called each compositor frame.
 * Checks if idle threshold elapsed; drops Hz via VRR command to display.
 */
void novpower_vrr_tick(nov_vrr_controller *vrr, uint64_t now_ns);

/* CRDT Sync API */
int  novpower_crdt_push(nov_crdt_clipboard *entry);
int  novpower_crdt_merge(nov_crdt_clipboard *local, const nov_crdt_clipboard *remote);
void novpower_crdt_sync_tick(void);  /* Called by nov-sync-daemon; mDNS + WebRTC */

/* Bluetooth (nov-blue) API */
int  novblue_init(void);
int  novblue_connect(const nov_bt_device *device);     /* Directed reconnect <800ms */
int  novblue_disconnect(const uint8_t mac[6]);
void novblue_scan_trusted(void);                       /* Active page all known MACs */

/* KVM API */
nov_kvm_session *novkvm_start(const char *remote_device_id);
void             novkvm_stop(nov_kvm_session *session);
int              novkvm_send_hid(nov_kvm_session *session,
                                  int8_t dx, int8_t dy,
                                  uint8_t buttons, uint8_t key);
void             novkvm_tick(nov_kvm_session *session); /* FEC packet retransmit */

#endif /* NOVPOWER_H */
