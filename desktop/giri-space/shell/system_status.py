#!/usr/bin/env python3
"""
Giri Space — Real System Status, Controls & XDG Application Discovery
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Provides real, non-fabricated runtime telemetry, system controls, and
XDG .desktop application discovery with safe subprocess execution
(shell=False) and explicit availability reporting.
"""

import glob
import os
import re
import shlex
import shutil
import subprocess
import sys

try:
    import psutil
except ImportError:
    psutil = None

_FIELD_CODE_RE = re.compile(r"%[a-zA-Z%]")

_CATEGORY_MAP = {
    "system": "System",
    "utility": "System",
    "core": "System",
    "development": "Dev",
    "ide": "Dev",
    "programming": "Dev",
    "audiovideo": "Media",
    "audio": "Media",
    "video": "Media",
    "graphics": "Media",
    "game": "Media",
    "network": "Media",
    "webbrowser": "Media",
    "settings": "Settings",
    "desktopsettings": "Settings",
    "hardware": "Settings",
    "package": "System",
    "office": "Office",
}

_PREV_CPU_SAMPLE = None


def _run_cmd(argv, timeout=0.6):
    """Runs an executable safely without a shell. Returns (ok, stdout, stderr)."""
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


def get_cpu_percent():
    """Returns real CPU utilization percentage (0.0-100.0), or None if unavailable."""
    global _PREV_CPU_SAMPLE
    if psutil is not None:
        try:
            return float(psutil.cpu_percent(interval=None))
        except Exception:
            pass

    proc_stat = "/proc/stat"
    if not os.path.isfile(proc_stat):
        return None
    try:
        with open(proc_stat, "r", encoding="utf-8") as f:
            first = f.readline().strip()
        parts = first.split()
        if len(parts) < 5 or parts[0] != "cpu":
            return None
        nums = [int(x) for x in parts[1:]]
        idle = nums[3] + (nums[4] if len(nums) > 4 else 0)
        total = sum(nums)
        prev = _PREV_CPU_SAMPLE
        _PREV_CPU_SAMPLE = (total, idle)
        if prev is None:
            return None
        dt = total - prev[0]
        di = idle - prev[1]
        if dt <= 0:
            return None
        return max(0.0, min(100.0, 100.0 * (dt - di) / dt))
    except Exception:
        return None


def get_ram_usage():
    """Returns (used_mb, total_mb, percent) from real memory stats, or None."""
    if psutil is not None:
        try:
            vm = psutil.virtual_memory()
            used_mb = int(round((vm.total - vm.available) / (1024 * 1024)))
            total_mb = int(round(vm.total / (1024 * 1024)))
            return used_mb, total_mb, float(vm.percent)
        except Exception:
            pass

    meminfo = "/proc/meminfo"
    if not os.path.isfile(meminfo):
        return None
    try:
        vals = {}
        with open(meminfo, "r", encoding="utf-8") as f:
            for line in f:
                if ":" not in line:
                    continue
                k, v = line.split(":", 1)
                tok = v.strip().split()
                if tok and tok[0].isdigit():
                    vals[k.strip()] = int(tok[0])
        total_kib = vals.get("MemTotal")
        avail_kib = vals.get("MemAvailable")
        if total_kib is None or avail_kib is None or total_kib <= 0:
            return None
        used_kib = max(0, total_kib - avail_kib)
        used_mb = int(round(used_kib / 1024.0))
        total_mb = int(round(total_kib / 1024.0))
        pct = 100.0 * used_kib / total_kib
        return used_mb, total_mb, pct
    except Exception:
        return None


def get_battery_status():
    """Returns {'available': True, 'percent': int, 'status': str} or {'available': False}."""
    base = "/sys/class/power_supply"
    if not os.path.isdir(base):
        return {"available": False, "percent": None, "status": "unavailable"}
    try:
        for entry in sorted(os.listdir(base)):
            if not entry.upper().startswith("BAT"):
                continue
            pdir = os.path.join(base, entry)
            cap_file = os.path.join(pdir, "capacity")
            st_file = os.path.join(pdir, "status")
            if not os.path.isfile(cap_file):
                continue
            with open(cap_file, "r", encoding="utf-8") as f:
                pct = int(f.read().strip())
            status = "Unknown"
            if os.path.isfile(st_file):
                with open(st_file, "r", encoding="utf-8") as f:
                    status = f.read().strip()
            return {"available": True, "percent": max(0, min(100, pct)), "status": status}
    except Exception:
        pass
    return {"available": False, "percent": None, "status": "unavailable"}


def _probe_cellular_generation():
    """Reads genuine cellular radio generation via ModemManager (mmcli). Never guesses 5G."""
    if not shutil.which("mmcli"):
        return None
    ok, out, _ = _run_cmd(["mmcli", "-m", "any"], timeout=1.0)
    if not ok or not out:
        return None
    m = re.search(r"access tech\s*:\s*([^\n]+)", out, flags=re.IGNORECASE)
    if not m:
        return None
    tech = m.group(1).strip().lower()
    if "5gnr" in tech or re.search(r"\b5g\b", tech):
        return "5G"
    if "lte" in tech or "4g" in tech:
        return "4G"
    if any(tok in tech for tok in ("umts", "hspa", "hsdpa", "hsupa", "3g", "evdo")):
        return "3G"
    if any(tok in tech for tok in ("gsm", "edge", "gprs", "2g", "cdma")):
        return "2G"
    return None


def get_network_status():
    """Queries NetworkManager via nmcli. Returns honest dict without fabricated state or fake 5G."""
    if not shutil.which("nmcli"):
        return {
            "available": False,
            "connected": False,
            "kind": "unavailable",
            "name": "Unavailable",
            "wifi_enabled": None,
            "generation": None,
        }
    ok_r, out_r, _ = _run_cmd(["nmcli", "radio", "wifi"])
    wifi_enabled = None
    if ok_r:
        low = out_r.lower()
        if "enabled" in low:
            wifi_enabled = True
        elif "disabled" in low:
            wifi_enabled = False

    ok_d, out_d, _ = _run_cmd(["nmcli", "-t", "-f", "TYPE,STATE,CONNECTION", "dev"])
    if not ok_d:
        return {
            "available": False,
            "connected": False,
            "kind": "unavailable",
            "name": "Unavailable",
            "wifi_enabled": wifi_enabled,
            "generation": None,
        }

    for line in out_d.splitlines():
        parts = line.split(":", 2)
        if len(parts) < 3:
            continue
        dev_type, state, conn = parts[0].strip().lower(), parts[1].strip().lower(), parts[2].strip()
        if state == "connected":
            # Only cellular connections may query/report cellular generation (never treat Wi-Fi "5G" SSID as 5G).
            is_cell = dev_type in ("gsm", "cdma", "wwan", "cellular")
            norm_kind = "cellular" if is_cell else (dev_type or "network")
            generation = _probe_cellular_generation() if is_cell else None
            return {
                "available": True,
                "connected": True,
                "kind": norm_kind,
                "name": conn or norm_kind,
                "wifi_enabled": wifi_enabled,
                "generation": generation,
            }

    return {
        "available": True,
        "connected": False,
        "kind": "disconnected",
        "name": "Disconnected",
        "wifi_enabled": wifi_enabled,
        "generation": None,
    }


def set_wifi_enabled(enabled):
    """Enables or disables Wi-Fi radio via nmcli. Returns (ok, message)."""
    if not shutil.which("nmcli"):
        return False, "NetworkManager (nmcli) is unavailable"
    arg = "on" if enabled else "off"
    ok, _, err = _run_cmd(["nmcli", "radio", "wifi", arg], timeout=4.0)
    return ok, (f"Wi-Fi {arg}" if ok else (err or "Failed to toggle Wi-Fi"))


def get_audio_status():
    """Queries default sink volume/mute via wpctl (PipeWire), pactl (PulseAudio), or amixer (ALSA)."""
    if shutil.which("wpctl"):
        ok, out, _ = _run_cmd(["wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@"])
        if ok and "Volume:" in out:
            m = re.search(r"Volume:\s*([0-9]+(?:\.[0-9]+)?)", out)
            if m:
                vol = int(round(float(m.group(1)) * 100))
                muted = "[MUTED]" in out.upper()
                return {"available": True, "backend": "wpctl", "volume": max(0, min(150, vol)), "muted": muted}

    if shutil.which("pactl"):
        ok_v, out_v, _ = _run_cmd(["pactl", "get-sink-volume", "@DEFAULT_SINK@"])
        ok_m, out_m, _ = _run_cmd(["pactl", "get-sink-mute", "@DEFAULT_SINK@"])
        if ok_v:
            m = re.search(r"(\d+)%", out_v)
            if m:
                vol = int(m.group(1))
                muted = ok_m and ("yes" in out_m.lower())
                return {"available": True, "backend": "pactl", "volume": max(0, min(150, vol)), "muted": muted}

    if shutil.which("amixer"):
        ok_a, out_a, _ = _run_cmd(["amixer", "sget", "Master"])
        if ok_a and out_a:
            m = re.search(r"\[(\d{1,3})%\]", out_a)
            if m:
                vol = int(m.group(1))
                muted = "[off]" in out_a.lower()
                return {"available": True, "backend": "amixer", "volume": max(0, min(100, vol)), "muted": muted}

    return {"available": False, "backend": None, "volume": None, "muted": None}


def set_audio_volume(percent):
    """Sets default audio sink volume (0-100). Returns (ok, message)."""
    pct = max(0, min(100, int(percent)))
    if shutil.which("wpctl"):
        ok, _, err = _run_cmd(["wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", f"{pct}%"])
        return ok, (f"Volume {pct}%" if ok else (err or "Failed"))
    if shutil.which("pactl"):
        ok, _, err = _run_cmd(["pactl", "set-sink-volume", "@DEFAULT_SINK@", f"{pct}%"])
        return ok, (f"Volume {pct}%" if ok else (err or "Failed"))
    return False, "Audio service unavailable"


def toggle_audio_mute():
    """Toggles mute on default sink. Returns (ok, message)."""
    if shutil.which("wpctl"):
        ok, _, err = _run_cmd(["wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"])
        return ok, ("Mute toggled" if ok else (err or "Failed"))
    if shutil.which("pactl"):
        ok, _, err = _run_cmd(["pactl", "set-sink-mute", "@DEFAULT_SINK@", "toggle"])
        return ok, ("Mute toggled" if ok else (err or "Failed"))
    return False, "Audio service unavailable"


def get_bluetooth_status():
    """Queries BlueZ controller state via bluetoothctl."""
    if not shutil.which("bluetoothctl"):
        return {"available": False, "powered": None, "reason": "bluetoothctl unavailable"}
    ok, out, _ = _run_cmd(["bluetoothctl", "show"], timeout=2.0)
    if not ok or "No default controller" in out:
        return {"available": False, "powered": None, "reason": "No Bluetooth adapter"}
    powered = None
    for line in out.splitlines():
        if line.strip().startswith("Powered:"):
            powered = "yes" in line.lower()
            break
    if powered is None:
        return {"available": False, "powered": None, "reason": "Unknown controller state"}
    return {"available": True, "powered": powered, "reason": "ok"}


def set_bluetooth_enabled(enabled):
    """Powers Bluetooth controller on or off via bluetoothctl."""
    if not shutil.which("bluetoothctl"):
        return False, "bluetoothctl unavailable"
    arg = "on" if enabled else "off"
    ok, _, err = _run_cmd(["bluetoothctl", "power", arg], timeout=3.0)
    return ok, (f"Bluetooth {arg}" if ok else (err or "Failed to toggle Bluetooth"))


def get_brightness_status():
    """Reads display backlight brightness via brightnessctl or /sys/class/backlight."""
    if shutil.which("brightnessctl"):
        ok_c, out_c, _ = _run_cmd(["brightnessctl", "get"])
        ok_m, out_m, _ = _run_cmd(["brightnessctl", "max"])
        if ok_c and ok_m and out_c.isdigit() and out_m.isdigit() and int(out_m) > 0:
            pct = int(round(100.0 * int(out_c) / int(out_m)))
            return {"available": True, "backend": "brightnessctl", "percent": max(0, min(100, pct))}

    bl_root = "/sys/class/backlight"
    if os.path.isdir(bl_root):
        try:
            for dev in sorted(os.listdir(bl_root)):
                cur_p = os.path.join(bl_root, dev, "brightness")
                max_p = os.path.join(bl_root, dev, "max_brightness")
                if os.path.isfile(cur_p) and os.path.isfile(max_p):
                    with open(cur_p, "r", encoding="utf-8") as f:
                        cur = int(f.read().strip())
                    with open(max_p, "r", encoding="utf-8") as f:
                        mx = int(f.read().strip())
                    if mx > 0:
                        pct = int(round(100.0 * cur / mx))
                        return {"available": True, "backend": "sysfs", "percent": max(0, min(100, pct))}
        except Exception:
            pass
    return {"available": False, "backend": None, "percent": None}


def set_brightness_percent(percent):
    """Sets backlight brightness (5-100) via brightnessctl. Returns (ok, message)."""
    pct = max(5, min(100, int(percent)))
    if shutil.which("brightnessctl"):
        ok, _, err = _run_cmd(["brightnessctl", "set", f"{pct}%"])
        return ok, (f"Brightness {pct}%" if ok else (err or "Failed"))
    return False, "brightnessctl unavailable"


def get_dnd_status():
    """Queries Dunst Do Not Disturb status via dunstctl."""
    if not shutil.which("dunstctl"):
        return {"available": False, "paused": None}
    ok, out, _ = _run_cmd(["dunstctl", "is-paused"])
    if not ok:
        return {"available": False, "paused": None}
    return {"available": True, "paused": out.strip().lower() == "true"}


def get_notification_status():
    """
    Queries real Dunst notification queue state via dunstctl without fabricating counts.
    Only truly queued/waiting notifications count as unread (history is reported separately).
    """
    if not shutil.which("dunstctl"):
        return {"available": False, "paused": None, "displayed": 0, "waiting": 0, "unread": 0, "history": 0}
    ok_p, out_p, _ = _run_cmd(["dunstctl", "is-paused"])
    if not ok_p:
        return {"available": False, "paused": None, "displayed": 0, "waiting": 0, "unread": 0, "history": 0}
    paused = out_p.strip().lower() == "true"

    def _read_count(kind):
        ok_c, out_c, _ = _run_cmd(["dunstctl", "count", kind])
        if ok_c and out_c.strip().isdigit():
            return int(out_c.strip())
        return 0

    displayed = _read_count("displayed")
    waiting = _read_count("waiting")
    history = _read_count("history")
    return {
        "available": True,
        "paused": paused,
        "displayed": displayed,
        "waiting": waiting,
        "unread": waiting,
        "history": history,
    }


def pop_notification_history():
    """Reopens the most recent notification via dunstctl history-pop."""
    if not shutil.which("dunstctl"):
        return False, "dunstctl unavailable"
    ok, _, err = _run_cmd(["dunstctl", "history-pop"])
    return ok, ("Opened notification" if ok else (err or "Failed"))


def clear_notification_history():
    """Clears notification history via dunstctl history-clear."""
    if not shutil.which("dunstctl"):
        return False, "dunstctl unavailable"
    ok, _, err = _run_cmd(["dunstctl", "history-clear"])
    return ok, ("Cleared notifications" if ok else (err or "Failed"))


def set_dnd_enabled(paused):
    """Sets Dunst Do Not Disturb pause state via dunstctl."""
    if not shutil.which("dunstctl"):
        return False, "dunstctl unavailable"
    arg = "true" if paused else "false"
    ok, _, err = _run_cmd(["dunstctl", "set-paused", arg])
    return ok, (f"DND {'on' if paused else 'off'}" if ok else (err or "Failed"))


def parse_exec_argv(exec_line):
    """Safely tokenizes a .desktop Exec= line into argv without shell interpretation."""
    if not exec_line or not isinstance(exec_line, str):
        return []
    try:
        tokens = shlex.split(exec_line, posix=True)
    except ValueError:
        return []
    argv = []
    for tok in tokens:
        if _FIELD_CODE_RE.fullmatch(tok):
            continue
        cleaned = tok.replace("%%", "%")
        # Reject suspicious raw shell metacharacter tokens
        if cleaned in (";", "&&", "||", "|", ">", "<"):
            return []
        argv.append(cleaned)
    return argv


def _executable_exists(exe):
    if not exe:
        return False
    if os.path.isabs(exe):
        return os.path.isfile(exe) and os.access(exe, os.X_OK)
    return shutil.which(exe) is not None


def _map_category(raw_categories):
    if not raw_categories:
        return "Other"
    for item in raw_categories.split(";"):
        key = item.strip().lower()
        if key in _CATEGORY_MAP:
            return _CATEGORY_MAP[key]
    return "Other"


def parse_desktop_file(path, check_executable=True):
    """Parses a single XDG .desktop file. Returns entry dict or None if invalid/hidden/uninstalled."""
    if not os.path.isfile(path):
        return None
    fields = {}
    in_entry = False
    try:
        with open(path, "r", encoding="utf-8", errors="ignore") as f:
            for raw in f:
                line = raw.strip()
                if not line or line.startswith("#"):
                    continue
                if line.startswith("[") and line.endswith("]"):
                    if in_entry:
                        break
                    in_entry = line == "[Desktop Entry]"
                    continue
                if not in_entry or "=" not in line:
                    continue
                key, val = line.split("=", 1)
                key = key.strip()
                # Ignore localized overrides like Name[hi]= in favor of base key
                if "[" in key:
                    continue
                fields.setdefault(key, val.strip())
    except OSError:
        return None

    if fields.get("Type", "Application") != "Application":
        return None
    if fields.get("NoDisplay", "").lower() == "true":
        return None
    if fields.get("Hidden", "").lower() == "true":
        return None

    name = fields.get("Name", "").strip()
    exec_raw = fields.get("Exec", "").strip()
    if not name or not exec_raw:
        return None

    argv = parse_exec_argv(exec_raw)
    if not argv:
        return None

    if check_executable and not _executable_exists(argv[0]):
        return None

    return {
        "desktop_id": os.path.splitext(os.path.basename(path))[0].lower(),
        "name": name,
        "comment": fields.get("Comment", "").strip() or "Installed Application",
        "category": _map_category(fields.get("Categories", "")),
        "icon": fields.get("Icon", "").strip(),
        "argv": argv,
        "terminal": fields.get("Terminal", "").lower() == "true",
        "desktop_file": path,
    }


def discover_applications(search_dirs=None, check_executable=True):
    """Discovers valid, installed, non-duplicate XDG desktop applications."""
    if search_dirs is None:
        search_dirs = [
            os.path.expanduser("~/.local/share/applications"),
            "/usr/local/share/applications",
            "/usr/share/applications",
        ]
    apps = []
    seen = set()
    for directory in search_dirs:
        if not directory or not os.path.isdir(directory):
            continue
        for path in sorted(glob.glob(os.path.join(directory, "*.desktop"))):
            entry = parse_desktop_file(path, check_executable=check_executable)
            if not entry:
                continue
            dedup_key = entry["name"].lower()
            if dedup_key in seen:
                continue
            seen.add(dedup_key)
            apps.append(entry)
    apps.sort(key=lambda a: a["name"].lower())
    return apps


def launch_argv_safely(argv):
    """Launches a validated argv list safely with shell=False."""
    if not argv or not isinstance(argv, (list, tuple)):
        return False, "Invalid launch command"
    if not _executable_exists(argv[0]):
        return False, f"Executable not found: {argv[0]}"
    try:
        subprocess.Popen(
            list(argv),
            shell=False,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            start_new_session=sys.platform.startswith("linux"),
        )
        return True, "Launched"
    except OSError as exc:
        return False, str(exc)
