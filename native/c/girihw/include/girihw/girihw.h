#ifndef GIRIHW_GIRIHW_H
#define GIRIHW_GIRIHW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define GIRI_HW_API __attribute__((visibility("default")))
#else
#  define GIRI_HW_API
#endif

typedef enum giri_hw_status {
    GIRI_HW_OK = 0,
    GIRI_HW_ERR_INVALID_ARG = -1,
    GIRI_HW_ERR_IO = -2,
    GIRI_HW_ERR_UNAVAILABLE = -3
} giri_hw_status_t;

typedef enum giri_hw_gfx_profile {
    GIRI_GFX_MODERN = 0,
    GIRI_GFX_INTEL_LEGACY = 1,
    GIRI_GFX_VIRTUALBOX = 2,
    GIRI_GFX_SOFTWARE_RENDERING = 3,
    GIRI_GFX_RECOVERY = 4
} giri_hw_gfx_profile_t;

/*
 * Phase 2 3-tier Glass fallback contract:
 *  - FULL:           Blur (Picom GLX Dual-Kawase strength=4) + smooth subtle motion
 *  - RESTRAINED:     Safe legacy GPU / low-RAM mode (strength=2 or non-blurred option, reduced motion)
 *  - SOLID_FALLBACK: No backdrop blur, high-contrast Level 4 surfaces, zero animations
 */
typedef enum giri_hw_glass_tier {
    GIRI_GLASS_TIER_FULL = 0,
    GIRI_GLASS_TIER_RESTRAINED = 1,
    GIRI_GLASS_TIER_SOLID_FALLBACK = 2
} giri_hw_glass_tier_t;

typedef struct giri_hw_probe_options {
    /* Root prefix for procfs/sysfs inspection; NULL means "/". */
    const char *sysroot;
    /* Set true in tests to avoid dlopen("libvulkan.so.1") against host GPU drivers. */
    bool skip_vulkan_runtime_probe;
} giri_hw_probe_options_t;

typedef struct giri_hw_cpu {
    bool available;
    char model[128];
    char architecture[32];
    uint32_t cores_logical;
    uint32_t cores_physical;
    bool sse4_2_supported;
    bool avx_supported;
} giri_hw_cpu_t;

typedef struct giri_hw_ram {
    bool available;
    uint64_t total_kib;
    uint64_t available_kib;
    double total_gib;
    double available_gib;
} giri_hw_ram_t;

typedef struct giri_hw_gpu {
    bool pci_found;
    uint16_t vendor_id;
    uint16_t device_id;
    char pci_slot[32];
    char vendor_name[64];
    char model[256];
    char driver[64];
    char framebuffer_type[128];
    char opengl_hint[96];
    bool is_intel_legacy;
    bool is_intel_hd_2000;
    bool is_virtualbox;
    bool is_nomodeset;
    bool drm_kms_active;
    uint32_t drm_card_count;
    bool vulkan_hardware_supported;
    bool vulkan_software_only;
    char vulkan_device_name[128];
    char vulkan_details[192];
} giri_hw_gpu_t;

typedef struct giri_hw_storage {
    bool available;
    bool is_rotational;
    bool rotational_known;
    char primary_block_device[64];
    uint64_t root_total_bytes;
    uint64_t root_free_bytes;
} giri_hw_storage_t;

typedef struct giri_hw_system_profile {
    char os_system[32];
    char os_release[64];
    char os_machine[32];
    giri_hw_cpu_t cpu;
    giri_hw_ram_t ram;
    giri_hw_gpu_t gpu;
    giri_hw_storage_t storage;
    giri_hw_gfx_profile_t graphics_profile;
    char profile_code[32];
    char profile_name[64];
    char compositor_hint[32];
    char xorg_driver_hint[32];
    char wine_backend_hint[16];
    bool hardware_acceleration;
    giri_hw_glass_tier_t glass_tier;
    char glass_tier_reason[256];
    bool prefers_classic_tier;
} giri_hw_system_profile_t;

/*
 * Probe Linux hardware capabilities and evaluate graphics/Glass profiles.
 * opts may be NULL for default "/" sysroot probing.
 */
GIRI_HW_API giri_hw_status_t giri_hw_detect(
    const giri_hw_probe_options_t *opts,
    giri_hw_system_profile_t *out_profile
);

GIRI_HW_API const char *giri_hw_gfx_profile_code(giri_hw_gfx_profile_t profile);
GIRI_HW_API const char *giri_hw_glass_tier_name(giri_hw_glass_tier_t tier);

GIRI_HW_API bool giri_hw_is_sandy_bridge_pci(uint16_t vendor_id, uint16_t device_id);
GIRI_HW_API bool giri_hw_is_virtualbox_pci(uint16_t vendor_id, uint16_t device_id);

/*
 * Serialize detected hardware profile into valid JSON.
 * Returns GIRI_HW_ERR_INVALID_ARG if buf is NULL or too small.
 */
GIRI_HW_API giri_hw_status_t giri_hw_format_json(
    const giri_hw_system_profile_t *profile,
    char *buf,
    size_t buf_len
);

#ifdef __cplusplus
}
#endif

#endif /* GIRIHW_GIRIHW_H */
