#!/usr/bin/env python3
"""
Giri Space — Structured Per-User Personalization & Persistent Dock Pins Store
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Stores validated user preferences across three modular JSON files inside
~/.config/giri/ (atomic 0600 writes via mkstemp + os.replace):
  - appearance.json : theme mode, accent, wallpaper, transparency, blur, corners, motion
  - desktop.json    : dock size/icon/position/autohide, topbar, clock, notifications, lock timeout
  - dock-pins.json  : ordered, deduplicated XDG .desktop app pins + unavailable-pin retention

Never silently deletes user settings, never allows arbitrary unvalidated types,
and provides preview / apply / revert / restore-defaults / Intel HD 2000 low-power preset.
"""

import copy
import json
import os
import re
import tempfile

_HEX_COLOR_RE = re.compile(r"^#[0-9a-fA-F]{6}$")
_SAFE_APP_ID_RE = re.compile(r"^[A-Za-z0-9._:@+-]{1,128}$")

ACCENT_PRESETS = [
    ("Giri Cyan", "#00d2ff"),
    ("Electric Blue", "#2563eb"),
    ("Sky", "#38bdf8"),
    ("Teal", "#14b8a6"),
    ("Emerald", "#22c55e"),
    ("Amber", "#f59e0b"),
]

DEFAULT_APPEARANCE = {
    "schema_version": 1,
    "theme_mode": "dark",          # dark | light | auto
    "accent_color": "#00d2ff",     # validated #RRGGBB
    "wallpaper_mode": "Fill",      # Fill | Fit | Center | Stretch
    "transparency_intensity": 72,  # 0..100
    "blur_intensity": 55,          # 0..100
    "surface_style": "glass",      # glass | balanced | solid
    "corner_radius": "rounded",    # sharp | rounded | pill
    "reduced_motion": False,
}

DEFAULT_DESKTOP = {
    "schema_version": 1,
    "dock_size": "standard",       # compact | standard | large
    "dock_icon_size": 26,          # 22..34
    "dock_position": "bottom",     # bottom (top/left/right reserved/validated honestly)
    "dock_autohide": False,
    "topbar_compact": False,
    "clock_format": "24h",         # 24h | 12h
    "show_seconds": True,
    "notifications_enabled": True,
    "workspace_count": 4,          # 1..4
    "lock_timeout_seconds": 600,   # 0 (disabled) or 30..7200
}

DEFAULT_DOCK_PINS = [
    {
        "app_id": "giri-files",
        "name": "Giri Files",
        "icon_file": "files.png",
        "candidates": ["thunar", "pcmanfm", "nautilus"],
        "matchers": ["thunar", "pcmanfm", "nautilus", "files"],
    },
    {
        "app_id": "giri-terminal",
        "name": "Terminal",
        "icon_file": "terminal.png",
        "candidates": ["kitty", "xterm", "xfce4-terminal"],
        "matchers": ["kitty", "xterm", "xfce4-terminal", "gnome-terminal", "terminal"],
    },
    {
        "app_id": "giri-editor",
        "name": "Text Editor",
        "icon_file": "editor.png",
        "candidates": ["mousepad", "gedit", "featherpad"],
        "matchers": ["mousepad", "gedit", "featherpad"],
    },
    {
        "app_id": "giri-images",
        "name": "Images",
        "icon_file": "images.png",
        "candidates": ["viewnior", "eog", "feh"],
        "matchers": ["viewnior", "eog"],
    },
    {
        "app_id": "giri-monitor",
        "name": "Monitor",
        "icon_file": "monitor.png",
        "candidates": ["xfce4-taskmanager", "gnome-system-monitor"],
        "matchers": ["htop", "xfce4-taskmanager", "gnome-system-monitor"],
    },
    {
        "app_id": "giri-control",
        "name": "Giri Control",
        "icon_file": "settings.png",
        "candidates": ["giri-control"],
        "matchers": ["giri control", "control center"],
    },
]

LOW_POWER_PRESET = {
    "appearance": {
        "surface_style": "balanced",
        "transparency_intensity": 20,
        "blur_intensity": 0,
        "reduced_motion": True,
    },
    "desktop": {
        "dock_size": "compact",
        "dock_icon_size": 24,
        "dock_autohide": False,
    },
}


def _clamp_int(val, lo, hi, default):
    try:
        n = int(round(float(val)))
        return max(lo, min(hi, n))
    except (TypeError, ValueError):
        return default


def validate_appearance(raw):
    cfg = copy.deepcopy(DEFAULT_APPEARANCE)
    if not isinstance(raw, dict):
        return cfg
    tm = str(raw.get("theme_mode", cfg["theme_mode"])).lower()
    if tm in ("dark", "light", "auto"):
        cfg["theme_mode"] = tm
    ac = str(raw.get("accent_color", cfg["accent_color"])).strip()
    if _HEX_COLOR_RE.match(ac):
        cfg["accent_color"] = ac.lower()
    wm = str(raw.get("wallpaper_mode", cfg["wallpaper_mode"])).capitalize()
    if wm in ("Fill", "Fit", "Center", "Stretch"):
        cfg["wallpaper_mode"] = wm
    cfg["transparency_intensity"] = _clamp_int(raw.get("transparency_intensity", 72), 0, 100, 72)
    cfg["blur_intensity"] = _clamp_int(raw.get("blur_intensity", 55), 0, 100, 55)
    ss = str(raw.get("surface_style", cfg["surface_style"])).lower()
    if ss in ("glass", "balanced", "solid"):
        cfg["surface_style"] = ss
    cr = str(raw.get("corner_radius", cfg["corner_radius"])).lower()
    if cr in ("sharp", "rounded", "pill"):
        cfg["corner_radius"] = cr
    cfg["reduced_motion"] = bool(raw.get("reduced_motion", False))
    return cfg


def validate_desktop(raw):
    cfg = copy.deepcopy(DEFAULT_DESKTOP)
    if not isinstance(raw, dict):
        return cfg
    ds = str(raw.get("dock_size", cfg["dock_size"])).lower()
    if ds in ("compact", "standard", "large"):
        cfg["dock_size"] = ds
    cfg["dock_icon_size"] = _clamp_int(raw.get("dock_icon_size", 26), 22, 34, 26)
    dp = str(raw.get("dock_position", "bottom")).lower()
    cfg["dock_position"] = "bottom" if dp not in ("bottom",) else dp
    cfg["dock_autohide"] = bool(raw.get("dock_autohide", False))
    cfg["topbar_compact"] = bool(raw.get("topbar_compact", False))
    cf = str(raw.get("clock_format", "24h")).lower()
    if cf in ("24h", "12h"):
        cfg["clock_format"] = cf
    cfg["show_seconds"] = bool(raw.get("show_seconds", True))
    cfg["notifications_enabled"] = bool(raw.get("notifications_enabled", True))
    cfg["workspace_count"] = _clamp_int(raw.get("workspace_count", 4), 1, 4, 4)
    lt = _clamp_int(raw.get("lock_timeout_seconds", 600), 0, 7200, 600)
    cfg["lock_timeout_seconds"] = 0 if lt == 0 else max(30, lt)
    return cfg


def normalize_app_id(raw_id):
    """Normalizes an XDG .desktop path or ID into a safe unique app identifier."""
    s = str(raw_id or "").strip()
    if not s:
        return ""
    base = os.path.basename(s)
    if base.lower().endswith(".desktop"):
        base = base[:-8]
    base = re.sub(r"[^A-Za-z0-9._:@+-]+", "-", base).strip("-").lower()
    if not base or not _SAFE_APP_ID_RE.match(base):
        return ""
    return base


def validate_pins(raw):
    items = raw.get("pins", []) if isinstance(raw, dict) else (raw if isinstance(raw, list) else [])
    seen = set()
    cleaned = []
    for entry in items:
        if not isinstance(entry, dict):
            continue
        aid = normalize_app_id(entry.get("app_id") or entry.get("desktop_file") or entry.get("name"))
        if not aid or aid in seen:
            continue
        name = str(entry.get("name", aid)).strip()[:40] or aid
        seen.add(aid)
        item = {
            "app_id": aid,
            "name": name,
            "icon_file": str(entry.get("icon_file", "")).strip(),
            "desktop_file": str(entry.get("desktop_file", "")).strip(),
            "category": str(entry.get("category", "Other")).strip() or "Other",
            "argv": [str(a) for a in entry.get("argv", []) if isinstance(a, str)][:16],
            "candidates": [str(c) for c in entry.get("candidates", []) if isinstance(c, str)][:8],
            "matchers": [str(m).lower() for m in entry.get("matchers", [name.lower()]) if isinstance(m, str)][:12],
        }
        cleaned.append(item)
    return cleaned


def _atomic_write_json(path, payload):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.islink(path):
        raise OSError(f"Refusing to write through symlink: {path}")
    fd, tmp_path = tempfile.mkstemp(prefix=".giri-cfg-", suffix=".tmp", dir=os.path.dirname(path))
    try:
        try:
            os.chmod(tmp_path, 0o600)
        except OSError:
            pass
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(payload, f, indent=2)
        os.replace(tmp_path, path)
    except Exception:
        try:
            os.unlink(tmp_path)
        except OSError:
            pass
        raise


def _read_json(path):
    if not path or not os.path.isfile(path) or os.path.islink(path):
        return None
    try:
        with open(path, "r", encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return None


class PersonalizationManager:
    """Manages validated appearance, desktop behavior, and persistent Dock pin configs."""

    def __init__(self, config_dir=None):
        self.config_dir = config_dir or os.path.expanduser("~/.config/giri")
        self.appearance_path = os.path.join(self.config_dir, "appearance.json")
        self.desktop_path = os.path.join(self.config_dir, "desktop.json")
        self.pins_path = os.path.join(self.config_dir, "dock-pins.json")
        self.legacy_path = os.path.join(self.config_dir, "desktop-prefs.json")

        self.appearance = copy.deepcopy(DEFAULT_APPEARANCE)
        self.desktop = copy.deepcopy(DEFAULT_DESKTOP)
        self.pins = copy.deepcopy(DEFAULT_DOCK_PINS)
        self._snapshot = None
        self.load_all()

    def load_all(self):
        raw_app = _read_json(self.appearance_path)
        raw_desk = _read_json(self.desktop_path)
        legacy = _read_json(self.legacy_path) if (raw_app is None or raw_desk is None) else None

        if raw_app is not None:
            self.appearance = validate_appearance(raw_app)
        elif isinstance(legacy, dict):
            migrated = {}
            if "accent_color" in legacy:
                migrated["accent_color"] = legacy["accent_color"]
            if "reduced_motion" in legacy:
                migrated["reduced_motion"] = legacy["reduced_motion"]
            elif "animations_enabled" in legacy:
                migrated["reduced_motion"] = not bool(legacy["animations_enabled"])
            self.appearance = validate_appearance(migrated)
        else:
            self.appearance = copy.deepcopy(DEFAULT_APPEARANCE)

        if raw_desk is not None:
            self.desktop = validate_desktop(raw_desk)
        elif isinstance(legacy, dict):
            migrated_d = {}
            if "dock_autohide" in legacy:
                migrated_d["dock_autohide"] = legacy["dock_autohide"]
            if "lock_timeout_seconds" in legacy:
                migrated_d["lock_timeout_seconds"] = legacy["lock_timeout_seconds"]
            if legacy.get("dock_size") == "medium":
                migrated_d["dock_size"] = "standard"
            elif "dock_size" in legacy:
                migrated_d["dock_size"] = legacy["dock_size"]
            self.desktop = validate_desktop(migrated_d)
        else:
            self.desktop = copy.deepcopy(DEFAULT_DESKTOP)

        raw_pins = _read_json(self.pins_path)
        if raw_pins is not None:
            self.pins = validate_pins(raw_pins)
        else:
            self.pins = copy.deepcopy(DEFAULT_DOCK_PINS)

    def save_all(self):
        self.appearance = validate_appearance(self.appearance)
        self.desktop = validate_desktop(self.desktop)
        self.pins = validate_pins(self.pins)
        _atomic_write_json(self.appearance_path, self.appearance)
        _atomic_write_json(self.desktop_path, self.desktop)
        _atomic_write_json(self.pins_path, {"schema_version": 1, "pins": self.pins})
        # Also mirror critical shell keys into legacy desktop-prefs.json for giri-session compatibility
        legacy = _read_json(self.legacy_path) or {}
        if isinstance(legacy, dict):
            legacy["reduced_motion"] = self.appearance["reduced_motion"]
            legacy["animations_enabled"] = not self.appearance["reduced_motion"]
            legacy["accent_color"] = self.appearance["accent_color"]
            legacy["dock_size"] = self.desktop["dock_size"]
            legacy["dock_autohide"] = self.desktop["dock_autohide"]
            legacy["lock_timeout_seconds"] = self.desktop["lock_timeout_seconds"]
            try:
                _atomic_write_json(self.legacy_path, legacy)
            except OSError:
                pass
        self._snapshot = None

    def begin_preview(self):
        if self._snapshot is None:
            self._snapshot = (
                copy.deepcopy(self.appearance),
                copy.deepcopy(self.desktop),
            )

    def revert_preview(self):
        if self._snapshot is None:
            return False
        self.appearance, self.desktop = self._snapshot
        self._snapshot = None
        return True

    def restore_defaults(self):
        self.appearance = copy.deepcopy(DEFAULT_APPEARANCE)
        self.desktop = copy.deepcopy(DEFAULT_DESKTOP)
        self.save_all()

    def apply_low_power_preset(self):
        self.appearance = validate_appearance({**self.appearance, **LOW_POWER_PRESET["appearance"]})
        self.desktop = validate_desktop({**self.desktop, **LOW_POWER_PRESET["desktop"]})
        self.save_all()

    def get_pins(self):
        return copy.deepcopy(self.pins)

    def is_pinned(self, app_id_or_name):
        aid = normalize_app_id(app_id_or_name)
        return any(p["app_id"] == aid or p["name"].lower() == str(app_id_or_name).lower() for p in self.pins)

    def pin_app(self, app_entry, persist=True):
        """Pins a real XDG application entry to the Dock, preventing duplicates."""
        if not isinstance(app_entry, dict):
            return False, "Invalid application entry."
        aid = normalize_app_id(app_entry.get("app_id") or app_entry.get("desktop_id") or app_entry.get("desktop_file") or app_entry.get("name"))
        if not aid:
            return False, "Application has no valid identifier."
        if any(p["app_id"] == aid for p in self.pins):
            return False, "Application is already pinned."
        name = str(app_entry.get("name", aid)).strip()[:40] or aid
        matchers = app_entry.get("matchers")
        if not matchers:
            base_tokens = [name.lower(), aid]
            if app_entry.get("argv"):
                exe_base = os.path.basename(str(app_entry["argv"][0])).lower()
                if exe_base and exe_base not in base_tokens:
                    base_tokens.append(exe_base)
            matchers = base_tokens
        new_pin = {
            "app_id": aid,
            "name": name,
            "icon_file": str(app_entry.get("icon_file", "")).strip(),
            "desktop_file": str(app_entry.get("desktop_file", "")).strip(),
            "category": str(app_entry.get("category", "Other")).strip() or "Other",
            "argv": [str(a) for a in app_entry.get("argv", []) if isinstance(a, str)][:16],
            "candidates": [str(c) for c in app_entry.get("candidates", []) if isinstance(c, str)][:8],
            "matchers": [str(m).lower() for m in matchers if isinstance(m, str)][:12],
        }
        self.pins.append(new_pin)
        if persist:
            self.save_all()
        return True, f"Pinned {name} to Dock."

    def unpin_app(self, app_id_or_name, persist=True):
        """Removes a pinned application by app_id or display name."""
        aid = normalize_app_id(app_id_or_name)
        name_low = str(app_id_or_name or "").strip().lower()
        before = len(self.pins)
        self.pins = [p for p in self.pins if p["app_id"] != aid and p["name"].lower() != name_low]
        if len(self.pins) == before:
            return False, "Application is not pinned."
        if persist:
            self.save_all()
        return True, "Unpinned from Dock."

    def restore_default_dock(self, persist=True):
        self.pins = copy.deepcopy(DEFAULT_DOCK_PINS)
        if persist:
            self.save_all()
        return True, "Restored default Dock pins."
