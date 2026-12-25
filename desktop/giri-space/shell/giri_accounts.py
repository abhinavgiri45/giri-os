#!/usr/bin/env python3
"""
Giri Space — Genuine Linux Multi-User Account Discovery & Session Switching
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Discovers real local human user accounts via POSIX pwd / login.defs and
queries live systemd-logind sessions via `loginctl`. Never fabricates users,
never reads/exposes password hashes, and never switches accounts without
genuine PAM authentication via LightDM (`dm-tool`) or existing locked sessions.
"""

import getpass
import os
import re
import shutil
import subprocess
import sys

_NOLOGIN_SHELLS = {
    "/usr/sbin/nologin",
    "/sbin/nologin",
    "/bin/false",
    "/usr/bin/false",
    "/bin/sync",
    "/sbin/halt",
    "/sbin/shutdown",
}

_SAFE_USER_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,31}\$?$")


def _run_cmd(argv, timeout=1.0):
    if not argv or not shutil.which(argv[0]):
        return False, "", "command_not_found"
    try:
        res = subprocess.run(
            argv,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=timeout,
            check=False,
        )
        return res.returncode == 0, res.stdout.strip(), res.stderr.strip()
    except (OSError, subprocess.SubprocessError) as exc:
        return False, "", str(exc)


def read_uid_bounds(login_defs_path="/etc/login.defs"):
    """Reads UID_MIN and UID_MAX from /etc/login.defs with standard Debian defaults."""
    uid_min, uid_max = 1000, 60000
    if not os.path.isfile(login_defs_path):
        return uid_min, uid_max
    try:
        with open(login_defs_path, "r", encoding="utf-8", errors="ignore") as f:
            for raw in f:
                line = raw.strip()
                if not line or line.startswith("#"):
                    continue
                parts = line.split()
                if len(parts) >= 2 and parts[1].isdigit():
                    if parts[0] == "UID_MIN":
                        uid_min = int(parts[1])
                    elif parts[0] == "UID_MAX":
                        uid_max = int(parts[1])
    except OSError:
        pass
    return uid_min, uid_max


def _parse_loginctl_sessions(raw_output):
    """Parses `loginctl list-sessions --no-legend` output into sanitized session dicts."""
    sessions = []
    for line in (raw_output or "").splitlines():
        parts = line.split()
        if len(parts) < 3:
            continue
        sid, uid_str, user = parts[0], parts[1], parts[2]
        seat = parts[3] if len(parts) >= 4 else ""
        tty = parts[4] if len(parts) >= 5 else ""
        sessions.append(
            {
                "session_id": sid,
                "uid": int(uid_str) if uid_str.isdigit() else -1,
                "username": user,
                "seat": seat,
                "tty": tty,
            }
        )
    return sessions


def list_active_sessions():
    """Returns (available: bool, sessions: list[dict]) from systemd-logind."""
    if not sys.platform.startswith("linux") or not shutil.which("loginctl"):
        return False, []
    ok, out, _ = _run_cmd(["loginctl", "list-sessions", "--no-legend"], timeout=1.0)
    if not ok:
        return False, []
    return True, _parse_loginctl_sessions(out)


def _find_user_avatar(username, home_dir):
    candidates = []
    if home_dir:
        candidates.extend([
            os.path.join(home_dir, ".face"),
            os.path.join(home_dir, ".face.icon"),
        ])
    if username and _SAFE_USER_RE.match(username):
        candidates.append(f"/var/lib/AccountsService/icons/{username}")
    for path in candidates:
        if path and os.path.isfile(path) and os.access(path, os.R_OK):
            return path
    return None


def _check_account_locked(username):
    """Returns True/False if lock status is safely observable without reading hashes, else None."""
    if not sys.platform.startswith("linux") or not username or not _SAFE_USER_RE.match(username):
        return None
    if shutil.which("passwd"):
        ok, out, _ = _run_cmd(["passwd", "-S", username], timeout=0.6)
        if ok and out:
            parts = out.split()
            if len(parts) >= 2:
                code = parts[1].upper()
                if code == "L":
                    return True
                if code in ("P", "NP"):
                    return False
    return None


def build_account_entry(pw_name, pw_uid, pw_gecos, pw_dir, pw_shell, current_user, sessions, uid_min=1000, uid_max=60000):
    """Filters and sanitizes one POSIX passwd entry into a public account dict or None."""
    if not pw_name or not _SAFE_USER_RE.match(pw_name):
        return None
    if pw_uid < uid_min or pw_uid > uid_max:
        return None
    if pw_shell in _NOLOGIN_SHELLS:
        return None
    display_name = (pw_gecos or "").split(",", 1)[0].strip() or pw_name
    user_sessions = [s for s in (sessions or []) if s.get("username") == pw_name]
    return {
        "username": pw_name,
        "display_name": display_name,
        "uid": int(pw_uid),
        "home": pw_dir or "",
        "shell": pw_shell or "",
        "is_current": pw_name == current_user,
        "locked": None,
        "active_sessions": user_sessions,
        "session_count": len(user_sessions),
        "avatar_path": _find_user_avatar(pw_name, pw_dir or ""),
    }


def discover_accounts():
    """Discovers real local human Linux user accounts. Never fabricates accounts off Linux."""
    if not sys.platform.startswith("linux"):
        return {
            "available": False,
            "switching_available": False,
            "reason": "Multi-user POSIX account discovery requires Linux (logind/pwd).",
            "current_user": getpass.getuser() or "",
            "accounts": [],
        }

    try:
        import pwd
    except ImportError:
        return {
            "available": False,
            "switching_available": False,
            "reason": "POSIX pwd module unavailable.",
            "current_user": getpass.getuser() or "",
            "accounts": [],
        }

    uid_min, uid_max = read_uid_bounds()
    try:
        current_user = pwd.getpwuid(os.getuid()).pw_name
    except Exception:
        current_user = getpass.getuser() or ""

    logind_ok, sessions = list_active_sessions()
    accounts = []
    seen = set()
    try:
        for pw in pwd.getpwall():
            if pw.pw_name in seen:
                continue
            entry = build_account_entry(
                pw.pw_name,
                pw.pw_uid,
                pw.pw_gecos,
                pw.pw_dir,
                pw.pw_shell,
                current_user,
                sessions,
                uid_min=uid_min,
                uid_max=uid_max,
            )
            if entry is not None:
                entry["locked"] = _check_account_locked(pw.pw_name)
                seen.add(pw.pw_name)
                accounts.append(entry)
    except Exception as exc:
        return {
            "available": False,
            "switching_available": False,
            "reason": f"Failed to read local accounts: {exc}",
            "current_user": current_user,
            "accounts": [],
        }

    accounts.sort(key=lambda a: (0 if a["is_current"] else 1, a["display_name"].lower()))
    switching_ok = bool(shutil.which("dm-tool") or logind_ok)
    return {
        "available": True,
        "switching_available": switching_ok,
        "reason": "" if switching_ok else "Neither dm-tool (LightDM) nor loginctl is available.",
        "current_user": current_user,
        "accounts": accounts,
    }


def switch_to_account(target_username, lock_current_fn=None, accounts_snapshot=None):
    """Switches safely to another real Linux user account without bypassing PAM authentication.

    1. Validates target account is real and not locked/disabled.
    2. Locks the current session first via lock_current_fn() so returning requires authentication.
    3. Activates target's existing logind session if present, else requests LightDM dm-tool switch.
    Returns (ok: bool, message: str).
    """
    uname = str(target_username or "").strip()
    if not uname or not _SAFE_USER_RE.match(uname):
        return False, "Invalid account identifier."

    if not sys.platform.startswith("linux"):
        return False, "Account switching is only supported on a live Linux session (LightDM / logind)."

    info = accounts_snapshot if accounts_snapshot is not None else discover_accounts()
    if not info.get("available"):
        return False, info.get("reason") or "Account discovery unavailable."

    target = next((a for a in info.get("accounts", []) if a.get("username") == uname), None)
    if target is None:
        return False, f"Account '{uname}' was not found among eligible local users."
    if target.get("locked") is True:
        return False, f"Account '{uname}' is currently locked or disabled."
    if target.get("is_current"):
        if lock_current_fn is not None:
            try:
                lock_res = lock_current_fn()
            except Exception:
                return False, "Refused to report lock engaged because locking the current session failed."
            if lock_res is False:
                return False, "Refused to report lock engaged because giri-lock returned failure."
        return True, "Current session retained; lock engaged."

    # Always protect the current session before switching away.
    if lock_current_fn is not None:
        try:
            lock_res = lock_current_fn()
        except Exception:
            return False, "Refused to switch away because locking the current session failed."
        if lock_res is False:
            return False, "Refused to switch away because giri-lock returned failure."

    # Prefer activating an existing seat session (stays behind its own lock).
    existing_sessions = target.get("active_sessions") or []
    if existing_sessions and shutil.which("loginctl"):
        sid = str(existing_sessions[0].get("session_id", "")).strip()
        if sid and re.match(r"^[A-Za-z0-9._-]+$", sid):
            ok, _, err = _run_cmd(["loginctl", "activate", sid], timeout=1.5)
            if ok:
                return True, f"Activated session {sid} for {uname}."
            # Fall through to dm-tool if loginctl activate failed

    if shutil.which("dm-tool"):
        ok, _, err = _run_cmd(["dm-tool", "switch-to-user", uname], timeout=1.5)
        if ok:
            return True, f"Switched to {uname} via LightDM."
        ok_g, _, err_g = _run_cmd(["dm-tool", "switch-to-greeter"], timeout=1.5)
        if ok_g:
            return True, "Opened LightDM greeter for authenticated sign-in."
        return False, f"LightDM switch failed: {err or err_g or 'unknown error'}"

    return False, "No supported session switcher (dm-tool or loginctl) is installed."


if __name__ == "__main__":
    import json

    print(json.dumps(discover_accounts(), indent=2))
