#include "girisys/girisys.h"
#include "giri_bounded_copy.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void sys_copy(char *dst, size_t dst_sz, const char *src) {
    giri_bounded_copy(dst, dst_sz, src);
}

static void trim_ws(char *s) {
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
        memmove(s, start, strlen(start) + 1U);
    }
    len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1U])) {
        s[len - 1U] = '\0';
        --len;
    }
}

static bool sys_join(const char *sysroot, const char *rel, char *out, size_t out_sz) {
    size_t rlen;
    int w;
    if (!rel || !out || out_sz == 0) {
        return false;
    }
    if (!sysroot || sysroot[0] == '\0' || strcmp(sysroot, "/") == 0) {
        w = snprintf(out, out_sz, "%s", rel);
        return w > 0 && (size_t)w < out_sz;
    }
    rlen = strlen(sysroot);
    while (rlen > 1U && sysroot[rlen - 1U] == '/') {
        --rlen;
    }
    if (rel[0] == '/') {
        w = snprintf(out, out_sz, "%.*s%s", (int)rlen, sysroot, rel);
    } else {
        w = snprintf(out, out_sz, "%.*s/%s", (int)rlen, sysroot, rel);
    }
    return w > 0 && (size_t)w < out_sz;
}

static bool sys_join3(const char *dir, const char *sub, const char *leaf, char *out, size_t out_sz) {
    size_t dlen;
    size_t slen;
    size_t llen;
    size_t total;
    if (!dir || !sub || !leaf || !out || out_sz == 0) {
        return false;
    }
    dlen = strlen(dir);
    while (dlen > 1U && dir[dlen - 1U] == '/') {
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

static bool read_text_bounded(const char *path, char *buf, size_t buf_sz) {
    FILE *fp;
    size_t n;
    if (!path || !buf || buf_sz == 0) {
        return false;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return false;
    }
    n = fread(buf, 1U, buf_sz - 1U, fp);
    fclose(fp);
    buf[n] = '\0';
    trim_ws(buf);
    return n > 0;
}

giri_sys_status_t giri_sys_query_resources(
    const giri_sys_options_t *opts,
    giri_sys_cpu_sample_t *cpu_state,
    giri_sys_resources_t *out
) {
    const char *sysroot = opts ? opts->sysroot : NULL;
    char path[PATH_MAX];
    FILE *fp;
    char line[512];

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    /* 1. RAM from /proc/meminfo */
    if (sys_join(sysroot, "/proc/meminfo", path, sizeof(path))) {
        fp = fopen(path, "r");
        if (fp) {
            uint64_t total_kib = 0;
            uint64_t avail_kib = 0;
            uint64_t free_kib = 0;
            bool has_total = false;
            bool has_avail = false;

            while (fgets(line, sizeof(line), fp) != NULL) {
                unsigned long long v = 0;
                if (sscanf(line, "MemTotal: %llu kB", &v) == 1) {
                    total_kib = (uint64_t)v;
                    has_total = true;
                } else if (sscanf(line, "MemAvailable: %llu kB", &v) == 1) {
                    avail_kib = (uint64_t)v;
                    has_avail = true;
                } else if (sscanf(line, "MemFree: %llu kB", &v) == 1) {
                    free_kib = (uint64_t)v;
                }
            }
            fclose(fp);

            if (has_total && total_kib > 0) {
                uint64_t eff_avail = has_avail ? avail_kib : free_kib;
                uint64_t used_kib = (total_kib >= eff_avail) ? (total_kib - eff_avail) : 0ULL;
                out->ram_available = true;
                out->ram_total_mib = total_kib / 1024ULL;
                out->ram_available_mib = eff_avail / 1024ULL;
                out->ram_used_mib = used_kib / 1024ULL;
                out->ram_pct = ((double)used_kib / (double)total_kib) * 100.0;
            }
        }
    }

    /* 2. CPU utilization from /proc/stat */
    if (sys_join(sysroot, "/proc/stat", path, sizeof(path))) {
        fp = fopen(path, "r");
        if (fp) {
            if (fgets(line, sizeof(line), fp) != NULL && strncmp(line, "cpu ", 4) == 0) {
                unsigned long long user = 0, nice = 0, system = 0, idle = 0;
                unsigned long long iowait = 0, irq = 0, softirq = 0, steal = 0;
                int matched = sscanf(line + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                                     &user, &nice, &system, &idle, &iowait, &irq, &softirq, &steal);
                if (matched >= 4) {
                    uint64_t idle_ticks = (uint64_t)(idle + iowait);
                    uint64_t total_ticks = (uint64_t)(user + nice + system + idle + iowait + irq + softirq + steal);
                    out->cpu_available = true;
                    if (cpu_state) {
                        if (cpu_state->initialized && total_ticks > cpu_state->prev_total) {
                            uint64_t diff_total = total_ticks - cpu_state->prev_total;
                            uint64_t diff_idle = (idle_ticks >= cpu_state->prev_idle)
                                                     ? (idle_ticks - cpu_state->prev_idle)
                                                     : 0ULL;
                            if (diff_idle > diff_total) {
                                diff_idle = diff_total;
                            }
                            out->cpu_pct = (1.0 - ((double)diff_idle / (double)diff_total)) * 100.0;
                        }
                        cpu_state->prev_idle = idle_ticks;
                        cpu_state->prev_total = total_ticks;
                        cpu_state->initialized = true;
                    }
                }
            }
            fclose(fp);
        }
    }

    if (!out->cpu_available && !out->ram_available) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    return GIRI_SYS_OK;
}

giri_sys_status_t giri_sys_query_battery(const giri_sys_options_t *opts, giri_sys_battery_t *out) {
    const char *sysroot = opts ? opts->sysroot : NULL;
    char ps_dir[PATH_MAX];
    DIR *dir;
    struct dirent *de;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (!sys_join(sysroot, "/sys/class/power_supply", ps_dir, sizeof(ps_dir))) {
        return GIRI_SYS_ERR_IO;
    }
    dir = opendir(ps_dir);
    if (!dir) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    while ((de = readdir(dir)) != NULL) {
        char cap_path[PATH_MAX];
        char stat_path[PATH_MAX];
        char cap_buf[32];
        char stat_buf[32];
        unsigned long pct;

        if (strncmp(de->d_name, "BAT", 3) != 0) {
            continue;
        }
        if (!sys_join3(ps_dir, de->d_name, "capacity", cap_path, sizeof(cap_path)) ||
            !sys_join3(ps_dir, de->d_name, "status", stat_path, sizeof(stat_path))) {
            continue;
        }
        if (!read_text_bounded(cap_path, cap_buf, sizeof(cap_buf)) ||
            !read_text_bounded(stat_path, stat_buf, sizeof(stat_buf))) {
            continue;
        }
        pct = strtoul(cap_buf, NULL, 10);
        if (pct > 100UL) {
            pct = 100UL;
        }
        out->available = true;
        out->present = true;
        out->percent = (uint32_t)pct;
        sys_copy(out->status, sizeof(out->status), stat_buf);
        sys_copy(out->supply_name, sizeof(out->supply_name), de->d_name);

        for (size_t i = 0; stat_buf[i] != '\0'; ++i) {
            stat_buf[i] = (char)tolower((unsigned char)stat_buf[i]);
        }
        out->charging = (strcmp(stat_buf, "charging") == 0 || strcmp(stat_buf, "full") == 0);
        out->ac_power = (strcmp(stat_buf, "discharging") != 0);
        closedir(dir);
        return GIRI_SYS_OK;
    }

    closedir(dir);
    return GIRI_SYS_ERR_UNAVAILABLE;
}

giri_sys_status_t giri_sys_query_backlight(const giri_sys_options_t *opts, giri_sys_backlight_t *out) {
    const char *sysroot = opts ? opts->sysroot : NULL;
    char bl_dir[PATH_MAX];
    DIR *dir;
    struct dirent *de;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (!sys_join(sysroot, "/sys/class/backlight", bl_dir, sizeof(bl_dir))) {
        return GIRI_SYS_ERR_IO;
    }
    dir = opendir(bl_dir);
    if (!dir) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    while ((de = readdir(dir)) != NULL) {
        char val_path[PATH_MAX];
        char max_path[PATH_MAX];
        char val_buf[32];
        char max_buf[32];
        unsigned long long val = 0;
        unsigned long long max_val = 0;

        if (de->d_name[0] == '.') {
            continue;
        }
        if (!sys_join3(bl_dir, de->d_name, "brightness", val_path, sizeof(val_path)) ||
            !sys_join3(bl_dir, de->d_name, "max_brightness", max_path, sizeof(max_path))) {
            continue;
        }
        if (!read_text_bounded(val_path, val_buf, sizeof(val_buf)) ||
            !read_text_bounded(max_path, max_buf, sizeof(max_buf))) {
            continue;
        }
        val = strtoull(val_buf, NULL, 10);
        max_val = strtoull(max_buf, NULL, 10);
        if (max_val == 0ULL) {
            continue;
        }
        if (val > max_val) {
            val = max_val;
        }
        out->available = true;
        out->raw_value = (uint64_t)val;
        out->raw_max = (uint64_t)max_val;
        out->percent = (uint32_t)(((double)val / (double)max_val) * 100.0 + 0.5);
        sys_copy(out->controller, sizeof(out->controller), de->d_name);
        closedir(dir);
        return GIRI_SYS_OK;
    }

    closedir(dir);
    return GIRI_SYS_ERR_UNAVAILABLE;
}

giri_sys_status_t giri_sys_set_backlight(const giri_sys_options_t *opts, uint32_t percent) {
    const char *sysroot = opts ? opts->sysroot : NULL;
    char bl_dir[PATH_MAX];
    DIR *dir;
    struct dirent *de;

    if (percent < 1U || percent > 100U) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (!sys_join(sysroot, "/sys/class/backlight", bl_dir, sizeof(bl_dir))) {
        return GIRI_SYS_ERR_IO;
    }
    dir = opendir(bl_dir);
    if (!dir) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    while ((de = readdir(dir)) != NULL) {
        char val_path[PATH_MAX];
        char max_path[PATH_MAX];
        char max_buf[32];
        char out_buf[32];
        unsigned long long max_val = 0;
        unsigned long long target = 0;
        int fd = -1;
        int len = 0;
        ssize_t wr = -1;

        if (de->d_name[0] == '.') {
            continue;
        }
        if (!sys_join3(bl_dir, de->d_name, "brightness", val_path, sizeof(val_path)) ||
            !sys_join3(bl_dir, de->d_name, "max_brightness", max_path, sizeof(max_path))) {
            continue;
        }
        if (!read_text_bounded(max_path, max_buf, sizeof(max_buf))) {
            continue;
        }
        max_val = strtoull(max_buf, NULL, 10);
        if (max_val == 0ULL) {
            continue;
        }
        target = (unsigned long long)(((double)percent / 100.0) * (double)max_val + 0.5);
        if (target < 1ULL) {
            target = 1ULL;
        }
        if (target > max_val) {
            target = max_val;
        }
        len = snprintf(out_buf, sizeof(out_buf), "%llu\n", target);
        if (len <= 0 || (size_t)len >= sizeof(out_buf)) {
            closedir(dir);
            return GIRI_SYS_ERR_IO;
        }
        fd = open(val_path, O_WRONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            closedir(dir);
            return GIRI_SYS_ERR_UNAVAILABLE;
        }
        wr = write(fd, out_buf, (size_t)len);
        close(fd);
        closedir(dir);
        return (wr == (ssize_t)len) ? GIRI_SYS_OK : GIRI_SYS_ERR_IO;
    }

    closedir(dir);
    return GIRI_SYS_ERR_UNAVAILABLE;
}
