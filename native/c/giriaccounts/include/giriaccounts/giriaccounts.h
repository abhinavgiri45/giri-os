#ifndef GIRIACCOUNTS_GIRIACCOUNTS_H
#define GIRIACCOUNTS_GIRIACCOUNTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define GIRI_ACCOUNTS_API __attribute__((visibility("default")))
#else
#  define GIRI_ACCOUNTS_API
#endif

#define GIRI_ACCOUNTS_MAX_USERS    32U
#define GIRI_ACCOUNTS_MAX_SESSIONS 64U

typedef enum giri_accounts_status {
    GIRI_ACCOUNTS_OK = 0,
    GIRI_ACCOUNTS_ERR_INVALID_ARG = -1,
    GIRI_ACCOUNTS_ERR_UNAVAILABLE = -2,
    GIRI_ACCOUNTS_ERR_NOT_FOUND = -3,
    GIRI_ACCOUNTS_ERR_LOCKED = -4,
    GIRI_ACCOUNTS_ERR_IO = -5
} giri_accounts_status_t;

typedef struct giri_account_entry {
    char username[64];
    char display_name[128];
    uint32_t uid;
    char home[256];
    char shell[128];
    char avatar_path[256];
    bool is_current;
    bool locked_known;
    bool locked;
    uint32_t session_count;
} giri_account_entry_t;

typedef struct giri_session_entry {
    char session_id[64];
    char username[64];
    char seat[32];
    char tty[32];
    int64_t uid;
} giri_session_entry_t;

typedef struct giri_accounts_list {
    bool available;
    bool switching_available;
    size_t count;
    giri_account_entry_t entries[GIRI_ACCOUNTS_MAX_USERS];
} giri_accounts_list_t;

typedef enum giri_switch_action {
    GIRI_SWITCH_DENY = 0,
    GIRI_SWITCH_LOCK_CURRENT = 1,
    GIRI_SWITCH_ACTIVATE_SESSION = 2,
    GIRI_SWITCH_DM_TOOL_USER = 3,
    GIRI_SWITCH_DM_TOOL_GREETER = 4
} giri_switch_action_t;

typedef struct giri_switch_plan {
    giri_switch_action_t action;
    bool lock_current_first;
    char target_username[64];
    char target_session_id[64];
    char reason[128];
} giri_switch_plan_t;

/* Reads UID_MIN and UID_MAX from login.defs (defaults: 1000..60000). */
GIRI_ACCOUNTS_API giri_accounts_status_t giri_accounts_read_uid_bounds(
    const char *login_defs_path,
    uint32_t *uid_min_out,
    uint32_t *uid_max_out
);

/* Validates POSIX account name safety (prevents shell/path injection). */
GIRI_ACCOUNTS_API bool giri_accounts_is_safe_username(const char *username);

/* Returns false for known non-interactive/nologin shells. */
GIRI_ACCOUNTS_API bool giri_accounts_is_login_shell(const char *shell);

/* Parses `loginctl list-sessions --no-legend` output into sanitized entries. */
GIRI_ACCOUNTS_API giri_accounts_status_t giri_accounts_parse_loginctl(
    const char *text,
    giri_session_entry_t *out_sessions,
    size_t max_sessions,
    size_t *out_count
);

/*
 * Discovers real local interactive human accounts via POSIX getpwall().
 * NEVER reads /etc/shadow or exposes password hashes.
 * Returns GIRI_ACCOUNTS_ERR_UNAVAILABLE off Linux/POSIX.
 */
GIRI_ACCOUNTS_API giri_accounts_status_t giri_accounts_discover(
    const char *login_defs_path,
    giri_accounts_list_t *out
);

/*
 * Computes a fail-closed, lock-first session switching plan without bypassing PAM.
 * Refuses invalid, unknown, or locked accounts.
 */
GIRI_ACCOUNTS_API giri_accounts_status_t giri_accounts_build_switch_plan(
    const giri_accounts_list_t *list,
    const giri_session_entry_t *sessions,
    size_t session_count,
    const char *target_username,
    giri_switch_plan_t *out_plan
);

#ifdef __cplusplus
}
#endif

#endif /* GIRIACCOUNTS_GIRIACCOUNTS_H */
