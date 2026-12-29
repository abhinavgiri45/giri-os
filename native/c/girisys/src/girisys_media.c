#include "girisys/girisys.h"
#include "giri_bounded_copy.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static void trim_line(char *s) {
    size_t len;
    if (!s) {
        return;
    }
    len = strlen(s);
    while (len > 0U && isspace((unsigned char)s[len - 1U])) {
        s[len - 1U] = '\0';
        --len;
    }
}

static bool join_root(const char *sysroot, const char *rel, char *out, size_t out_sz) {
    size_t rlen;
    int w;
    if (!rel || !out || out_sz == 0U) {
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

static bool read_single_line(const char *path, char *buf, size_t buf_sz) {
    FILE *fp;
    if (!path || !buf || buf_sz == 0U) {
        return false;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return false;
    }
    if (!fgets(buf, (int)buf_sz, fp)) {
        fclose(fp);
        buf[0] = '\0';
        return false;
    }
    fclose(fp);
    trim_line(buf);
    return buf[0] != '\0';
}

/* Read-only enumeration of /sys/class/video4linux/video* — NEVER opens /dev/video*. */
giri_sys_status_t giri_sys_query_webcam(
    const giri_sys_options_t *opts,
    giri_sys_webcam_t *out
) {
    const char *sysroot = opts ? opts->sysroot : NULL;
    char dir_path[PATH_MAX];
    DIR *dp;
    struct dirent *de;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (!join_root(sysroot, "/sys/class/video4linux", dir_path, sizeof(dir_path))) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    dp = opendir(dir_path);
    if (!dp) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    while ((de = readdir(dp)) != NULL) {
        if (strncmp(de->d_name, "video", 5U) != 0) {
            continue;
        }
        if (!isdigit((unsigned char)de->d_name[5])) {
            continue;
        }
        if (out->device_count == 0U) {
            char name_path[PATH_MAX];
            char dev_name[128];
            int w;
            giri_bounded_copy(out->primary_node, sizeof(out->primary_node), de->d_name);
            w = snprintf(name_path, sizeof(name_path), "%s/%s/name", dir_path, de->d_name);
            if (w > 0 && (size_t)w < sizeof(name_path) &&
                read_single_line(name_path, dev_name, sizeof(dev_name))) {
                giri_bounded_copy(out->primary_name, sizeof(out->primary_name), dev_name);
            } else {
                giri_bounded_copy(out->primary_name, sizeof(out->primary_name), de->d_name);
            }
        }
        out->device_count += 1U;
    }
    closedir(dp);

    out->available = (out->device_count > 0U);
    return GIRI_SYS_OK;
}

/* Explicit user-initiated recording state file reader (zero covert recording). */
giri_sys_status_t giri_sys_query_recording_state(
    const char *state_file_override,
    giri_sys_recording_t *out
) {
    char path_buf[PATH_MAX];
    const char *path = state_file_override;
    struct stat st;
    FILE *fp;
    char line[256];
    uint32_t pid = 0U;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (!path || path[0] == '\0') {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        int w;
        if (!rt || rt[0] == '\0') {
            return GIRI_SYS_ERR_UNAVAILABLE;
        }
        w = snprintf(path_buf, sizeof(path_buf), "%s/giri-recording.state", rt);
        if (w <= 0 || (size_t)w >= sizeof(path_buf)) {
            return GIRI_SYS_ERR_INVALID_ARG;
        }
        path = path_buf;
    }

    {
        int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            return GIRI_SYS_OK; /* Missing, symlink, or unreadable -> not recording */
        }
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            close(fd);
            return GIRI_SYS_OK;
        }
        fp = fdopen(fd, "r");
        if (!fp) {
            close(fd);
            return GIRI_SYS_OK;
        }
    }
    while (fgets(line, sizeof(line), fp)) {
        trim_line(line);
        if (strncmp(line, "pid=", 4U) == 0) {
            unsigned long v = strtoul(line + 4U, NULL, 10);
            if (v > 1UL && v <= 4194304UL) {
                pid = (uint32_t)v;
            }
        } else if (strncmp(line, "app=", 4U) == 0) {
            giri_bounded_copy(out->app_name, sizeof(out->app_name), line + 4U);
        } else if (strncmp(line, "started=", 8U) == 0) {
            giri_bounded_copy(out->started_at, sizeof(out->started_at), line + 8U);
        }
    }
    fclose(fp);

    if (pid > 1U) {
#if defined(__linux__) || defined(__unix__)
        if (kill((pid_t)pid, 0) == 0) {
            out->active = true;
            out->pid = pid;
            if (out->app_name[0] == '\0') {
                giri_bounded_copy(out->app_name, sizeof(out->app_name), "Screen Recorder");
            }
        }
#else
        out->active = true;
        out->pid = pid;
#endif
    }
    return GIRI_SYS_OK;
}

giri_sys_status_t giri_sys_query_privacy_activity(giri_sys_privacy_activity_t *out) {
    giri_sys_recording_t rec;
    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    memset(&rec, 0, sizeof(rec));
    if (giri_sys_query_recording_state(NULL, &rec) == GIRI_SYS_OK && rec.active) {
        out->recording_active = true;
    }
#ifdef __linux__
    {
        DIR *proc_dir = opendir("/proc");
        if (proc_dir) {
            struct dirent *de;
            while ((de = readdir(proc_dir)) != NULL && (!out->mic_in_use || !out->cam_in_use)) {
                if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
                char fd_dir_path[280];
                int fw = snprintf(fd_dir_path, sizeof(fd_dir_path), "/proc/%s/fd", de->d_name);
                if (fw <= 0 || (size_t)fw >= sizeof(fd_dir_path)) continue;
                DIR *fd_dir = opendir(fd_dir_path);
                if (!fd_dir) continue;
                struct dirent *fe;
                while ((fe = readdir(fd_dir)) != NULL) {
                    if (fe->d_name[0] == '.') continue;
                    char link_path[544];
                    char target[256];
                    int lw = snprintf(link_path, sizeof(link_path), "%s/%s", fd_dir_path, fe->d_name);
                    if (lw <= 0 || (size_t)lw >= sizeof(link_path)) continue;
                    ssize_t n = readlink(link_path, target, sizeof(target) - 1U);
                    if (n <= 0) continue;
                    target[n] = '\0';
                    if (!out->cam_in_use && strncmp(target, "/dev/video", 10U) == 0) {
                        out->cam_in_use = true;
                        char comm_path[280];
                        int cw = snprintf(comm_path, sizeof(comm_path), "/proc/%s/comm", de->d_name);
                        if (cw > 0 && (size_t)cw < sizeof(comm_path)) {
                            FILE *cf = fopen(comm_path, "r");
                            if (cf) {
                                if (fgets(out->cam_proc, (int)sizeof(out->cam_proc), cf)) trim_line(out->cam_proc);
                                fclose(cf);
                            }
                        }
                    } else if (!out->mic_in_use && strncmp(target, "/dev/snd/pcm", 12U) == 0 && target[n - 1] == 'c') {
                        out->mic_in_use = true;
                        char comm_path[280];
                        int cw = snprintf(comm_path, sizeof(comm_path), "/proc/%s/comm", de->d_name);
                        if (cw > 0 && (size_t)cw < sizeof(comm_path)) {
                            FILE *cf = fopen(comm_path, "r");
                            if (cf) {
                                if (fgets(out->mic_proc, (int)sizeof(out->mic_proc), cf)) trim_line(out->mic_proc);
                                fclose(cf);
                            }
                        }
                    }
                }
                closedir(fd_dir);
            }
            closedir(proc_dir);
        }
    }
#endif
    return GIRI_SYS_OK;
}
