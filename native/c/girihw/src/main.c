#include "girihw/girihw.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [--json] [--tier] [--graphics-profile] [--sysroot=PATH] [--no-vulkan]\n",
            prog);
}

int main(int argc, char **argv) {
    bool json_mode = false;
    bool tier_only = false;
    bool gfx_only = false;
    giri_hw_probe_options_t opts;
    giri_hw_system_profile_t profile;
    giri_hw_status_t rc;
    int i;

    memset(&opts, 0, sizeof(opts));

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--json") == 0) {
            json_mode = true;
        } else if (strcmp(argv[i], "--tier") == 0) {
            tier_only = true;
        } else if (strcmp(argv[i], "--graphics-profile") == 0) {
            gfx_only = true;
        } else if (strcmp(argv[i], "--no-vulkan") == 0) {
            opts.skip_vulkan_runtime_probe = true;
        } else if (strncmp(argv[i], "--sysroot=", 10) == 0) {
            opts.sysroot = argv[i] + 10;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    rc = giri_hw_detect(&opts, &profile);
    if (rc != GIRI_HW_OK) {
        fprintf(stderr, "giri_hw_detect failed with code %d\n", (int)rc);
        return 1;
    }

    if (tier_only) {
        printf("%s\n", giri_hw_glass_tier_name(profile.glass_tier));
        return 0;
    }
    if (gfx_only) {
        printf("%s\n", profile.profile_code);
        return 0;
    }
    if (json_mode) {
        char json_buf[4096];
        if (giri_hw_format_json(&profile, json_buf, sizeof(json_buf)) != GIRI_HW_OK) {
            fprintf(stderr, "JSON serialization buffer overflow\n");
            return 1;
        }
        fputs(json_buf, stdout);
        return 0;
    }

    printf("====================================================================\n");
    printf("   GIRI OS NATIVE HARDWARE PROFILER (C17 libgirihw)\n");
    printf("====================================================================\n");
    printf(" OS Kernel:         %s %s (%s)\n", profile.os_system, profile.os_release, profile.os_machine);
    printf(" CPU Model:         %s (%" PRIu32 " logical / %" PRIu32 " physical)\n",
           profile.cpu.model, profile.cpu.cores_logical, profile.cpu.cores_physical);
    printf(" Memory (RAM):      %.2f GiB total (%.2f GiB available)\n",
           profile.ram.total_gib, profile.ram.available_gib);
    printf(" GPU Device:        %s\n", profile.gpu.model);
    printf(" GPU Driver/DRM:    %s (DRM cards=%" PRIu32 ", KMS=%s)\n",
           profile.gpu.driver, profile.gpu.drm_card_count, profile.gpu.drm_kms_active ? "yes" : "no");
    printf(" Vulkan HW/SW:      hw=%s sw_only=%s (%s)\n",
           profile.gpu.vulkan_hardware_supported ? "yes" : "no",
           profile.gpu.vulkan_software_only ? "yes" : "no",
           profile.gpu.vulkan_details);
    printf(" Graphics Profile:  %s [%s] (compositor=%s)\n",
           profile.profile_name, profile.profile_code, profile.compositor_hint);
    printf(" Glass Policy Tier: %s — %s\n",
           giri_hw_glass_tier_name(profile.glass_tier), profile.glass_tier_reason);
    printf("====================================================================\n");

    return 0;
}
