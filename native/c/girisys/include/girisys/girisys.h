#ifndef GIRISYS_GIRISYS_H
#define GIRISYS_GIRISYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define GIRI_SYS_API __attribute__((visibility("default")))
#else
#  define GIRI_SYS_API
#endif

typedef enum giri_sys_status {
    GIRI_SYS_OK = 0,
    GIRI_SYS_ERR_INVALID_ARG = -1,
    GIRI_SYS_ERR_UNAVAILABLE = -2,
    GIRI_SYS_ERR_PERMISSION = -3,
    GIRI_SYS_ERR_IO = -4,
    GIRI_SYS_ERR_TIMEOUT = -5
} giri_sys_status_t;

typedef struct giri_sys_options {
    /* Root prefix for procfs/sysfs inspection; NULL means "/". */
    const char *sysroot;
} giri_sys_options_t;

typedef struct giri_sys_cpu_sample {
    bool initialized;
    uint64_t prev_idle;
    uint64_t prev_total;
} giri_sys_cpu_sample_t;

typedef struct giri_sys_resources {
    bool cpu_available;
    double cpu_pct;
    bool ram_available;
    double ram_pct;
    uint64_t ram_used_mib;
    uint64_t ram_total_mib;
    uint64_t ram_available_mib;
} giri_sys_resources_t;

typedef struct giri_sys_battery {
    bool available;
    bool present;
    uint32_t percent;
    bool charging;
    bool ac_power;
    char status[32];
    char supply_name[64];
} giri_sys_battery_t;

typedef struct giri_sys_backlight {
    bool available;
    uint32_t percent;
    uint64_t raw_value;
    uint64_t raw_max;
    char controller[64];
} giri_sys_backlight_t;

typedef enum giri_sys_net_type {
    GIRI_NET_NONE = 0,
    GIRI_NET_ETHERNET = 1,
    GIRI_NET_WIFI = 2,
    GIRI_NET_OTHER = 3
} giri_sys_net_type_t;

typedef struct giri_sys_network {
    bool available;
    bool connected;
    bool connecting;
    giri_sys_net_type_t type;
    char ssid[128];
    char ip_addr[64];
    int32_t signal_pct; /* -1 when unavailable */
} giri_sys_network_t;

typedef struct giri_sys_bluetooth {
    bool available;
    bool powered;
    uint32_t connected_count;
    char connected_names[8][64];
} giri_sys_bluetooth_t;

typedef struct giri_sys_power_caps {
    bool available;
    bool can_poweroff;
    bool can_reboot;
    bool can_suspend;
    bool can_hibernate;
} giri_sys_power_caps_t;

typedef struct giri_sys_audio {
    bool available;
    uint32_t volume_pct;
    bool muted;
    char sink_name[128];
} giri_sys_audio_t;

typedef struct giri_sys_mic {
    bool available;
    uint32_t volume_pct;
    bool muted;
    char source_name[128];
} giri_sys_mic_t;

typedef struct giri_sys_webcam {
    bool available;
    uint32_t device_count;
    char primary_name[128];
    char primary_node[32];
} giri_sys_webcam_t;

typedef struct giri_sys_recording {
    bool active;
    uint32_t pid;
    char app_name[64];
    char started_at[64];
} giri_sys_recording_t;

typedef struct giri_sys_display_state {
    bool x11_available;
    bool compositor_active;
    uint32_t current_desktop;
    uint32_t desktop_count;
    uint32_t output_count;
    uint32_t primary_width;
    uint32_t primary_height;
    char primary_output[64];
    char active_window_title[256];
} giri_sys_display_state_t;

/* Query live CPU delta (needs two samples or caller-owned state) and RAM from /proc. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_resources(
    const giri_sys_options_t *opts,
    giri_sys_cpu_sample_t *cpu_state,
    giri_sys_resources_t *out
);

/* Query battery status from /sys/class/power_supply/BAT*. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_battery(
    const giri_sys_options_t *opts,
    giri_sys_battery_t *out
);

/* Query panel backlight under /sys/class/backlight. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_backlight(
    const giri_sys_options_t *opts,
    giri_sys_backlight_t *out
);

/* Query NetworkManager state via sd-bus + getifaddrs(). Never fabricates connectivity. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_network(giri_sys_network_t *out);

/* Query BlueZ adapters and connected devices via sd-bus ObjectManager. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_bluetooth(giri_sys_bluetooth_t *out);

/* Query systemd-logind power capabilities via sd-bus (CanPowerOff/CanReboot/CanSuspend). */
GIRI_SYS_API giri_sys_status_t giri_sys_query_power_caps(giri_sys_power_caps_t *out);

/* Query default audio sink volume & mute state via libpulse/PipeWire. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_audio(giri_sys_audio_t *out);
GIRI_SYS_API giri_sys_status_t giri_sys_set_audio_volume(uint32_t level_pct);
GIRI_SYS_API giri_sys_status_t giri_sys_set_audio_mute(bool muted);

/* Query/toggle default microphone source via libpulse/PipeWire. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_mic(giri_sys_mic_t *out);
GIRI_SYS_API giri_sys_status_t giri_sys_set_mic_mute(bool muted);

/* Read-only V4L2 webcam enumeration via /sys/class/video4linux/video* (never opens /dev/video*). */
GIRI_SYS_API giri_sys_status_t giri_sys_query_webcam(
    const giri_sys_options_t *opts,
    giri_sys_webcam_t *out
);

/* Query explicit user-initiated recording state file ($XDG_RUNTIME_DIR/giri-recording.state). */
GIRI_SYS_API giri_sys_status_t giri_sys_query_recording_state(
    const char *state_file_override,
    giri_sys_recording_t *out
);

/* Query X11 EWMH compositor/workspace/active-window state and XRandR primary output. */
GIRI_SYS_API giri_sys_status_t giri_sys_query_display_state(giri_sys_display_state_t *out);
GIRI_SYS_API giri_sys_status_t giri_sys_switch_workspace(uint32_t index);
GIRI_SYS_API giri_sys_status_t giri_sys_set_xrandr_brightness(double factor_0_to_1);

/* EWMH / ICCCM window lifecycle tracking & control (native Dock backend). */
typedef enum giri_sys_window_state {
    GIRI_WIN_CLOSED = 0,
    GIRI_WIN_RUNNING = 1,
    GIRI_WIN_ACTIVE = 2,
    GIRI_WIN_MINIMIZED = 3
} giri_sys_window_state_t;

typedef struct giri_sys_window_info {
    uint64_t wid;
    uint32_t pid;
    uint32_t desktop;
    bool active;
    bool minimized;
    char title[256];
    char wm_class[128];
    char wm_instance[128];
} giri_sys_window_info_t;

GIRI_SYS_API giri_sys_window_state_t giri_sys_classify_app_state(
    const giri_sys_window_info_t *windows,
    size_t count
);

GIRI_SYS_API giri_sys_status_t giri_sys_list_windows(
    giri_sys_window_info_t *out_windows,
    size_t max_windows,
    size_t *out_count,
    uint64_t *out_active_wid
);

GIRI_SYS_API giri_sys_status_t giri_sys_activate_window(uint64_t wid);
GIRI_SYS_API giri_sys_status_t giri_sys_minimize_window(uint64_t wid);
GIRI_SYS_API giri_sys_status_t giri_sys_close_window(uint64_t wid);

#ifdef __cplusplus
}
#endif

#endif /* GIRISYS_GIRISYS_H */
