#include "giriaccounts/giriaccounts.h"
#include "giri_bounded_copy.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#  include <pwd.h>
#  include <unistd.h>
#endif

static bool is_safe_ident_char(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.';
}

bool giri_accounts_is_safe_username(const char *username) {
    size_t len;
    size_t i;
    unsigned char first;

    if (!username || username[0] == '\0') {
        return false;
    }
    len = strlen(username);
    if (len > 32U) {
        return false;
    }
    first = (unsigned char)username[0];
    if (!((first >= 'a' && first <= 'z') || first == '_')) {
        return false;
    }
    for (i = 1U; i < len; ++i) {
        unsigned char c = (unsigned char)username[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool giri_accounts_is_login_shell(const char *shell) {
    static const char *const k_nologin[] = {
        "/usr/sbin/nologin",
        "/sbin/nologin",
        "/bin/false",
        "/usr/bin/false",
        "/bin/sync",
        "/sbin/halt",
        "/sbin/shutdown"
    };
    size_t i;

    if (!shell || shell[0] == '\0') {
        return false;
    }
    for (i = 0U; i < (sizeof(k_nologin) / sizeof(k_nologin[0])); ++i) {
        if (strcmp(shell, k_nologin[i]) == 0) {
            return false;
        }
    }
    return true;
}

giri_accounts_status_t giri_accounts_read_uid_bounds(
    const char *login_defs_path,
    uint32_t *uid_min_out,
    uint32_t *uid_max_out
) {
    const char *path = login_defs_path ? login_defs_path : "/etc/login.defs";
    uint32_t uid_min = 1000U;
    uint32_t uid_max = 60000U;
    FILE *fp;
    char line[256];

    if (!uid_min_out || !uid_max_out) {
        return GIRI_ACCOUNTS_ERR_INVALID_ARG;
    }

    fp = fopen(path, "r");
    if (fp) {
        while (fgets(line, (int)sizeof(line), fp) != NULL) {
            char key[64];
            unsigned long val = 0UL;
            const char *p = line;

            while (*p == ' ' || *p == '\t') {
                ++p;
            }
            if (*p == '\0' || *p == '#' || *p == '\n') {
                continue;
            }
            if (sscanf(p, "%63s %lu", key, &val) == 2) {
                if (strcmp(key, "UID_MIN") == 0 && val <= 0xFFFFFFFFUL) {
                    uid_min = (uint32_t)val;
                } else if (strcmp(key, "UID_MAX") == 0 && val <= 0xFFFFFFFFUL) {
                    uid_max = (uint32_t)val;
                }
            }
        }
        fclose(fp);
    }

    if (uid_max < uid_min) {
        uid_min = 1000U;
        uid_max = 60000U;
    }
    *uid_min_out = uid_min;
    *uid_max_out = uid_max;
    return GIRI_ACCOUNTS_OK;
}

giri_accounts_status_t giri_accounts_parse_loginctl(
    const char *text,
    giri_session_entry_t *out_sessions,
    size_t max_sessions,
    size_t *out_count
) {
    const char *cursor;
    size_t count = 0U;

    if (!out_count || (max_sessions > 0U && !out_sessions)) {
        return GIRI_ACCOUNTS_ERR_INVALID_ARG;
    }
    *out_count = 0U;
    if (!text) {
        return GIRI_ACCOUNTS_OK;
    }

    cursor = text;
    while (*cursor != '\0' && count < max_sessions) {
        char line[256];
        size_t len = 0U;
        char sid[64] = {0};
        char uid_buf[32] = {0};
        char user[64] = {0};
        char seat[32] = {0};
        char tty[32] = {0};
        int n;

        while (*cursor != '\0' && *cursor != '\n' && len + 1U < sizeof(line)) {
            line[len++] = *cursor++;
        }
        while (*cursor != '\0' && *cursor != '\n') {
            ++cursor;
        }
        if (*cursor == '\n') {
            ++cursor;
        }
        line[len] = '\0';

        n = sscanf(line, "%63s %31s %63s %31s %31s", sid, uid_buf, user, seat, tty);
        if (n >= 3) {
            char *endp = NULL;
            long parsed_uid = strtol(uid_buf, &endp, 10);
            giri_session_entry_t *ent = &out_sessions[count];

            memset(ent, 0, sizeof(*ent));
            giri_bounded_copy(ent->session_id, sizeof(ent->session_id), sid);
            giri_bounded_copy(ent->username, sizeof(ent->username), user);
            if (n >= 4) {
                giri_bounded_copy(ent->seat, sizeof(ent->seat), seat);
            }
            if (n >= 5) {
                giri_bounded_copy(ent->tty, sizeof(ent->tty), tty);
            }
            ent->uid = (endp && *endp == '\0' && parsed_uid >= 0L) ? (int64_t)parsed_uid : -1;
            ++count;
        }
    }

    *out_count = count;
    return GIRI_ACCOUNTS_OK;
}

#if defined(__linux__)
static void extract_display_name(const char *gecos, const char *fallback, char *out, size_t out_sz) {
    const char *comma;
    size_t n;

    if (!gecos || gecos[0] == '\0') {
        giri_bounded_copy(out, out_sz, fallback);
        return;
    }
    comma = strchr(gecos, ',');
    n = comma ? (size_t)(comma - gecos) : strlen(gecos);
    while (n > 0U && isspace((unsigned char)gecos[n - 1U])) {
        --n;
    }
    if (n == 0U) {
        giri_bounded_copy(out, out_sz, fallback);
        return;
    }
    if (n >= out_sz) {
        n = out_sz - 1U;
    }
    memcpy(out, gecos, n);
    out[n] = '\0';
}

static void find_avatar_path(const char *username, const char *home_dir, char *out, size_t out_sz) {
    char cand[512];

    if (!out || out_sz == 0U) {
        return;
    }
    out[0] = '\0';
    if (home_dir && home_dir[0] != '\0') {
        int written = snprintf(cand, sizeof(cand), "%s/.face", home_dir);
        if (written > 0 && (size_t)written < sizeof(cand) && access(cand, R_OK) == 0) {
            giri_bounded_copy(out, out_sz, cand);
            return;
        }
        written = snprintf(cand, sizeof(cand), "%s/.face.icon", home_dir);
        if (written > 0 && (size_t)written < sizeof(cand) && access(cand, R_OK) == 0) {
            giri_bounded_copy(out, out_sz, cand);
            return;
        }
    }
    if (username && giri_accounts_is_safe_username(username)) {
        int written = snprintf(cand, sizeof(cand), "/var/lib/AccountsService/icons/%s", username);
        if (written > 0 && (size_t)written < sizeof(cand) && access(cand, R_OK) == 0) {
            giri_bounded_copy(out, out_sz, cand);
        }
    }
}
#endif

giri_accounts_status_t giri_accounts_discover(
    const char *login_defs_path,
    giri_accounts_list_t *out
) {
    if (!out) {
        return GIRI_ACCOUNTS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

#if !defined(__linux__)
    (void)login_defs_path;
    return GIRI_ACCOUNTS_ERR_UNAVAILABLE;
#else
    uint32_t uid_min = 1000U;
    uint32_t uid_max = 60000U;
    uid_t cur_uid = getuid();
    struct passwd *pw;

    (void)giri_accounts_read_uid_bounds(login_defs_path, &uid_min, &uid_max);

    setpwent();
    while ((pw = getpwent()) != NULL && out->count < GIRI_ACCOUNTS_MAX_USERS) {
        uint32_t u = (uint32_t)pw->pw_uid;
        bool duplicate = false;
        size_t i;
        giri_account_entry_t *ent;

        if (!pw->pw_name || !giri_accounts_is_safe_username(pw->pw_name)) {
            continue;
        }
        if (u < uid_min || u > uid_max) {
            continue;
        }
        if (!giri_accounts_is_login_shell(pw->pw_shell)) {
            continue;
        }
        for (i = 0U; i < out->count; ++i) {
            if (strcmp(out->entries[i].username, pw->pw_name) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            continue;
        }

        ent = &out->entries[out->count];
        memset(ent, 0, sizeof(*ent));
        giri_bounded_copy(ent->username, sizeof(ent->username), pw->pw_name);
        extract_display_name(pw->pw_gecos, pw->pw_name, ent->display_name, sizeof(ent->display_name));
        ent->uid = u;
        giri_bounded_copy(ent->home, sizeof(ent->home), pw->pw_dir ? pw->pw_dir : "");
        giri_bounded_copy(ent->shell, sizeof(ent->shell), pw->pw_shell ? pw->pw_shell : "");
        find_avatar_path(pw->pw_name, pw->pw_dir, ent->avatar_path, sizeof(ent->avatar_path));
        ent->is_current = (pw->pw_uid == cur_uid);
        ent->locked_known = false;
        ent->locked = false;
        ++out->count;
    }
    endpwent();

    out->available = true;
    out->switching_available = (access("/usr/bin/dm-tool", X_OK) == 0) ||
                               (access("/usr/bin/loginctl", X_OK) == 0) ||
                               (access("/bin/loginctl", X_OK) == 0);
    return GIRI_ACCOUNTS_OK;
#endif
}

static bool is_safe_session_id(const char *sid) {
    size_t i;

    if (!sid || sid[0] == '\0' || strlen(sid) > 63U) {
        return false;
    }
    for (i = 0U; sid[i] != '\0'; ++i) {
        if (!is_safe_ident_char((unsigned char)sid[i])) {
            return false;
        }
    }
    return true;
}

giri_accounts_status_t giri_accounts_build_switch_plan(
    const giri_accounts_list_t *list,
    const giri_session_entry_t *sessions,
    size_t session_count,
    const char *target_username,
    giri_switch_plan_t *out_plan
) {
    size_t i;
    const giri_account_entry_t *target = NULL;

    if (!list || !out_plan || !target_username || (session_count > 0U && !sessions)) {
        return GIRI_ACCOUNTS_ERR_INVALID_ARG;
    }
    memset(out_plan, 0, sizeof(*out_plan));
    out_plan->action = GIRI_SWITCH_DENY;

    if (!giri_accounts_is_safe_username(target_username)) {
        giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Invalid account identifier.");
        return GIRI_ACCOUNTS_ERR_INVALID_ARG;
    }
    if (!list->available) {
        giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Account discovery unavailable.");
        return GIRI_ACCOUNTS_ERR_UNAVAILABLE;
    }

    for (i = 0U; i < list->count; ++i) {
        if (strcmp(list->entries[i].username, target_username) == 0) {
            target = &list->entries[i];
            break;
        }
    }
    if (!target) {
        giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Target account not found.");
        return GIRI_ACCOUNTS_ERR_NOT_FOUND;
    }
    if (target->locked_known && target->locked) {
        giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Target account is locked or disabled.");
        return GIRI_ACCOUNTS_ERR_LOCKED;
    }

    giri_bounded_copy(out_plan->target_username, sizeof(out_plan->target_username), target->username);
    out_plan->lock_current_first = true;

    if (target->is_current) {
        out_plan->action = GIRI_SWITCH_LOCK_CURRENT;
        giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Current session retained; engage lock.");
        return GIRI_ACCOUNTS_OK;
    }

    if (sessions) {
        for (i = 0U; i < session_count; ++i) {
            if (strcmp(sessions[i].username, target->username) == 0 &&
                is_safe_session_id(sessions[i].session_id)) {
                out_plan->action = GIRI_SWITCH_ACTIVATE_SESSION;
                giri_bounded_copy(out_plan->target_session_id, sizeof(out_plan->target_session_id), sessions[i].session_id);
                giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Lock current session, then activate existing session.");
                return GIRI_ACCOUNTS_OK;
            }
        }
    }

    out_plan->action = GIRI_SWITCH_DM_TOOL_USER;
    giri_bounded_copy(out_plan->reason, sizeof(out_plan->reason), "Lock current session, then switch via LightDM PAM.");
    return GIRI_ACCOUNTS_OK;
}
