#include "girihw/girihw.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

#ifdef GIRI_HAVE_VULKAN_H
#  ifndef VK_NO_PROTOTYPES
#    define VK_NO_PROTOTYPES
#  endif
#  include <vulkan/vulkan.h>
#endif

static void safe_copy(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, dst_sz, "%s", src);
}

static void trim_whitespace(char *s) {
    size_t len;
    char *start;
    if (!s) {
        return;
    }
    start = s;
    while (*start && isspace((unsigned char)*start)) {
        ++start;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[len - 1] = '\0';
        --len;
    }
}

static bool join_three_paths(const char *dir, const char *sub, const char *leaf, char *out, size_t out_sz) {
    size_t dlen;
    size_t slen;
    size_t llen;
    size_t total;
    if (!dir || !sub || !leaf || !out || out_sz == 0) {
        return false;
    }
    dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') {
        --dlen;
    }
    slen = strlen(sub);
    llen = strlen(leaf);
    total = dlen + 1U + slen + 1U + llen + 1U;
    if (total > out_sz) {
        return false;
    }
    memcpy(out, dir, dlen);
    out[dlen] = '/';
    memcpy(out + dlen + 1U, sub, slen);
    out[dlen + 1U + slen] = '/';
    memcpy(out + dlen + 1U + slen + 1U, leaf, llen);
    out[total - 1U] = '\0';
    return true;
}

static bool join_three_paths2(const char *dir, const char *sub, const char *mid, const char *leaf, char *out, size_t out_sz) {
    size_t dlen;
    size_t slen;
    size_t mlen;
    size_t llen;
    size_t pos = 0;
    if (!dir || !sub || !mid || !leaf || !out || out_sz == 0) {
        return false;
    }
    dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') {
        --dlen;
    }
    slen = strlen(sub);
    mlen = strlen(mid);
    llen = strlen(leaf);
    if (dlen + 1U + slen + 1U + mlen + 1U + llen + 1U > out_sz) {
        return false;
    }
    memcpy(out + pos, dir, dlen); pos += dlen; out[pos++] = '/';
    memcpy(out + pos, sub, slen); pos += slen; out[pos++] = '/';
    memcpy(out + pos, mid, mlen); pos += mlen; out[pos++] = '/';
    memcpy(out + pos, leaf, llen); pos += llen;
    out[pos] = '\0';
    return true;
}

static bool join_sysroot_path(const char *sysroot, const char *rel_path, char *out, size_t out_sz) {
    size_t root_len;
    int written;
    if (!rel_path || !out || out_sz == 0) {
        return false;
    }
    if (!sysroot || sysroot[0] == '\0' || strcmp(sysroot, "/") == 0) {
        written = snprintf(out, out_sz, "%s", rel_path);
        return written > 0 && (size_t)written < out_sz;
    }
    root_len = strlen(sysroot);
    while (root_len > 1 && sysroot[root_len - 1] == '/') {
        --root_len;
    }
    if (rel_path[0] == '/') {
        written = snprintf(out, out_sz, "%.*s%s", (int)root_len, sysroot, rel_path);
    } else {
        written = snprintf(out, out_sz, "%.*s/%s", (int)root_len, sysroot, rel_path);
    }
    return written > 0 && (size_t)written < out_sz;
}

static bool read_small_text_file(const char *path, char *buf, size_t buf_sz) {
    FILE *fp;
    size_t nread;
    if (!path || !buf || buf_sz == 0) {
        return false;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return false;
    }
    nread = fread(buf, 1, buf_sz - 1, fp);
    fclose(fp);
    buf[nread] = '\0';
    trim_whitespace(buf);
    return true;
}

static bool contains_word_token(const char *text, const char *token) {
    size_t tok_len;
    const char *p;
    if (!text || !token || token[0] == '\0') {
        return false;
    }
    tok_len = strlen(token);
    p = text;
    while ((p = strstr(p, token)) != NULL) {
        bool left_ok = (p == text) || isspace((unsigned char)p[-1]) || p[-1] == ':';
        bool right_ok = (p[tok_len] == '\0') || isspace((unsigned char)p[tok_len]);
        if (left_ok && right_ok) {
            return true;
        }
        p += tok_len;
    }
    return false;
}

static bool contains_substr_ci(const char *haystack, const char *needle) {
    size_t nlen;
    size_t i;
    if (!haystack || !needle || needle[0] == '\0') {
        return false;
    }
    nlen = strlen(needle);
    for (i = 0; haystack[i] != '\0'; ++i) {
        size_t j = 0;
        while (j < nlen && haystack[i + j] != '\0' &&
               tolower((unsigned char)haystack[i + j]) == tolower((unsigned char)needle[j])) {
            ++j;
        }
        if (j == nlen) {
            return true;
        }
    }
    return false;
}

static bool parse_hex_u32(const char *str, uint32_t *out) {
    char *endptr = NULL;
    unsigned long val;
    if (!str || str[0] == '\0' || !out) {
        return false;
    }
    errno = 0;
    val = strtoul(str, &endptr, 16);
    if (errno != 0 || endptr == str || val > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)val;
    return true;
}

static void detect_os(giri_hw_system_profile_t *prof) {
    struct utsname uts;
    if (uname(&uts) == 0) {
        safe_copy(prof->os_system, sizeof(prof->os_system), uts.sysname);
        safe_copy(prof->os_release, sizeof(prof->os_release), uts.release);
        safe_copy(prof->os_machine, sizeof(prof->os_machine), uts.machine);
    } else {
        safe_copy(prof->os_system, sizeof(prof->os_system), "Linux");
        safe_copy(prof->os_release, sizeof(prof->os_release), "Unknown");
        safe_copy(prof->os_machine, sizeof(prof->os_machine), "x86_64");
    }
}

static void detect_cpu(const char *sysroot, const char *machine, giri_hw_cpu_t *cpu) {
    char path[PATH_MAX];
    FILE *fp;
    char line[1024];
    long online_cpus = sysconf(_SC_NPROCESSORS_ONLN);
    uint32_t proc_count = 0;

    safe_copy(cpu->model, sizeof(cpu->model), "Unknown CPU");
    safe_copy(cpu->architecture, sizeof(cpu->architecture), machine);
    cpu->cores_logical = (online_cpus > 0) ? (uint32_t)online_cpus : 1U;
    cpu->cores_physical = cpu->cores_logical;

    if (!join_sysroot_path(sysroot, "/proc/cpuinfo", path, sizeof(path))) {
        return;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return;
    }

    cpu->available = true;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strncmp(line, "processor", 9) == 0 && strchr(line, ':') != NULL) {
            ++proc_count;
        } else if (strncmp(line, "model name", 10) == 0) {
            char *colon = strchr(line, ':');
            if (colon && strcmp(cpu->model, "Unknown CPU") == 0) {
                ++colon;
                trim_whitespace(colon);
                if (colon[0] != '\0') {
                    safe_copy(cpu->model, sizeof(cpu->model), colon);
                }
            }
        } else if (strncmp(line, "cpu cores", 9) == 0) {
            char *colon = strchr(line, ':');
            if (colon) {
                unsigned long parsed = strtoul(colon + 1, NULL, 10);
                if (parsed > 0 && parsed <= 1024) {
                    cpu->cores_physical = (uint32_t)parsed;
                }
            }
        } else if (strncmp(line, "flags", 5) == 0) {
            char *colon = strchr(line, ':');
            if (colon) {
                if (contains_word_token(colon + 1, "avx")) {
                    cpu->avx_supported = true;
                }
                if (contains_word_token(colon + 1, "sse4_2")) {
                    cpu->sse4_2_supported = true;
                }
            }
        }
    }
    fclose(fp);

    /* If probing an isolated sysroot with synthetic /proc/cpuinfo, prefer its processor count. */
    if (sysroot != NULL && proc_count > 0) {
        cpu->cores_logical = proc_count;
    }
}

static void detect_ram(const char *sysroot, giri_hw_ram_t *ram) {
    char path[PATH_MAX];
    FILE *fp;
    char line[256];
    bool has_total = false;
    bool has_avail = false;
    uint64_t mem_free_kib = 0;

    if (!join_sysroot_path(sysroot, "/proc/meminfo", path, sizeof(path))) {
        return;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        unsigned long long val = 0;
        if (sscanf(line, "MemTotal: %llu kB", &val) == 1) {
            ram->total_kib = (uint64_t)val;
            has_total = true;
        } else if (sscanf(line, "MemAvailable: %llu kB", &val) == 1) {
            ram->available_kib = (uint64_t)val;
            has_avail = true;
        } else if (sscanf(line, "MemFree: %llu kB", &val) == 1) {
            mem_free_kib = (uint64_t)val;
        }
    }
    fclose(fp);

    if (has_total) {
        ram->available = true;
        if (!has_avail) {
            ram->available_kib = mem_free_kib;
        }
        ram->total_gib = (double)ram->total_kib / (1024.0 * 1024.0);
        ram->available_gib = (double)ram->available_kib / (1024.0 * 1024.0);
    }
}

static void probe_vulkan_runtime(giri_hw_gpu_t *gpu) {
#ifdef GIRI_HAVE_VULKAN_H
    void *lib = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
    void *sym_get_proc = NULL;
    PFN_vkGetInstanceProcAddr p_vkGetInstanceProcAddr = NULL;
    PFN_vkCreateInstance p_vkCreateInstance = NULL;
    PFN_vkDestroyInstance p_vkDestroyInstance = NULL;
    PFN_vkEnumeratePhysicalDevices p_vkEnumeratePhysicalDevices = NULL;
    PFN_vkGetPhysicalDeviceProperties p_vkGetPhysicalDeviceProperties = NULL;
    VkApplicationInfo app_info;
    VkInstanceCreateInfo inst_info;
    VkInstance instance = VK_NULL_HANDLE;
    uint32_t dev_count = 0;
    VkPhysicalDevice devices[8];
    bool found_hw = false;
    bool found_sw = false;
    char hw_name[128] = {0};
    char sw_name[128] = {0};

    if (!lib) {
        safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                  "libvulkan.so.1 not installed; Vulkan loader unavailable.");
        return;
    }

    sym_get_proc = dlsym(lib, "vkGetInstanceProcAddr");
    if (!sym_get_proc) {
        safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                  "vkGetInstanceProcAddr symbol missing in libvulkan.so.1.");
        dlclose(lib);
        return;
    }
    memcpy(&p_vkGetInstanceProcAddr, &sym_get_proc, sizeof(p_vkGetInstanceProcAddr));

    {
        PFN_vkVoidFunction fn = p_vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance");
        memcpy(&p_vkCreateInstance, &fn, sizeof(p_vkCreateInstance));
    }
    if (!p_vkCreateInstance) {
        safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                  "Failed to resolve vkCreateInstance.");
        dlclose(lib);
        return;
    }

    memset(&app_info, 0, sizeof(app_info));
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "giri-hw-probe";
    app_info.applicationVersion = VK_MAKE_VERSION(0, 2, 0);
    app_info.pEngineName = "girihw";
    app_info.engineVersion = VK_MAKE_VERSION(0, 2, 0);
    app_info.apiVersion = VK_API_VERSION_1_0;

    memset(&inst_info, 0, sizeof(inst_info));
    inst_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    inst_info.pApplicationInfo = &app_info;

    if (p_vkCreateInstance(&inst_info, NULL, &instance) != VK_SUCCESS || instance == VK_NULL_HANDLE) {
        safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                  "vkCreateInstance failed (no active Vulkan ICD).");
        dlclose(lib);
        return;
    }

    {
        PFN_vkVoidFunction fn_destroy = p_vkGetInstanceProcAddr(instance, "vkDestroyInstance");
        PFN_vkVoidFunction fn_enum = p_vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices");
        PFN_vkVoidFunction fn_props = p_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties");
        memcpy(&p_vkDestroyInstance, &fn_destroy, sizeof(p_vkDestroyInstance));
        memcpy(&p_vkEnumeratePhysicalDevices, &fn_enum, sizeof(p_vkEnumeratePhysicalDevices));
        memcpy(&p_vkGetPhysicalDeviceProperties, &fn_props, sizeof(p_vkGetPhysicalDeviceProperties));
    }

    if (p_vkEnumeratePhysicalDevices && p_vkGetPhysicalDeviceProperties &&
        p_vkEnumeratePhysicalDevices(instance, &dev_count, NULL) == VK_SUCCESS && dev_count > 0) {
        uint32_t cap = (dev_count > 8U) ? 8U : dev_count;
        VkResult enum_rc = p_vkEnumeratePhysicalDevices(instance, &cap, devices);
        uint32_t i;
        if ((enum_rc == VK_SUCCESS || enum_rc == VK_INCOMPLETE) && cap > 0U) {
            for (i = 0; i < cap; ++i) {
                VkPhysicalDeviceProperties props;
                memset(&props, 0, sizeof(props));
                p_vkGetPhysicalDeviceProperties(devices[i], &props);
                if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ||
                    props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
                    found_hw = true;
                    if (hw_name[0] == '\0') {
                        safe_copy(hw_name, sizeof(hw_name), props.deviceName);
                    }
                } else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
                    found_sw = true;
                    if (sw_name[0] == '\0') {
                        safe_copy(sw_name, sizeof(sw_name), props.deviceName);
                    }
                }
            }
        }
    }

    if (p_vkDestroyInstance) {
        p_vkDestroyInstance(instance, NULL);
    }
    dlclose(lib);

    if (found_hw) {
        gpu->vulkan_hardware_supported = true;
        gpu->vulkan_software_only = false;
        safe_copy(gpu->vulkan_device_name, sizeof(gpu->vulkan_device_name), hw_name);
        snprintf(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                 "Hardware Vulkan device active: %s", hw_name);
    } else if (found_sw) {
        gpu->vulkan_hardware_supported = false;
        gpu->vulkan_software_only = true;
        safe_copy(gpu->vulkan_device_name, sizeof(gpu->vulkan_device_name), sw_name);
        snprintf(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                 "Software-only Vulkan CPU ICD (%s); no hardware Vulkan GPU.", sw_name);
    } else {
        gpu->vulkan_hardware_supported = false;
        safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                  "No Vulkan physical devices reported by ICD loader.");
    }
#else
    (void)gpu;
    safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
              "Compiled without Vulkan headers; runtime Vulkan probe disabled.");
#endif
}

static void inspect_pci_display_devices(const char *sysroot, giri_hw_gpu_t *gpu) {
    char pci_dir[PATH_MAX];
    DIR *dir;
    struct dirent *entry;
    bool picked_boot_vga = false;

    if (!join_sysroot_path(sysroot, "/sys/bus/pci/devices", pci_dir, sizeof(pci_dir))) {
        return;
    }
    dir = opendir(pci_dir);
    if (!dir) {
        return;
    }

    while ((entry = readdir(dir)) != NULL) {
        char class_path[PATH_MAX];
        char vendor_path[PATH_MAX];
        char device_path[PATH_MAX];
        char boot_path[PATH_MAX];
        char driver_link[PATH_MAX];
        char buf[128];
        uint32_t class_val = 0;
        uint32_t vendor_val = 0;
        uint32_t device_val = 0;
        bool is_boot_vga = false;

        if (entry->d_name[0] == '.') {
            continue;
        }
        if (!join_three_paths(pci_dir, entry->d_name, "class", class_path, sizeof(class_path))) {
            continue;
        }
        if (!read_small_text_file(class_path, buf, sizeof(buf)) || !parse_hex_u32(buf, &class_val)) {
            continue;
        }
        /* PCI Base Class 0x03 = Display controller (VGA / 3D / Display) */
        if ((class_val >> 16) != 0x03U) {
            continue;
        }

        if (!join_three_paths(pci_dir, entry->d_name, "vendor", vendor_path, sizeof(vendor_path)) ||
            !join_three_paths(pci_dir, entry->d_name, "device", device_path, sizeof(device_path))) {
            continue;
        }
        if (!read_small_text_file(vendor_path, buf, sizeof(buf)) || !parse_hex_u32(buf, &vendor_val)) {
            continue;
        }
        if (!read_small_text_file(device_path, buf, sizeof(buf)) || !parse_hex_u32(buf, &device_val)) {
            continue;
        }

        if (join_three_paths(pci_dir, entry->d_name, "boot_vga", boot_path, sizeof(boot_path))) {
            if (read_small_text_file(boot_path, buf, sizeof(buf)) && strcmp(buf, "1") == 0) {
                is_boot_vga = true;
            }
        }

        if (!gpu->pci_found || (is_boot_vga && !picked_boot_vga)) {
            char link_target[PATH_MAX];
            ssize_t rlen;

            gpu->pci_found = true;
            picked_boot_vga = picked_boot_vga || is_boot_vga;
            gpu->vendor_id = (uint16_t)(vendor_val & 0xFFFFU);
            gpu->device_id = (uint16_t)(device_val & 0xFFFFU);
            safe_copy(gpu->pci_slot, sizeof(gpu->pci_slot), entry->d_name);

            if (join_three_paths(pci_dir, entry->d_name, "driver", driver_link, sizeof(driver_link))) {
                rlen = readlink(driver_link, link_target, sizeof(link_target) - 1);
                if (rlen > 0) {
                    const char *base;
                    link_target[rlen] = '\0';
                    base = strrchr(link_target, '/');
                    safe_copy(gpu->driver, sizeof(gpu->driver), base ? (base + 1) : link_target);
                }
            }
        }
    }
    closedir(dir);
}

static void detect_gpu(const giri_hw_probe_options_t *opts, giri_hw_gpu_t *gpu) {
    const char *sysroot = opts ? opts->sysroot : NULL;
    char path[PATH_MAX];
    char cmdline[1024] = {0};
    char fb_buf[128] = {0};
    char dmi_vendor[128] = {0};
    char dmi_product[128] = {0};
    DIR *drm_dir;

    safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "Unknown");
    safe_copy(gpu->model, sizeof(gpu->model), "Generic / Integrated Graphics");
    safe_copy(gpu->driver, sizeof(gpu->driver), "Unknown");
    safe_copy(gpu->framebuffer_type, sizeof(gpu->framebuffer_type), "None");
    safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "Unknown");
    safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details), "No hardware Vulkan support detected.");

    if (join_sysroot_path(sysroot, "/proc/cmdline", path, sizeof(path))) {
        if (read_small_text_file(path, cmdline, sizeof(cmdline))) {
            gpu->is_nomodeset = contains_word_token(cmdline, "nomodeset") ||
                                contains_word_token(cmdline, "xforcevesa");
        }
    }

    if (join_sysroot_path(sysroot, "/proc/fb", path, sizeof(path))) {
        if (read_small_text_file(path, fb_buf, sizeof(fb_buf)) && fb_buf[0] != '\0') {
            safe_copy(gpu->framebuffer_type, sizeof(gpu->framebuffer_type), fb_buf);
        }
    }

    if (join_sysroot_path(sysroot, "/sys/class/drm", path, sizeof(path))) {
        drm_dir = opendir(path);
        if (drm_dir) {
            struct dirent *de;
            while ((de = readdir(drm_dir)) != NULL) {
                if (strncmp(de->d_name, "card", 4) == 0 &&
                    isdigit((unsigned char)de->d_name[4]) &&
                    strchr(de->d_name, '-') == NULL) {
                    ++gpu->drm_card_count;
                }
            }
            closedir(drm_dir);
        }
    }
    gpu->drm_kms_active = (gpu->drm_card_count > 0U) && !gpu->is_nomodeset;

    if (join_sysroot_path(sysroot, "/sys/class/dmi/id/sys_vendor", path, sizeof(path))) {
        read_small_text_file(path, dmi_vendor, sizeof(dmi_vendor));
    }
    if (join_sysroot_path(sysroot, "/sys/class/dmi/id/product_name", path, sizeof(path))) {
        read_small_text_file(path, dmi_product, sizeof(dmi_product));
    }
    if (contains_substr_ci(dmi_vendor, "VirtualBox") || contains_substr_ci(dmi_vendor, "innotek") ||
        contains_substr_ci(dmi_product, "VirtualBox")) {
        gpu->is_virtualbox = true;
        safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "VirtualBox");
    }

    inspect_pci_display_devices(sysroot, gpu);

    if (gpu->pci_found) {
        snprintf(gpu->model, sizeof(gpu->model), "PCI Display [%04x:%04x] at %s",
                 (unsigned)gpu->vendor_id, (unsigned)gpu->device_id, gpu->pci_slot);

        if (giri_hw_is_virtualbox_pci(gpu->vendor_id, gpu->device_id) || gpu->is_virtualbox) {
            gpu->is_virtualbox = true;
            safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "VirtualBox");
            if (strcmp(gpu->driver, "Unknown") == 0) {
                safe_copy(gpu->driver, sizeof(gpu->driver), "vmwgfx");
            }
            safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 2.1 (Mesa SVGA3D/emulated)");
        } else if (giri_hw_is_sandy_bridge_pci(gpu->vendor_id, gpu->device_id)) {
            gpu->is_intel_legacy = true;
            gpu->is_intel_hd_2000 = true;
            safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "Intel");
            safe_copy(gpu->model, sizeof(gpu->model),
                      (gpu->device_id == 0x0102U || gpu->device_id == 0x0106U)
                          ? "Intel Sandy Bridge HD Graphics 2000 [8086:010x]"
                          : "Intel Sandy Bridge HD Graphics 3000/GT [8086:01xx]");
            if (strcmp(gpu->driver, "Unknown") == 0) {
                safe_copy(gpu->driver, sizeof(gpu->driver), "i915 (crocus)");
            }
            safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 3.1-3.3 (Mesa crocus)");
            safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                      "Intel Sandy Bridge (HD 2000/3000) lacks hardware Vulkan capability.");
        } else if (gpu->vendor_id == 0x8086U) {
            safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "Intel");
            safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 4.6 (Mesa iris/crocus)");
        } else if (gpu->vendor_id == 0x1002U) {
            safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "AMD");
            safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 4.6 (Mesa radeonsi)");
        } else if (gpu->vendor_id == 0x10DEU) {
            safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "NVIDIA");
            safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 4.5+ (nouveau/nvidia)");
        } else if (gpu->vendor_id == 0x1AF4U || gpu->vendor_id == 0x1234U) {
            safe_copy(gpu->vendor_name, sizeof(gpu->vendor_name), "QEMU/VirtIO");
            safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 3.1+ (virgl/llvmpipe)");
        }
    }

    if (gpu->is_nomodeset) {
        safe_copy(gpu->driver, sizeof(gpu->driver), "fbdev/vesa (nomodeset)");
        safe_copy(gpu->opengl_hint, sizeof(gpu->opengl_hint), "OpenGL 3.1 (Mesa llvmpipe software)");
        gpu->vulkan_hardware_supported = false;
        safe_copy(gpu->vulkan_details, sizeof(gpu->vulkan_details),
                  "Safe Graphics (nomodeset) disables DRM/KMS hardware acceleration.");
    } else if ((!opts || !opts->skip_vulkan_runtime_probe) && !gpu->is_virtualbox && !gpu->is_intel_legacy) {
        probe_vulkan_runtime(gpu);
    }
}

static bool is_excluded_block_device(const char *name) {
    if (!name || name[0] == '\0' || name[0] == '.') {
        return true;
    }
    if (strncmp(name, "loop", 4) == 0 ||
        strncmp(name, "ram", 3) == 0 ||
        strncmp(name, "zram", 4) == 0 ||
        strncmp(name, "dm-", 3) == 0 ||
        strncmp(name, "sr", 2) == 0 ||
        strncmp(name, "scd", 3) == 0 ||
        strncmp(name, "fd", 2) == 0 ||
        strncmp(name, "nbd", 3) == 0 ||
        strncmp(name, "st", 2) == 0 ||
        strncmp(name, "pktcdvd", 7) == 0) {
        return true;
    }
    return false;
}

static void detect_storage(const char *sysroot, giri_hw_storage_t *storage) {
    char block_dir[PATH_MAX];
    const char *stat_target = (sysroot && sysroot[0] != '\0') ? sysroot : "/";
    struct statvfs vfs;
    DIR *dir;
    struct dirent *de;
    bool has_ssd = false;
    bool has_hdd = false;
    char best_ssd[64] = {0};
    char best_hdd[64] = {0};

    if (statvfs(stat_target, &vfs) == 0) {
        uint64_t frag = (uint64_t)vfs.f_frsize;
        storage->root_total_bytes = (uint64_t)vfs.f_blocks * frag;
        storage->root_free_bytes = (uint64_t)vfs.f_bavail * frag;
        storage->available = true;
    }

    if (!join_sysroot_path(sysroot, "/sys/block", block_dir, sizeof(block_dir))) {
        return;
    }
    dir = opendir(block_dir);
    if (!dir) {
        return;
    }

    while ((de = readdir(dir)) != NULL) {
        char rot_path[PATH_MAX];
        char rot_buf[16];

        if (is_excluded_block_device(de->d_name)) {
            continue;
        }
        if (!join_three_paths2(block_dir, de->d_name, "queue", "rotational", rot_path, sizeof(rot_path))) {
            continue;
        }
        if (!read_small_text_file(rot_path, rot_buf, sizeof(rot_buf))) {
            continue;
        }
        if (strcmp(rot_buf, "0") == 0) {
            if (!has_ssd || strcmp(de->d_name, best_ssd) < 0) {
                has_ssd = true;
                safe_copy(best_ssd, sizeof(best_ssd), de->d_name);
            }
        } else if (strcmp(rot_buf, "1") == 0) {
            if (!has_hdd || strcmp(de->d_name, best_hdd) < 0) {
                has_hdd = true;
                safe_copy(best_hdd, sizeof(best_hdd), de->d_name);
            }
        }
    }
    closedir(dir);

    /* Prefer non-rotational physical storage when mixed with secondary HDDs; never guess if unknown. */
    if (has_ssd) {
        safe_copy(storage->primary_block_device, sizeof(storage->primary_block_device), best_ssd);
        storage->rotational_known = true;
        storage->is_rotational = false;
        storage->available = true;
    } else if (has_hdd) {
        safe_copy(storage->primary_block_device, sizeof(storage->primary_block_device), best_hdd);
        storage->rotational_known = true;
        storage->is_rotational = true;
        storage->available = true;
    }
}

static void evaluate_profiles(const char *sysroot, giri_hw_system_profile_t *prof) {
    char path[PATH_MAX];
    char cmdline[1024] = {0};

    if (join_sysroot_path(sysroot, "/proc/cmdline", path, sizeof(path))) {
        read_small_text_file(path, cmdline, sizeof(cmdline));
    }

    if (contains_word_token(cmdline, "single") ||
        contains_word_token(cmdline, "rescue") ||
        contains_word_token(cmdline, "emergency")) {
        prof->graphics_profile = GIRI_GFX_RECOVERY;
        safe_copy(prof->profile_code, sizeof(prof->profile_code), "recovery");
        safe_copy(prof->profile_name, sizeof(prof->profile_name), "Recovery Display Profile");
        safe_copy(prof->compositor_hint, sizeof(prof->compositor_hint), "none");
        safe_copy(prof->xorg_driver_hint, sizeof(prof->xorg_driver_hint), "fbdev");
        safe_copy(prof->wine_backend_hint, sizeof(prof->wine_backend_hint), "wined3d");
        prof->hardware_acceleration = false;
    } else if (prof->gpu.is_nomodeset ||
               (!prof->gpu.drm_kms_active && !prof->gpu.pci_found && prof->os_system[0] != '\0' &&
                contains_substr_ci(prof->gpu.framebuffer_type, "EFI"))) {
        prof->graphics_profile = GIRI_GFX_SOFTWARE_RENDERING;
        safe_copy(prof->profile_code, sizeof(prof->profile_code), "software_rendering");
        safe_copy(prof->profile_name, sizeof(prof->profile_name), "Software Rendering Fallback");
        safe_copy(prof->compositor_hint, sizeof(prof->compositor_hint), "picom-xrender");
        safe_copy(prof->xorg_driver_hint, sizeof(prof->xorg_driver_hint), "fbdev");
        safe_copy(prof->wine_backend_hint, sizeof(prof->wine_backend_hint), "wined3d");
        prof->hardware_acceleration = false;
    } else if (prof->gpu.is_virtualbox) {
        prof->graphics_profile = GIRI_GFX_VIRTUALBOX;
        safe_copy(prof->profile_code, sizeof(prof->profile_code), "virtualbox");
        safe_copy(prof->profile_name, sizeof(prof->profile_name), "VirtualBox Compatibility Profile");
        safe_copy(prof->compositor_hint, sizeof(prof->compositor_hint), "picom-xrender");
        safe_copy(prof->xorg_driver_hint, sizeof(prof->xorg_driver_hint), "vmware");
        safe_copy(prof->wine_backend_hint, sizeof(prof->wine_backend_hint), "wined3d");
        prof->hardware_acceleration = true;
    } else if (prof->gpu.is_intel_legacy || prof->gpu.is_intel_hd_2000) {
        prof->graphics_profile = GIRI_GFX_INTEL_LEGACY;
        safe_copy(prof->profile_code, sizeof(prof->profile_code), "intel_legacy");
        safe_copy(prof->profile_name, sizeof(prof->profile_name), "Legacy Intel Graphics Profile");
        safe_copy(prof->compositor_hint, sizeof(prof->compositor_hint), "picom-glx-safe");
        safe_copy(prof->xorg_driver_hint, sizeof(prof->xorg_driver_hint), "modesetting");
        safe_copy(prof->wine_backend_hint, sizeof(prof->wine_backend_hint), "wined3d");
        prof->hardware_acceleration = true;
    } else if (!prof->gpu.drm_kms_active) {
        prof->graphics_profile = GIRI_GFX_SOFTWARE_RENDERING;
        safe_copy(prof->profile_code, sizeof(prof->profile_code), "software_rendering");
        safe_copy(prof->profile_name, sizeof(prof->profile_name), "Software Rendering Fallback");
        safe_copy(prof->compositor_hint, sizeof(prof->compositor_hint), "picom-xrender");
        safe_copy(prof->xorg_driver_hint, sizeof(prof->xorg_driver_hint), "modesetting");
        safe_copy(prof->wine_backend_hint, sizeof(prof->wine_backend_hint), "wined3d");
        prof->hardware_acceleration = false;
    } else {
        prof->graphics_profile = GIRI_GFX_MODERN;
        safe_copy(prof->profile_code, sizeof(prof->profile_code), "modern");
        safe_copy(prof->profile_name, sizeof(prof->profile_name), "Modern Graphics Profile");
        safe_copy(prof->compositor_hint, sizeof(prof->compositor_hint), "picom-glx");
        safe_copy(prof->xorg_driver_hint, sizeof(prof->xorg_driver_hint), "modesetting");
        safe_copy(prof->wine_backend_hint, sizeof(prof->wine_backend_hint),
                  prof->gpu.vulkan_hardware_supported ? "dxvk" : "wined3d");
        prof->hardware_acceleration = true;
    }

    /* Evaluate 3-Tier Glass Compositor Policy & Classic Fallback */
    if (prof->graphics_profile == GIRI_GFX_RECOVERY ||
        prof->graphics_profile == GIRI_GFX_SOFTWARE_RENDERING ||
        prof->graphics_profile == GIRI_GFX_VIRTUALBOX) {
        prof->glass_tier = GIRI_GLASS_TIER_SOLID_FALLBACK;
        safe_copy(prof->glass_tier_reason, sizeof(prof->glass_tier_reason),
                  "Software/virtual/recovery graphics active: disabling GPU blur and animations.");
        prof->prefers_classic_tier = true;
    } else if (prof->ram.available && prof->ram.total_kib < 4ULL * 1024ULL * 1024ULL) {
        prof->glass_tier = GIRI_GLASS_TIER_SOLID_FALLBACK;
        safe_copy(prof->glass_tier_reason, sizeof(prof->glass_tier_reason),
                  "Physical RAM below 4 GiB: defaulting to high-contrast non-blurred solid surfaces.");
        prof->prefers_classic_tier = true;
    } else if (prof->graphics_profile == GIRI_GFX_INTEL_LEGACY) {
        prof->glass_tier = GIRI_GLASS_TIER_RESTRAINED;
        safe_copy(prof->glass_tier_reason, sizeof(prof->glass_tier_reason),
                  "Intel Sandy Bridge (HD 2000/3000) detected: clamping Dual-Kawase strength=2, reduced motion.");
        prof->prefers_classic_tier = true;
    } else if (prof->ram.available && prof->ram.total_kib < 6ULL * 1024ULL * 1024ULL) {
        prof->glass_tier = GIRI_GLASS_TIER_RESTRAINED;
        safe_copy(prof->glass_tier_reason, sizeof(prof->glass_tier_reason),
                  "Physical RAM below 6 GiB: using restrained blur and reduced motion.");
        prof->prefers_classic_tier = true;
    } else {
        prof->glass_tier = GIRI_GLASS_TIER_FULL;
        safe_copy(prof->glass_tier_reason, sizeof(prof->glass_tier_reason),
                  "Hardware satisfies KMS/OpenGL and memory thresholds for Full Glass.");
        prof->prefers_classic_tier = false;
    }
}

giri_hw_status_t giri_hw_detect(const giri_hw_probe_options_t *opts, giri_hw_system_profile_t *out_profile) {
    const char *sysroot;
    if (!out_profile) {
        return GIRI_HW_ERR_INVALID_ARG;
    }
    memset(out_profile, 0, sizeof(*out_profile));
    sysroot = opts ? opts->sysroot : NULL;

    detect_os(out_profile);
    detect_cpu(sysroot, out_profile->os_machine, &out_profile->cpu);
    detect_ram(sysroot, &out_profile->ram);
    detect_gpu(opts, &out_profile->gpu);
    detect_storage(sysroot, &out_profile->storage);
    evaluate_profiles(sysroot, out_profile);

    return GIRI_HW_OK;
}

const char *giri_hw_gfx_profile_code(giri_hw_gfx_profile_t profile) {
    switch (profile) {
        case GIRI_GFX_MODERN:             return "modern";
        case GIRI_GFX_INTEL_LEGACY:       return "intel_legacy";
        case GIRI_GFX_VIRTUALBOX:         return "virtualbox";
        case GIRI_GFX_SOFTWARE_RENDERING: return "software_rendering";
        case GIRI_GFX_RECOVERY:           return "recovery";
        default:                          return "unknown";
    }
}

const char *giri_hw_glass_tier_name(giri_hw_glass_tier_t tier) {
    switch (tier) {
        case GIRI_GLASS_TIER_FULL:           return "full";
        case GIRI_GLASS_TIER_RESTRAINED:     return "restrained";
        case GIRI_GLASS_TIER_SOLID_FALLBACK: return "solid_fallback";
        default:                             return "unknown";
    }
}

bool giri_hw_is_sandy_bridge_pci(uint16_t vendor_id, uint16_t device_id) {
    if (vendor_id != 0x8086U) {
        return false;
    }
    switch (device_id) {
        case 0x0102U: /* HD 2000 Desktop (i5-2400 etc.) */
        case 0x0106U: /* HD 2000 Mobile */
        case 0x010AU: /* HD P3000 Server */
        case 0x0112U: /* HD 3000 Desktop */
        case 0x0116U: /* HD 3000 Mobile */
        case 0x0122U: /* HD 3000 Desktop GT2+ */
        case 0x0126U: /* HD 3000 Mobile GT2+ */
            return true;
        default:
            return false;
    }
}

bool giri_hw_is_virtualbox_pci(uint16_t vendor_id, uint16_t device_id) {
    if (vendor_id == 0x80EEU && (device_id == 0xBEEFU || device_id == 0xCAFEU)) {
        return true;
    }
    if (vendor_id == 0x15ADU && device_id == 0x0405U) {
        return true;
    }
    return false;
}

typedef struct json_writer {
    char *buf;
    size_t cap;
    size_t pos;
    bool overflow;
} json_writer_t;

static void jw_append_raw(json_writer_t *jw, const char *s) {
    size_t len;
    if (!s || jw->overflow) {
        return;
    }
    len = strlen(s);
    if (jw->pos + len >= jw->cap) {
        jw->overflow = true;
        return;
    }
    memcpy(jw->buf + jw->pos, s, len);
    jw->pos += len;
    jw->buf[jw->pos] = '\0';
}

static void jw_append_ch(json_writer_t *jw, char c) {
    if (jw->overflow || jw->pos + 1U >= jw->cap) {
        jw->overflow = true;
        return;
    }
    jw->buf[jw->pos++] = c;
    jw->buf[jw->pos] = '\0';
}

#define JW_APPENDF(jw_ptr, ...)                                                       \
    do {                                                                              \
        json_writer_t *_jw = (jw_ptr);                                                \
        if (!_jw->overflow && _jw->pos < _jw->cap) {                                  \
            int _w = snprintf(_jw->buf + _jw->pos, _jw->cap - _jw->pos, __VA_ARGS__); \
            if (_w < 0 || (size_t)_w >= (_jw->cap - _jw->pos)) {                     \
                _jw->overflow = true;                                                 \
            } else {                                                                  \
                _jw->pos += (size_t)_w;                                               \
            }                                                                         \
        } else {                                                                      \
            _jw->overflow = true;                                                     \
        }                                                                             \
    } while (0)

static void jw_append_str(json_writer_t *jw, const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    jw_append_ch(jw, '"');
    while (*p && !jw->overflow) {
        switch (*p) {
            case '\"': jw_append_raw(jw, "\\\""); break;
            case '\\': jw_append_raw(jw, "\\\\"); break;
            case '\b': jw_append_raw(jw, "\\b"); break;
            case '\f': jw_append_raw(jw, "\\f"); break;
            case '\n': jw_append_raw(jw, "\\n"); break;
            case '\r': jw_append_raw(jw, "\\r"); break;
            case '\t': jw_append_raw(jw, "\\t"); break;
            default:
                if (*p < 0x20U) {
                    JW_APPENDF(jw, "\\u%04x", (unsigned)*p);
                } else {
                    jw_append_ch(jw, (char)*p);
                }
                break;
        }
        ++p;
    }
    jw_append_ch(jw, '"');
}

giri_hw_status_t giri_hw_format_json(const giri_hw_system_profile_t *p, char *buf, size_t buf_len) {
    json_writer_t jw;
    if (!p || !buf || buf_len < 32U) {
        return GIRI_HW_ERR_INVALID_ARG;
    }
    jw.buf = buf;
    jw.cap = buf_len;
    jw.pos = 0;
    jw.overflow = false;
    jw.buf[0] = '\0';

    jw_append_raw(&jw, "{\n  \"os\": {\"system\": ");
    jw_append_str(&jw, p->os_system);
    jw_append_raw(&jw, ", \"release\": ");
    jw_append_str(&jw, p->os_release);
    jw_append_raw(&jw, ", \"machine\": ");
    jw_append_str(&jw, p->os_machine);

    JW_APPENDF(&jw, "},\n  \"cpu\": {\"available\": %s, \"model\": ",
               p->cpu.available ? "true" : "false");
    jw_append_str(&jw, p->cpu.model);
    JW_APPENDF(&jw, ", \"cores_logical\": %" PRIu32 ", \"cores_physical\": %" PRIu32
               ", \"avx\": %s, \"sse4_2\": %s}",
               p->cpu.cores_logical, p->cpu.cores_physical,
               p->cpu.avx_supported ? "true" : "false",
               p->cpu.sse4_2_supported ? "true" : "false");

    JW_APPENDF(&jw, ",\n  \"ram\": {\"available\": %s, \"total_kib\": %" PRIu64
               ", \"available_kib\": %" PRIu64 ", \"total_gib\": %.2f, \"available_gib\": %.2f}",
               p->ram.available ? "true" : "false",
               p->ram.total_kib, p->ram.available_kib,
               p->ram.total_gib, p->ram.available_gib);

    JW_APPENDF(&jw, ",\n  \"gpu\": {\"pci_found\": %s, \"vendor_id\": \"0x%04" PRIx16
               "\", \"device_id\": \"0x%04" PRIx16 "\", \"vendor\": ",
               p->gpu.pci_found ? "true" : "false", p->gpu.vendor_id, p->gpu.device_id);
    jw_append_str(&jw, p->gpu.vendor_name);
    jw_append_raw(&jw, ", \"model\": ");
    jw_append_str(&jw, p->gpu.model);
    jw_append_raw(&jw, ", \"driver\": ");
    jw_append_str(&jw, p->gpu.driver);
    JW_APPENDF(&jw, ", \"drm_kms_active\": %s, \"drm_card_count\": %" PRIu32
               ", \"is_intel_hd_2000\": %s, \"is_virtualbox\": %s, \"is_nomodeset\": %s"
               ", \"vulkan_hardware\": %s, \"vulkan_software_only\": %s, \"vulkan_details\": ",
               p->gpu.drm_kms_active ? "true" : "false", p->gpu.drm_card_count,
               p->gpu.is_intel_hd_2000 ? "true" : "false",
               p->gpu.is_virtualbox ? "true" : "false",
               p->gpu.is_nomodeset ? "true" : "false",
               p->gpu.vulkan_hardware_supported ? "true" : "false",
               p->gpu.vulkan_software_only ? "true" : "false");
    jw_append_str(&jw, p->gpu.vulkan_details);

    JW_APPENDF(&jw, "},\n  \"storage\": {\"available\": %s, \"device\": ",
               p->storage.available ? "true" : "false");
    jw_append_str(&jw, p->storage.primary_block_device);
    JW_APPENDF(&jw, ", \"rotational_known\": %s, \"is_rotational\": %s, \"root_free_bytes\": %" PRIu64 "}",
               p->storage.rotational_known ? "true" : "false",
               p->storage.is_rotational ? "true" : "false",
               p->storage.root_free_bytes);

    jw_append_raw(&jw, ",\n  \"graphics_profile\": {\"code\": ");
    jw_append_str(&jw, p->profile_code);
    jw_append_raw(&jw, ", \"name\": ");
    jw_append_str(&jw, p->profile_name);
    jw_append_raw(&jw, ", \"compositor\": ");
    jw_append_str(&jw, p->compositor_hint);
    jw_append_raw(&jw, ", \"wine_backend\": ");
    jw_append_str(&jw, p->wine_backend_hint);
    JW_APPENDF(&jw, ", \"hardware_acceleration\": %s}",
               p->hardware_acceleration ? "true" : "false");

    jw_append_raw(&jw, ",\n  \"glass\": {\"tier\": ");
    jw_append_str(&jw, giri_hw_glass_tier_name(p->glass_tier));
    JW_APPENDF(&jw, ", \"prefers_classic\": %s, \"reason\": ",
               p->prefers_classic_tier ? "true" : "false");
    jw_append_str(&jw, p->glass_tier_reason);
    jw_append_raw(&jw, "}\n}\n");

    return jw.overflow ? GIRI_HW_ERR_INVALID_ARG : GIRI_HW_OK;
}
