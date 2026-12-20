#!/usr/bin/env python3
"""
Giri Space — Desktop Environment
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Official Giri Space desktop shell with genuine X11 / EWMH desktop integration:
- EWMH _NET_WM_WINDOW_TYPE_DESKTOP wallpaper canvas stacked below normal windows
- Independent _NET_WM_WINDOW_TYPE_DOCK top bar (with top _NET_WM_STRUT_PARTIAL)
  and visually floating glass dock (no bottom strut reservation)
- Independent undecorated Launcher & Quick Settings overlays stacked above apps
- One-shot post-map GLX ConfigureNotify sync for Picom 9.1 / llvmpipe parity
- Full live wallpaper engine featuring 'Giri Origin' and official Light/Dark pairs
- Modal Session Management (Lock, Logout, Reboot, Shutdown)
"""

import ctypes
import ctypes.util
import json
import math
import os
import shutil
import subprocess
import sys
import time

try:
    import tkinter as tk
    from tkinter import messagebox, ttk
    from PIL import Image, ImageTk
except ImportError:
    print("Error: Tkinter and Pillow are required to run the Giri Space desktop prototype.")
    sys.exit(1)

# Paths
ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../../"))
SYS_WALLPAPER_DIR = "/usr/share/backgrounds"
if os.path.isdir(SYS_WALLPAPER_DIR):
    WALLPAPER_DIR = SYS_WALLPAPER_DIR
else:
    WALLPAPER_DIR = os.path.join(ROOT_DIR, "branding", "wallpapers")

SYS_WALLPAPER_CONFIG = "/etc/giri-wallpaper.json"
USER_WALLPAPER_CONFIG = os.path.expanduser("~/.config/giri/wallpaper.json")
if os.path.isfile(USER_WALLPAPER_CONFIG):
    WALLPAPER_CONFIG = USER_WALLPAPER_CONFIG
elif os.path.isfile(SYS_WALLPAPER_CONFIG):
    WALLPAPER_CONFIG = SYS_WALLPAPER_CONFIG
else:
    WALLPAPER_CONFIG = os.path.join(os.path.expanduser("~"), ".giri-wallpaper.json")


class _XClientMessageEvent(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("serial", ctypes.c_ulong),
        ("send_event", ctypes.c_int),
        ("display", ctypes.c_void_p),
        ("window", ctypes.c_ulong),
        ("message_type", ctypes.c_ulong),
        ("format", ctypes.c_int),
        ("l", ctypes.c_long * 5),
    ]


class _XEvent(ctypes.Union):
    _fields_ = [
        ("xclient", _XClientMessageEvent),
        ("pad", ctypes.c_long * 24),
    ]


class _X11EwmhHelper:
    """Pure-ctypes X11/EWMH integration helper; safe no-op off X11 or headless hosts."""

    _PROP_MODE_REPLACE = 0
    _XA_ATOM = 4
    _XA_CARDINAL = 6
    _CLIENT_MESSAGE = 33
    _EVENT_MASK = (1 << 20) | (1 << 19)  # SubstructureRedirectMask | SubstructureNotifyMask

    def __init__(self):
        self.available = False
        self._x11 = None
        if not sys.platform.startswith("linux") or not os.environ.get("DISPLAY"):
            return
        lib_name = ctypes.util.find_library("X11") or "libX11.so.6"
        try:
            x11 = ctypes.cdll.LoadLibrary(lib_name)
        except OSError:
            return

        c_ulong_p = ctypes.POINTER(ctypes.c_ulong)
        c_ulong_pp = ctypes.POINTER(c_ulong_p)

        x11.XOpenDisplay.restype = ctypes.c_void_p
        x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
        x11.XCloseDisplay.restype = ctypes.c_int
        x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
        x11.XDefaultRootWindow.restype = ctypes.c_ulong
        x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        x11.XInternAtom.restype = ctypes.c_ulong
        x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        x11.XQueryTree.restype = ctypes.c_int
        x11.XQueryTree.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            c_ulong_p,
            c_ulong_p,
            c_ulong_pp,
            ctypes.POINTER(ctypes.c_uint),
        ]
        x11.XFree.restype = ctypes.c_int
        x11.XFree.argtypes = [ctypes.c_void_p]
        x11.XChangeProperty.restype = ctypes.c_int
        x11.XChangeProperty.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_ulong,
            ctypes.c_ulong,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_void_p,
            ctypes.c_int,
        ]
        x11.XDeleteProperty.restype = ctypes.c_int
        x11.XDeleteProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong]
        x11.XSendEvent.restype = ctypes.c_int
        x11.XSendEvent.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_int,
            ctypes.c_long,
            ctypes.POINTER(_XEvent),
        ]
        x11.XLowerWindow.restype = ctypes.c_int
        x11.XLowerWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x11.XRaiseWindow.restype = ctypes.c_int
        x11.XRaiseWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x11.XFlush.restype = ctypes.c_int
        x11.XFlush.argtypes = [ctypes.c_void_p]
        x11.XSync.restype = ctypes.c_int
        x11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]

        self._x11 = x11
        self.available = True

    def _with_display(self, fn):
        if not self.available:
            return None
        dpy = self._x11.XOpenDisplay(None)
        if not dpy:
            return None
        try:
            return fn(dpy)
        finally:
            self._x11.XCloseDisplay(dpy)

    def _atom(self, dpy, name):
        return self._x11.XInternAtom(dpy, name.encode("ascii"), 0)

    def _resolve_wm_client(self, dpy, inner_wid, wm_frame_hex):
        """Walks XQueryTree to find the top-level X11 client window managed by Openbox."""
        if not inner_wid:
            return []
        root_out = ctypes.c_ulong()
        parent_out = ctypes.c_ulong()
        children_out = ctypes.POINTER(ctypes.c_ulong)()
        nchildren = ctypes.c_uint()

        frame_wid = 0
        if wm_frame_hex and wm_frame_hex != "0x0":
            try:
                frame_wid = int(wm_frame_hex, 16)
            except ValueError:
                frame_wid = 0

        root_wid = self._x11.XDefaultRootWindow(dpy)
        cur = inner_wid
        for _ in range(12):
            ok = self._x11.XQueryTree(
                dpy,
                cur,
                ctypes.byref(root_out),
                ctypes.byref(parent_out),
                ctypes.byref(children_out),
                ctypes.byref(nchildren),
            )
            if children_out:
                self._x11.XFree(children_out)
                children_out = ctypes.POINTER(ctypes.c_ulong)()
            if not ok:
                break
            parent = parent_out.value
            if parent == 0 or parent == root_wid or (frame_wid and parent == frame_wid):
                break
            cur = parent

        if cur != inner_wid:
            return [cur, inner_wid]
        return [inner_wid]

    def _set_cardinal_prop(self, dpy, wid, prop_name, values):
        atom = self._atom(dpy, prop_name)
        arr = (ctypes.c_ulong * len(values))(*values)
        self._x11.XChangeProperty(
            dpy, wid, atom, self._XA_CARDINAL, 32, self._PROP_MODE_REPLACE, arr, len(values)
        )

    def _set_atom_prop(self, dpy, wid, prop_name, atom_names):
        atom = self._atom(dpy, prop_name)
        atom_vals = [self._atom(dpy, n) for n in atom_names]
        arr = (ctypes.c_ulong * len(atom_vals))(*atom_vals)
        self._x11.XChangeProperty(
            dpy, wid, atom, self._XA_ATOM, 32, self._PROP_MODE_REPLACE, arr, len(atom_vals)
        )

    def _del_prop(self, dpy, wid, prop_name):
        atom = self._x11.XInternAtom(dpy, prop_name.encode("ascii"), 1)
        if atom:
            self._x11.XDeleteProperty(dpy, wid, atom)

    def _send_wm_state(self, dpy, wid, action, state_atom_1, state_atom_2=None):
        root = self._x11.XDefaultRootWindow(dpy)
        ev = _XEvent()
        ev.xclient.type = self._CLIENT_MESSAGE
        ev.xclient.display = dpy
        ev.xclient.window = wid
        ev.xclient.message_type = self._atom(dpy, "_NET_WM_STATE")
        ev.xclient.format = 32
        ev.xclient.l[0] = action
        ev.xclient.l[1] = self._atom(dpy, state_atom_1)
        ev.xclient.l[2] = self._atom(dpy, state_atom_2) if state_atom_2 else 0
        ev.xclient.l[3] = 2  # source indication: pager/application
        ev.xclient.l[4] = 0
        self._x11.XSendEvent(dpy, root, 0, self._EVENT_MASK, ctypes.byref(ev))

    def apply_role(self, tk_window, role, top_strut_h=0, screen_w=0):
        """Applies EWMH window type, states, struts, and Motif borderless hints."""
        if not self.available or not tk_window or not tk_window.winfo_exists():
            return 0
        inner_wid = tk_window.winfo_id()
        try:
            frame_hex = tk_window.wm_frame()
        except tk.TclError:
            frame_hex = "0x0"

        def _apply(dpy):
            targets = self._resolve_wm_client(dpy, inner_wid, frame_hex)
            pid = os.getpid()
            for wid in targets:
                self._set_cardinal_prop(dpy, wid, "_NET_WM_PID", [pid])
                self._set_cardinal_prop(dpy, wid, "_NET_WM_DESKTOP", [0xFFFFFFFF])
                self._set_cardinal_prop(dpy, wid, "_MOTIF_WM_HINTS", [2, 0, 0, 0, 0])

                if role == "desktop":
                    self._set_atom_prop(dpy, wid, "_NET_WM_WINDOW_TYPE", ["_NET_WM_WINDOW_TYPE_DESKTOP"])
                    self._set_atom_prop(
                        dpy,
                        wid,
                        "_NET_WM_STATE",
                        ["_NET_WM_STATE_BELOW", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"],
                    )
                    self._del_prop(dpy, wid, "_NET_WM_STRUT")
                    self._del_prop(dpy, wid, "_NET_WM_STRUT_PARTIAL")
                elif role == "topbar":
                    self._set_atom_prop(dpy, wid, "_NET_WM_WINDOW_TYPE", ["_NET_WM_WINDOW_TYPE_DOCK"])
                    self._set_atom_prop(
                        dpy,
                        wid,
                        "_NET_WM_STATE",
                        ["_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"],
                    )
                    end_x = max(0, int(screen_w) - 1) if screen_w else 1919
                    self._set_cardinal_prop(dpy, wid, "_NET_WM_STRUT", [0, 0, int(top_strut_h), 0])
                    self._set_cardinal_prop(
                        dpy,
                        wid,
                        "_NET_WM_STRUT_PARTIAL",
                        [0, 0, int(top_strut_h), 0, 0, 0, 0, 0, 0, end_x, 0, 0],
                    )
                elif role == "dock":
                    self._set_atom_prop(dpy, wid, "_NET_WM_WINDOW_TYPE", ["_NET_WM_WINDOW_TYPE_DOCK"])
                    self._set_atom_prop(
                        dpy,
                        wid,
                        "_NET_WM_STATE",
                        ["_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"],
                    )
                    # Keep floating dock genuinely floating without reserving bottom taskbar space.
                    self._del_prop(dpy, wid, "_NET_WM_STRUT")
                    self._del_prop(dpy, wid, "_NET_WM_STRUT_PARTIAL")
                else:
                    # Launcher & Quick Settings: undecorated floating dialog stacked above apps,
                    # retaining corner-radius, shadows, blur, and full keyboard/mouse focus.
                    self._set_atom_prop(dpy, wid, "_NET_WM_WINDOW_TYPE", ["_NET_WM_WINDOW_TYPE_DIALOG"])
                    self._set_atom_prop(
                        dpy,
                        wid,
                        "_NET_WM_STATE",
                        ["_NET_WM_STATE_ABOVE", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"],
                    )
                    self._del_prop(dpy, wid, "_NET_WM_STRUT")
                    self._del_prop(dpy, wid, "_NET_WM_STRUT_PARTIAL")
            self._x11.XSync(dpy, 0)
            return targets[0] if targets else inner_wid

        return self._with_display(_apply) or 0

    def enforce_post_map_stacking(self, tk_window, role):
        """Synchronizes WM stacking state after deiconify/map."""
        if not self.available or not tk_window or not tk_window.winfo_exists():
            return
        inner_wid = tk_window.winfo_id()
        try:
            frame_hex = tk_window.wm_frame()
        except tk.TclError:
            frame_hex = "0x0"

        def _enforce(dpy):
            targets = self._resolve_wm_client(dpy, inner_wid, frame_hex)
            if not targets:
                return
            wm_wid = targets[0]
            if role == "desktop":
                self._send_wm_state(dpy, wm_wid, 1, "_NET_WM_STATE_BELOW", "_NET_WM_STATE_SKIP_TASKBAR")
                self._send_wm_state(dpy, wm_wid, 1, "_NET_WM_STATE_SKIP_PAGER")
                self._x11.XLowerWindow(dpy, wm_wid)
            elif role in ("launcher", "quick_settings"):
                self._send_wm_state(dpy, wm_wid, 1, "_NET_WM_STATE_ABOVE", "_NET_WM_STATE_SKIP_TASKBAR")
                self._send_wm_state(dpy, wm_wid, 1, "_NET_WM_STATE_SKIP_PAGER")
                self._x11.XRaiseWindow(dpy, wm_wid)
            elif role in ("topbar", "dock"):
                self._send_wm_state(dpy, wm_wid, 1, "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER")
                self._x11.XRaiseWindow(dpy, wm_wid)
            self._x11.XSync(dpy, 0)

        self._with_display(_enforce)

    def sync_display(self):
        if not self.available:
            return
        self._with_display(lambda dpy: self._x11.XSync(dpy, 0))


def resolve_wallpaper_path(path_or_filename):
    """Resolves valid wallpaper path across system install paths, repo source, and defaults."""
    if not path_or_filename:
        return None
    if os.path.isfile(path_or_filename):
        return path_or_filename

    basename = os.path.basename(path_or_filename)
    candidate_dirs = [
        "/usr/share/backgrounds",
        os.path.join(ROOT_DIR, "branding", "wallpapers"),
        WALLPAPER_DIR,
        "/usr/share/wallpapers",
    ]
    for c_dir in candidate_dirs:
        candidate_file = os.path.join(c_dir, basename)
        if os.path.isfile(candidate_file):
            return candidate_file

    for fallback_name in ["giri-os-default-dark.png", "giri-origin.png"]:
        for c_dir in candidate_dirs:
            candidate_file = os.path.join(c_dir, fallback_name)
            if os.path.isfile(candidate_file):
                return candidate_file

    return None


# Import local control center and real system/X11 modules
sys.path.insert(0, ROOT_DIR)
_SHELL_DIR = os.path.dirname(os.path.abspath(__file__))
if _SHELL_DIR not in sys.path:
    sys.path.insert(0, _SHELL_DIR)

try:
    import system_status as sys_status
except Exception:
    sys_status = None

try:
    from x11_windows import X11WindowTracker
except Exception:
    X11WindowTracker = None

try:
    import importlib.util

    cc_path = os.path.join(_SHELL_DIR, "..", "control-center", "control_center.py")
    spec = importlib.util.spec_from_file_location("control_center", cc_path)
    cc_mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cc_mod)
    GiriControlCenter = cc_mod.GiriControlCenter
except Exception:
    GiriControlCenter = None


class GiriSpaceDesktop(tk.Tk):
    TOPBAR_HEIGHT = 38
    DOCK_WIDTH = 460
    DOCK_HEIGHT = 58
    DOCK_BOTTOM_MARGIN = 14
    LAUNCHER_WIDTH = 420
    LAUNCHER_HEIGHT = 520
    QS_WIDTH = 360
    QS_HEIGHT = 500

    def __init__(self, profile="classic", non_interactive=False):
        super().__init__()
        self.profile = profile.lower()
        self.non_interactive = non_interactive
        self._shutting_down = False
        self._clock_after_id = None
        self._telemetry_after_id = None
        self._window_after_id = None
        self._pending_sync_ids = set()
        self._x11 = _X11EwmhHelper()
        self._win_tracker = X11WindowTracker() if X11WindowTracker else None
        self._last_canvas_size = (0, 0)
        self._desktop_wm_wid = 0

        # Withdraw root before WM maps it so Openbox reads _NET_WM_WINDOW_TYPE_DESKTOP at MapRequest.
        self.withdraw()
        self.title("Giri Space — Desktop Environment")
        try:
            self.wm_attributes("-type", "desktop")
        except tk.TclError:
            pass

        sw, sh = self._query_screen_size()
        self.geometry(f"{sw}x{sh}+0+0")
        self.configure(bg="#050811")
        self.protocol("WM_DELETE_WINDOW", self.action_logout)

        # System state (no hardcoded fake running apps)
        self.active_space = 1
        self.launcher_open = False
        self.quick_settings_open = False
        self.running_windows = []
        self.active_wid = 0
        self.running_apps = set()
        self.selected_category = "All"
        self.filtered_apps = []
        self.launcher_selected_index = 0
        self.launcher_row_buttons = []
        self.dnd_active = False

        # Palette definition (midnight navy, electric blue & cyan accents)
        self.colors = {
            "bg_dark": "#050811",
            "topbar_bg": "#0a1020",
            "dock_bg": "#0c1428",
            "dock_border": "#1c2b4d",
            "pane_tl": "#00d2ff",
            "pane_tr": "#0066ff",
            "text_light": "#e2e8f0",
            "text_muted": "#8ea4c8",
            "surface": "#0f172a",
            "surface_active": "#1b2a47",
            "accent_cyan": "#00d2ff",
            "accent_blue": "#2563eb",
        }

        self.wallpaper_config = self._load_wallpaper_config()
        self.bg_photo = None

        self.setup_desktop()
        self.setup_keyboard_shortcuts()
        self.start_clock_timer()
        if not self.non_interactive:
            self.start_telemetry_timer()
            self.start_window_tracker_timer()

        if self.non_interactive:
            for win in (self.topbar_win, self.dock_win, self.launcher_win, self.qs_win, self):
                if win and win.winfo_exists():
                    win.withdraw()
        else:
            self._realize_and_map_shell()

    def _query_screen_size(self):
        try:
            sw = int(self.winfo_screenwidth())
            sh = int(self.winfo_screenheight())
            if sw >= 640 and sh >= 480:
                return sw, sh
        except Exception:
            pass
        return 1024, 768

    def _desktop_geometry(self):
        sw, sh = self._query_screen_size()
        return sw, sh, 0, 0

    def _topbar_geometry(self):
        sw, _ = self._query_screen_size()
        return sw, self.TOPBAR_HEIGHT, 0, 0

    def _dock_geometry(self):
        sw, sh = self._query_screen_size()
        dw = min(self.DOCK_WIDTH, max(320, sw - 24))
        dh = self.DOCK_HEIGHT
        dx = max(0, (sw - dw) // 2)
        dy = max(self.TOPBAR_HEIGHT + 8, sh - dh - self.DOCK_BOTTOM_MARGIN)
        return dw, dh, dx, dy

    def _launcher_geometry(self):
        sw, sh = self._query_screen_size()
        lw = min(self.LAUNCHER_WIDTH, max(280, sw - 16))
        lh = min(self.LAUNCHER_HEIGHT, max(260, sh - self.TOPBAR_HEIGHT - 24))
        return lw, lh, 8, self.TOPBAR_HEIGHT + 4

    def _qs_geometry(self):
        sw, sh = self._query_screen_size()
        qw = min(self.QS_WIDTH, max(260, sw - 16))
        qh = min(self.QS_HEIGHT, max(220, sh - self.TOPBAR_HEIGHT - 24))
        qx = max(8, sw - qw - 20)
        return qw, qh, qx, self.TOPBAR_HEIGHT + 4

    def _apply_panel_attributes(self, win, title, role, tk_type=None, geom=None, screen_w=0):
        win.withdraw()
        win.title(title)
        win.configure(bg=self.colors["bg_dark"])
        if tk_type:
            try:
                win.wm_attributes("-type", tk_type)
            except tk.TclError:
                pass
        if geom:
            w, h, x, y = geom
            win.geometry(f"{w}x{h}+{x}+{y}")
        win.update_idletasks()
        top_strut = self.TOPBAR_HEIGHT if role == "topbar" else 0
        return self._x11.apply_role(win, role, top_strut_h=top_strut, screen_w=screen_w)

    def _realize_and_map_shell(self):
        """Realizes EWMH desktop/dock hints while withdrawn, maps surfaces, and schedules GLX sync."""
        sw, sh, _, _ = self._desktop_geometry()
        self.geometry(f"{sw}x{sh}+0+0")
        self.update_idletasks()
        self._desktop_wm_wid = self._x11.apply_role(self, "desktop", screen_w=sw)

        # Map desktop root window first (below layer, undecorated).
        self.deiconify()
        self.update_idletasks()
        self._x11.enforce_post_map_stacking(self, "desktop")
        self._schedule_glx_post_map_sync(self, self._desktop_geometry, role="desktop")

        # Map independent Topbar and Floating Dock surfaces.
        for win, role, geom_fn in (
            (self.topbar_win, "topbar", self._topbar_geometry),
            (self.dock_win, "dock", self._dock_geometry),
        ):
            w, h, x, y = geom_fn()
            win.geometry(f"{w}x{h}+{x}+{y}")
            win.update_idletasks()
            self._x11.apply_role(
                win,
                role,
                top_strut_h=(self.TOPBAR_HEIGHT if role == "topbar" else 0),
                screen_w=sw,
            )
            win.deiconify()
            win.update_idletasks()
            self._x11.enforce_post_map_stacking(win, role)
            self._schedule_glx_post_map_sync(win, geom_fn, role=role)

    def _schedule_glx_post_map_sync(self, win, get_geom_fn, role=None):
        """
        Picom 9.1 GLX (--experimental-backends) on Xvfb + Mesa llvmpipe can bind an empty
        pre-map window pixmap until a post-map ConfigureNotify occurs. Emits a one-shot
        guarded -1 px width nudge and immediate geometry restore per mapped window lifecycle.
        """
        if self.non_interactive or self._shutting_down or not self._x11.available:
            return
        if not win or not win.winfo_exists():
            return
        wid = win.winfo_id()
        if getattr(win, "_glx_sync_pending", False) or getattr(win, "_glx_synced_wid", None) == wid:
            return

        win._glx_sync_pending = True

        def _nudge():
            if self._shutting_down or not win.winfo_exists() or not win.winfo_viewable():
                win._glx_sync_pending = False
                return
            w, h, x, y = get_geom_fn()
            nudge_w = max(2, w - 1)
            win._nudge_in_progress = True
            win.geometry(f"{nudge_w}x{h}+{x}+{y}")
            win.update_idletasks()
            self._x11.sync_display()

            def _restore():
                try:
                    if self._shutting_down or not win.winfo_exists():
                        return
                    rw, rh, rx, ry = get_geom_fn()
                    win.geometry(f"{rw}x{rh}+{rx}+{ry}")
                    win.update_idletasks()
                    if role:
                        self._x11.enforce_post_map_stacking(win, role)
                    else:
                        self._x11.sync_display()
                    win._glx_synced_wid = win.winfo_id()
                finally:
                    win._nudge_in_progress = False
                    win._glx_sync_pending = False

            aid2 = win.after(45, _restore)
            self._pending_sync_ids.add((win, aid2))

        aid1 = win.after(60, _nudge)
        self._pending_sync_ids.add((win, aid1))

    def _load_wallpaper_config(self):
        default_wp = resolve_wallpaper_path("giri-os-default-dark.png") or resolve_wallpaper_path("giri-origin.png")
        if not default_wp:
            default_wp = os.path.join(WALLPAPER_DIR, "giri-os-default-dark.png")

        cfg = None
        config_candidates = [
            os.path.expanduser("~/.config/giri/wallpaper.json"),
            "/etc/giri-wallpaper.json",
            WALLPAPER_CONFIG,
        ]
        for c_path in config_candidates:
            if os.path.isfile(c_path):
                try:
                    with open(c_path, "r", encoding="utf-8") as f:
                        cfg = json.load(f)
                        break
                except Exception:
                    pass

        if not cfg:
            cfg = {
                "current_wallpaper": default_wp,
                "current_name": "Giri OS — Dark Edition",
                "theme": "dark",
                "auto_switch_theme": True,
                "user_manually_selected": False,
                "mode": "Fill",
                "is_solid_color": False,
                "solid_color": "#050811",
                "per_space": {
                    "1": default_wp,
                    "2": resolve_wallpaper_path("giri-origin.png") or default_wp,
                    "3": resolve_wallpaper_path("infinite-flow.png") or default_wp,
                    "4": resolve_wallpaper_path("quantum-form.png") or default_wp,
                },
            }
        else:
            resolved_cur = resolve_wallpaper_path(cfg.get("current_wallpaper", ""))
            if resolved_cur:
                cfg["current_wallpaper"] = resolved_cur
            if "per_space" in cfg and isinstance(cfg["per_space"], dict):
                for k, v in list(cfg["per_space"].items()):
                    res_v = resolve_wallpaper_path(v)
                    if res_v:
                        cfg["per_space"][k] = res_v
        return cfg

    def _save_wallpaper_config(self):
        user_cfg = os.path.expanduser("~/.config/giri/wallpaper.json")
        os.makedirs(os.path.dirname(user_cfg), exist_ok=True)
        try:
            with open(user_cfg, "w", encoding="utf-8") as f:
                json.dump(self.wallpaper_config, f, indent=2)
        except Exception as e:
            print(f"Warning: Could not save wallpaper configuration: {e}")

    def setup_desktop(self):
        # 1. Background Wallpaper Canvas inside DESKTOP root window
        self.canvas = tk.Canvas(self, bg=self.colors["bg_dark"], highlightthickness=0)
        self.canvas.pack(fill="both", expand=True)
        self.bind("<Configure>", self._on_desktop_configure)
        self.canvas.bind("<Button-1>", lambda _e: self.close_all_overlays())
        self.draw_wallpaper()

        # 2. Independent Giri Top Bar (_NET_WM_WINDOW_TYPE_DOCK + top strut)
        self.setup_topbar()

        # 3. Independent Floating Dock (_NET_WM_WINDOW_TYPE_DOCK, visually floating, no strut)
        self.setup_dock()

        # 4. Independent Launcher overlay window (initially withdrawn)
        self.setup_launcher()

        # 5. Independent Quick Settings overlay window (initially withdrawn)
        self.setup_quick_settings()

    def _on_desktop_configure(self, event=None):
        if event is not None and event.widget is not self:
            return
        if getattr(self, "_nudge_in_progress", False):
            return
        self.sync_layout_to_screen()

    def sync_layout_to_screen(self):
        """Repositions desktop, dock, topbar, strata, and overlays after screen resolution changes."""
        sw, sh = self._query_screen_size()
        if (sw, sh) != self._last_canvas_size:
            self._last_canvas_size = (sw, sh)
            self.draw_wallpaper()

        if hasattr(self, "topbar_win") and self.topbar_win.winfo_exists():
            tw, th, tx, ty = self._topbar_geometry()
            self.topbar_win.geometry(f"{tw}x{th}+{tx}+{ty}")
            if not self.non_interactive:
                self._x11.apply_role(self.topbar_win, "topbar", top_strut_h=self.TOPBAR_HEIGHT, screen_w=sw)

        if hasattr(self, "dock_win") and self.dock_win.winfo_exists():
            dw, dh, dx, dy = self._dock_geometry()
            self.dock_win.geometry(f"{dw}x{dh}+{dx}+{dy}")

        if self.launcher_open and hasattr(self, "launcher_win") and self.launcher_win.winfo_exists():
            lw, lh, lx, ly = self._launcher_geometry()
            self.launcher_win.geometry(f"{lw}x{lh}+{lx}+{ly}")

        if self.quick_settings_open and hasattr(self, "qs_win") and self.qs_win.winfo_exists():
            qw, qh, qx, qy = self._qs_geometry()
            self.qs_win.geometry(f"{qw}x{qh}+{qx}+{qy}")

    def setup_keyboard_shortcuts(self):
        """Binds universal window manager and shell keyboard shortcuts across shell surfaces."""
        targets = [self]
        for attr in ("topbar_win", "dock_win", "launcher_win", "qs_win"):
            w = getattr(self, attr, None)
            if w is not None:
                targets.append(w)

        for target in targets:
            for key in ["<Super_L>", "<Super_R>", "<KeyPress-Super_L>", "<KeyPress-Super_R>"]:
                try:
                    target.bind(key, lambda _e: self.toggle_launcher())
                except Exception:
                    pass
            target.bind("<Escape>", lambda _e: self.close_all_overlays())
            for i in range(1, 5):
                target.bind(f"<Alt-Key-{i}>", lambda _e, n=i: self.switch_space(n))
                target.bind(f"<Control-Key-{i}>", lambda _e, n=i: self.switch_space(n))
            target.bind("<Control-Alt-t>", lambda _e: self.launch_app("Terminal"))
            target.bind("<Alt-t>", lambda _e: self.launch_app("Terminal"))
            target.bind("<Alt-c>", lambda _e: self.open_control_center())
            target.bind("<Alt-space>", lambda _e: self.launch_quick_search())
            target.bind("<Control-space>", lambda _e: self.launch_quick_search())
            target.bind("<Print>", lambda _e: self.launch_screen_snip())
            target.bind("<Alt-s>", lambda _e: self.launch_screen_snip())

    def close_all_overlays(self):
        if self.launcher_open:
            self.toggle_launcher()
        if self.quick_settings_open:
            self.toggle_quick_settings()

    def draw_wallpaper(self):
        w = self.winfo_width()
        h = self.winfo_height()
        if w <= 1 or h <= 1:
            w, h = self._query_screen_size()
        self.canvas.delete("all")

        if self.wallpaper_config.get("is_solid_color", False):
            sc = self.wallpaper_config.get("solid_color", "#050811")
            self.canvas.create_rectangle(0, 0, w, h, fill=sc, outline="")
            self._draw_overlay_hints(w, h, f"Solid Colour ({sc})")
            return

        space_key = str(self.active_space)
        wp_file = self.wallpaper_config.get("per_space", {}).get(space_key)
        wp_file = resolve_wallpaper_path(wp_file)
        if not wp_file:
            wp_file = resolve_wallpaper_path(self.wallpaper_config.get("current_wallpaper", ""))
        if not wp_file:
            wp_file = resolve_wallpaper_path("giri-os-default-dark.png") or resolve_wallpaper_path("giri-origin.png")

        mode = self.wallpaper_config.get("mode", "Fill")

        if wp_file and os.path.isfile(wp_file):
            try:
                pil_img = Image.open(wp_file)
                iw, ih = pil_img.size

                if mode == "Fill" or mode == "Stretch":
                    scaled = pil_img.resize((w, h), Image.Resampling.BILINEAR)
                    self.bg_photo = ImageTk.PhotoImage(scaled)
                    self.canvas.create_image(0, 0, image=self.bg_photo, anchor="nw")
                elif mode == "Fit":
                    ratio = min(w / iw, h / ih)
                    nw, nh = int(iw * ratio), int(ih * ratio)
                    scaled = pil_img.resize((nw, nh), Image.Resampling.BILINEAR)
                    self.bg_photo = ImageTk.PhotoImage(scaled)
                    ox = (w - nw) // 2
                    oy = (h - nh) // 2
                    self.canvas.create_rectangle(0, 0, w, h, fill="#04060c", outline="")
                    self.canvas.create_image(ox, oy, image=self.bg_photo, anchor="nw")
                elif mode == "Center":
                    self.bg_photo = ImageTk.PhotoImage(pil_img)
                    self.canvas.create_rectangle(0, 0, w, h, fill="#04060c", outline="")
                    ox = (w - iw) // 2
                    oy = (h - ih) // 2
                    self.canvas.create_image(ox, oy, image=self.bg_photo, anchor="nw")
                else:
                    scaled = pil_img.resize((w, h), Image.Resampling.BILINEAR)
                    self.bg_photo = ImageTk.PhotoImage(scaled)
                    self.canvas.create_image(0, 0, image=self.bg_photo, anchor="nw")

                wp_name = os.path.splitext(os.path.basename(wp_file))[0].replace("-", " ").title()
                self._draw_overlay_hints(w, h, wp_name)
                return
            except Exception as e:
                print(f"Warning: Could not render wallpaper: {e}")

        self.canvas.create_rectangle(0, 0, w, h, fill="#060a14", outline="")
        self._draw_overlay_hints(w, h, "Giri Space")

    def _draw_overlay_hints(self, w, h, wp_name):
        self.canvas.create_text(
            w - 20,
            h - 85,
            text=f"Wallpaper: {wp_name}  •  Space {self.active_space}",
            font=("Segoe UI", 9),
            anchor="e",
            fill="#3e527a",
        )
        self.canvas.create_text(
            w - 20,
            h - 105,
            text=f"Giri OS 0.1 Genesis  •  {self.profile.capitalize()} Mode",
            font=("Segoe UI", 9, "bold"),
            anchor="e",
            fill="#00d2ff",
        )

    def set_wallpaper_live(self, full_path, mode="Fill"):
        """Live wallpaper update callback without restarting."""
        self.wallpaper_config["current_wallpaper"] = full_path
        self.wallpaper_config["mode"] = mode
        self.wallpaper_config["is_solid_color"] = False
        space_key = str(self.active_space)
        self.wallpaper_config["per_space"][space_key] = full_path
        self.draw_wallpaper()

    def set_solid_color_live(self, hex_color):
        """Live solid colour background callback without restarting."""
        self.wallpaper_config["is_solid_color"] = True
        self.wallpaper_config["solid_color"] = hex_color
        self.draw_wallpaper()

    def setup_topbar(self):
        sw, _ = self._query_screen_size()
        self.topbar_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.topbar_win,
            title="Giri Top Bar",
            role="topbar",
            tk_type="dock",
            geom=self._topbar_geometry(),
            screen_w=sw,
        )

        self.topbar = tk.Frame(self.topbar_win, bg=self.colors["topbar_bg"], height=self.TOPBAR_HEIGHT)
        self.topbar.pack(fill="both", expand=True)

        # Left: Giri Launcher Trigger with Official Logo
        self.logo_topbar_img = None
        logo_icon_path = os.path.join(ROOT_DIR, "branding", "logo", "icons", "giri-os-icon-24.png")
        if not os.path.isfile(logo_icon_path):
            logo_icon_path = "/usr/share/pixmaps/giri-os-icon.png"
        try:
            if os.path.isfile(logo_icon_path):
                pil_icon = Image.open(logo_icon_path).convert("RGBA").resize((20, 20), Image.Resampling.LANCZOS)
                self.logo_topbar_img = ImageTk.PhotoImage(pil_icon)
        except Exception:
            pass

        if self.logo_topbar_img:
            self.btn_logo = tk.Button(
                self.topbar,
                image=self.logo_topbar_img,
                text=" GIRI",
                compound="left",
                font=("Segoe UI", 10, "bold"),
                bg="#101a33",
                fg=self.colors["pane_tl"],
                activebackground="#162447",
                activeforeground="#ffffff",
                relief="flat",
                padx=6,
                takefocus=0,
                command=self.toggle_launcher,
            )
        else:
            self.btn_logo = tk.Button(
                self.topbar,
                text=" G GIRI ",
                font=("Segoe UI", 10, "bold"),
                bg="#101a33",
                fg=self.colors["pane_tl"],
                activebackground="#162447",
                activeforeground="#ffffff",
                relief="flat",
                takefocus=0,
                command=self.toggle_launcher,
            )
        self.btn_logo.pack(side="left", padx=8, pady=4)

        self.spaces_frame = tk.Frame(self.topbar, bg=self.colors["topbar_bg"])
        self.spaces_frame.pack(side="left", padx=10)

        self.space_btns = []
        spaces = [("1 Core", 1), ("2 Dev", 2), ("3 Game", 3), ("4 Media", 4)]
        for label, num in spaces:
            btn = tk.Button(
                self.spaces_frame,
                text=label,
                font=("Segoe UI", 9),
                bg="#16223d" if num == self.active_space else self.colors["topbar_bg"],
                fg="#ffffff" if num == self.active_space else "#8ea4c8",
                activebackground="#1c2c4f",
                relief="flat",
                padx=8,
                pady=2,
                takefocus=0,
                command=lambda n=num: self.switch_space(n),
            )
            btn.pack(side="left", padx=2)
            self.space_btns.append((num, btn))

        self.lbl_clock = tk.Label(
            self.topbar,
            text="Loading time...",
            font=("Segoe UI", 10, "bold"),
            fg=self.colors["text_light"],
            bg=self.colors["topbar_bg"],
        )
        self.lbl_clock.pack(side="left", expand=True)

        self.right_frame = tk.Frame(self.topbar, bg=self.colors["topbar_bg"])
        self.right_frame.pack(side="right", padx=12)

        tier_text = "CLASSIC" if self.profile == "classic" else "MODERN"
        self.lbl_tier = tk.Label(
            self.right_frame,
            text=f" {tier_text} ",
            font=("Segoe UI", 8, "bold"),
            bg="#0066ff" if self.profile == "modern" else "#1b2a47",
            fg="#ffffff" if self.profile == "modern" else "#00d2ff",
        )
        self.lbl_tier.pack(side="left", padx=6)

        self.lbl_cpu = tk.Label(
            self.right_frame, text="CPU: N/A", font=("Segoe UI", 9), fg="#8ea4c8", bg=self.colors["topbar_bg"]
        )
        self.lbl_cpu.pack(side="left", padx=5)

        self.lbl_ram = tk.Label(
            self.right_frame, text="RAM: N/A", font=("Segoe UI", 9), fg="#8ea4c8", bg=self.colors["topbar_bg"]
        )
        self.lbl_ram.pack(side="left", padx=5)

        self.lbl_net = tk.Label(
            self.right_frame, text="Net: N/A", font=("Segoe UI", 9), fg="#8ea4c8", bg=self.colors["topbar_bg"]
        )
        self.lbl_net.pack(side="left", padx=5)

        self.btn_audio = tk.Button(
            self.right_frame,
            text="Vol: N/A",
            font=("Segoe UI", 9),
            bg=self.colors["topbar_bg"],
            fg="#8ea4c8",
            activebackground="#1a274c",
            relief="flat",
            padx=4,
            takefocus=0,
            command=self._topbar_audio_click,
        )
        self.btn_audio.pack(side="left", padx=4)

        self.lbl_battery = tk.Label(
            self.right_frame, text="", font=("Segoe UI", 9), fg="#8ea4c8", bg=self.colors["topbar_bg"]
        )
        # Packed dynamically only when a real battery is present.

        self.btn_dnd = tk.Button(
            self.right_frame,
            text="Alerts",
            font=("Segoe UI", 8),
            bg="#101a33",
            fg="#8ea4c8",
            activebackground="#1a274c",
            relief="flat",
            padx=6,
            takefocus=0,
            command=self.toggle_dnd,
        )
        self.btn_dnd.pack(side="left", padx=4)

        self.btn_qs = tk.Button(
            self.right_frame,
            text="Settings",
            font=("Segoe UI", 8, "bold"),
            bg="#101a33",
            fg=self.colors["pane_tl"],
            activebackground="#1a274c",
            relief="flat",
            padx=6,
            takefocus=0,
            command=self.toggle_quick_settings,
        )
        self.btn_qs.pack(side="left", padx=4)

        self.btn_power = tk.Button(
            self.right_frame,
            text=" ⏻ ",
            font=("Segoe UI", 10, "bold"),
            bg="#101a33",
            fg="#ff5555",
            activebackground="#2a1622",
            activeforeground="#ff7777",
            relief="flat",
            takefocus=0,
            command=self.show_session_dialog,
        )
        self.btn_power.pack(side="left", padx=4)

    def setup_dock(self):
        sw, _ = self._query_screen_size()
        self.dock_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.dock_win,
            title="Giri Floating Dock",
            role="dock",
            tk_type="dock",
            geom=self._dock_geometry(),
            screen_w=sw,
        )

        self.dock_frame = tk.Frame(
            self.dock_win,
            bg=self.colors["dock_bg"],
            highlightbackground=self.colors["dock_border"],
            highlightthickness=1,
        )
        self.dock_frame.pack(fill="both", expand=True)

        self.dock_items = [
            ("G", "Giri Launch", self.toggle_launcher, None),
            ("📁", "Giri Files", lambda: self.dock_activate_or_launch("Giri Files", ["thunar", "pcmanfm", "nautilus"]), ["thunar", "pcmanfm", "nautilus", "files"]),
            ("💻", "Terminal", lambda: self.dock_activate_or_launch("Terminal", ["kitty", "xterm", "xfce4-terminal"]), ["kitty", "xterm", "xfce4-terminal", "gnome-terminal", "terminal"]),
            ("📝", "Text Editor", lambda: self.dock_activate_or_launch("Text Editor", ["mousepad", "gedit", "featherpad"]), ["mousepad", "gedit", "featherpad"]),
            ("🖼️", "Images", lambda: self.dock_activate_or_launch("Image Viewer", ["viewnior", "eog", "feh"]), ["viewnior", "eog"]),
            ("📊", "Monitor", lambda: self.dock_activate_or_launch("System Monitor", ["xfce4-taskmanager", "gnome-system-monitor"]), ["htop", "xfce4-taskmanager", "gnome-system-monitor"]),
            ("⚙️", "Giri Control", self.open_control_center, ["giri control", "control center"]),
        ]

        self.dock_dots = {}
        self.dock_buttons = {}
        self.dock_frames = {}
        self.dock_matchers = {}
        for icon, name, action, matchers in self.dock_items:
            f = tk.Frame(self.dock_frame, bg=self.colors["dock_bg"])
            f.pack(side="left", expand=True, fill="both", padx=3, pady=4)

            btn = tk.Button(
                f,
                text=icon,
                font=("Segoe UI", 14, "bold") if icon == "G" else ("Segoe UI", 15),
                bg=self.colors["dock_bg"],
                fg=self.colors["pane_tl"] if icon == "G" else "#ffffff",
                activebackground="#16223d",
                activeforeground=self.colors["pane_tl"],
                relief="flat",
                takefocus=0,
                command=action,
            )
            btn.pack(side="top")
            if matchers:
                btn.bind("<Button-3>", lambda ev, n=name, m=matchers: self._show_dock_context_menu(ev, n, m))

            dot = tk.Label(
                f,
                text=" ",
                font=("Segoe UI", 8, "bold"),
                fg=self.colors["pane_tl"],
                bg=self.colors["dock_bg"],
            )
            dot.pack(side="bottom")
            self.dock_dots[name] = dot
            self.dock_buttons[name] = btn
            self.dock_frames[name] = f
            if matchers:
                self.dock_matchers[name] = matchers

    def _find_matching_window(self, matchers):
        """Returns matching tracked X11 window dict (prefers active match) or None."""
        keys = [m.lower() for m in (matchers or [])]
        matches = []
        for win in self.running_windows:
            hay = " ".join([
                str(win.get("title", "")),
                str(win.get("wm_class", "")),
                str(win.get("wm_instance", "")),
            ]).lower()
            if any(k in hay for k in keys):
                matches.append(win)
        for m in matches:
            if m.get("active"):
                return m
        return matches[0] if matches else None

    def dock_activate_or_launch(self, name, candidates):
        """Focuses an existing matching X11 window; launches an installed executable only if none is running."""
        matchers = self.dock_matchers.get(name, [name.lower()])
        existing = self._find_matching_window(matchers)
        if existing and self._win_tracker and self._win_tracker.available:
            self._win_tracker.activate_window(existing["wid"])
            return
        self.launch_app(name, candidates=candidates)

    def _show_dock_context_menu(self, event, name, matchers):
        existing = self._find_matching_window(matchers)
        if not existing or not self._win_tracker or not self._win_tracker.available:
            return
        menu = tk.Menu(self.dock_win, tearoff=0, bg="#0c1428", fg="#e2e8f0", activebackground="#1b2a47", activeforeground="#00d2ff")
        menu.add_command(
            label=f"Switch to {existing.get('title', name)[:32]}",
            command=lambda w=existing["wid"]: self._win_tracker.activate_window(w),
        )
        menu.add_separator()
        menu.add_command(
            label=f"Close {existing.get('title', name)[:32]}",
            command=lambda w=existing["wid"]: self._win_tracker.close_window(w),
        )
        try:
            menu.tk_popup(event.x_root, event.y_root)
        finally:
            menu.grab_release()

    def refresh_running_windows(self):
        """Updates Dock running/active indicators strictly from real X11 EWMH properties."""
        if not self._win_tracker or not self._win_tracker.available:
            return
        state = self._win_tracker.list_windows(exclude_pids={os.getpid()})
        self.running_windows = state.get("windows", [])
        self.active_wid = state.get("active_wid", 0)
        cur_desk = state.get("current_desktop", 0)
        if isinstance(cur_desk, int) and 0 <= cur_desk <= 3 and (cur_desk + 1) != self.active_space:
            self.active_space = cur_desk + 1
            for n, btn in self.space_btns:
                btn.config(
                    bg="#16223d" if n == self.active_space else self.colors["topbar_bg"],
                    fg="#ffffff" if n == self.active_space else "#8ea4c8",
                )
            self.draw_wallpaper()

        self.running_apps = {w.get("title", "") for w in self.running_windows if w.get("title")}
        self.update_dock_indicators()

    def update_dock_indicators(self):
        for name, dot in self.dock_dots.items():
            matchers = self.dock_matchers.get(name)
            btn = self.dock_buttons.get(name)
            frame = self.dock_frames.get(name)
            if not matchers:
                continue
            win = self._find_matching_window(matchers)
            if win and win.get("active"):
                dot.config(text="●", fg="#00d2ff")
                if frame:
                    frame.config(bg="#162647")
                if btn:
                    btn.config(bg="#162647")
                dot.config(bg="#162647")
            elif win:
                dot.config(text="•", fg="#8ea4c8")
                if frame:
                    frame.config(bg=self.colors["dock_bg"])
                if btn:
                    btn.config(bg=self.colors["dock_bg"])
                dot.config(bg=self.colors["dock_bg"])
            else:
                dot.config(text=" ", fg=self.colors["pane_tl"])
                if frame:
                    frame.config(bg=self.colors["dock_bg"])
                if btn:
                    btn.config(bg=self.colors["dock_bg"])
                dot.config(bg=self.colors["dock_bg"])

    def setup_launcher(self):
        sw, _ = self._query_screen_size()
        self.launcher_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.launcher_win,
            title="Giri Launcher",
            role="launcher",
            tk_type="dialog",
            geom=self._launcher_geometry(),
            screen_w=sw,
        )

        self.launcher_frame = tk.Frame(
            self.launcher_win,
            bg="#0a1020",
            highlightbackground=self.colors["pane_tl"],
            highlightthickness=1,
            padx=14,
            pady=14,
        )
        self.launcher_frame.pack(fill="both", expand=True)

        lbl_s = tk.Label(
            self.launcher_frame,
            text="Search Giri OS...",
            font=("Segoe UI", 10, "bold"),
            fg=self.colors["pane_tl"],
            bg="#0a1020",
        )
        lbl_s.pack(anchor="w")

        self.search_entry = tk.Entry(
            self.launcher_frame,
            font=("Segoe UI", 11),
            bg="#10182c",
            fg="#ffffff",
            insertbackground="#00d2ff",
            relief="flat",
        )
        self.search_entry.pack(fill="x", pady=(4, 8))
        self.search_entry.bind("<KeyRelease>", self._on_launcher_key)
        self.search_entry.bind("<Down>", lambda _e: self._launcher_move_selection(1))
        self.search_entry.bind("<Up>", lambda _e: self._launcher_move_selection(-1))
        self.search_entry.bind("<Return>", lambda _e: self._launcher_activate_selected())

        cat_frame = tk.Frame(self.launcher_frame, bg="#0a1020")
        cat_frame.pack(fill="x", pady=(0, 8))

        self.categories = ["All", "System", "Dev", "Media", "Settings", "Office"]
        self.cat_buttons = {}
        for cat in self.categories:
            btn = tk.Button(
                cat_frame,
                text=cat,
                font=("Segoe UI", 8, "bold" if cat == "All" else "normal"),
                bg="#1b2a47" if cat == "All" else "#0f172a",
                fg="#00d2ff" if cat == "All" else "#8ea4c8",
                activebackground="#1e3a6a",
                relief="flat",
                padx=6,
                pady=2,
                command=lambda c=cat: self.select_category(c),
            )
            btn.pack(side="left", padx=2)
            self.cat_buttons[cat] = btn

        self.app_list_frame = tk.Frame(self.launcher_frame, bg="#0a1020")
        self.app_list_frame.pack(fill="both", expand=True)

        self.apps = self._discover_launcher_apps()
        self.populate_apps(self.apps)

        pwr_footer = tk.Frame(self.launcher_frame, bg="#060c18", pady=6)
        pwr_footer.pack(fill="x", side="bottom")

        tk.Button(
            pwr_footer, text="Lock", font=("Segoe UI", 8), bg="#0f172a", fg="#c2d5ee", relief="flat", command=self.action_lock
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            pwr_footer, text="Log Out", font=("Segoe UI", 8), bg="#0f172a", fg="#c2d5ee", relief="flat", command=self.action_logout
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            pwr_footer, text="Reboot", font=("Segoe UI", 8), bg="#0f172a", fg="#ffaa44", relief="flat", command=self.action_reboot
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            pwr_footer,
            text="Shut Down",
            font=("Segoe UI", 8, "bold"),
            bg="#1a1216",
            fg="#ff5555",
            relief="flat",
            command=self.action_shutdown,
        ).pack(side="left", expand=True, fill="x", padx=2)

    def _discover_launcher_apps(self):
        """Discovers genuine installed XDG .desktop applications; never fabricates missing apps."""
        discovered = []
        if sys_status is not None:
            try:
                discovered = sys_status.discover_applications()
            except Exception:
                discovered = []
        return discovered

    def _on_launcher_key(self, event=None):
        if event is not None and event.keysym in ("Up", "Down", "Return", "Escape"):
            return
        self.filter_apps()

    def _launcher_move_selection(self, delta):
        if not self.filtered_apps:
            return "break"
        self.launcher_selected_index = (self.launcher_selected_index + delta) % len(self.filtered_apps)
        self._update_launcher_selection_highlight()
        return "break"

    def _launcher_activate_selected(self):
        if not self.filtered_apps:
            return "break"
        idx = max(0, min(self.launcher_selected_index, len(self.filtered_apps) - 1))
        entry = self.filtered_apps[idx]
        self._launch_desktop_entry(entry)
        return "break"

    def _update_launcher_selection_highlight(self):
        for i, btn in enumerate(self.launcher_row_buttons):
            if not btn.winfo_exists():
                continue
            if i == self.launcher_selected_index:
                btn.config(bg="#1b2a47", fg="#00d2ff")
            else:
                btn.config(bg="#0f172a", fg="#c2d5ee")

    def _launch_desktop_entry(self, entry):
        if self.launcher_open:
            self.toggle_launcher()
        argv = entry.get("argv") if isinstance(entry, dict) else None
        if argv and sys_status is not None:
            ok, msg = sys_status.launch_argv_safely(argv)
            if not ok:
                messagebox.showerror("Launch Failed", f"Could not launch {entry.get('name', 'application')}:\n{msg}")
            return
        if isinstance(entry, dict):
            self.launch_app(entry.get("name", ""))

    def select_category(self, cat):
        self.selected_category = cat
        for c, btn in self.cat_buttons.items():
            if c == cat:
                btn.config(bg="#1b2a47", fg="#00d2ff", font=("Segoe UI", 8, "bold"))
            else:
                btn.config(bg="#0f172a", fg="#8ea4c8", font=("Segoe UI", 8, "normal"))
        self.filter_apps()

    def populate_apps(self, app_list):
        for w in self.app_list_frame.winfo_children():
            w.destroy()

        visible = list(app_list)[:12]
        self.filtered_apps = visible
        self.launcher_row_buttons = []
        self.launcher_selected_index = 0

        if not visible:
            tk.Label(
                self.app_list_frame,
                text="No matching installed applications found.",
                font=("Segoe UI", 9, "italic"),
                fg="#8ea4c8",
                bg="#0a1020",
                pady=18,
            ).pack(fill="x")
            return

        for i, item in enumerate(visible):
            name = item.get("name", "Application")
            desc = item.get("comment", "Installed Application")
            btn = tk.Button(
                self.app_list_frame,
                text=f"{name}\n   {desc}",
                font=("Segoe UI", 9),
                justify="left",
                anchor="w",
                bg="#1b2a47" if i == 0 else "#0f172a",
                fg="#00d2ff" if i == 0 else "#c2d5ee",
                activebackground="#162447",
                activeforeground="#00d2ff",
                relief="flat",
                padx=8,
                pady=4,
                command=lambda ent=item: self._launch_desktop_entry(ent),
            )
            btn.pack(fill="x", pady=2)
            self.launcher_row_buttons.append(btn)

    def filter_apps(self, event=None):
        query = self.search_entry.get().lower().strip()
        filtered = []
        for item in self.apps:
            name = item.get("name", "")
            desc = item.get("comment", "")
            cat = item.get("category", "Other")
            if self.selected_category != "All" and cat != self.selected_category:
                continue
            if query and query not in name.lower() and query not in desc.lower():
                continue
            filtered.append(item)
        self.populate_apps(filtered)

    def setup_quick_settings(self):
        sw, _ = self._query_screen_size()
        self.qs_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.qs_win,
            title="Giri Quick Settings",
            role="quick_settings",
            tk_type="dialog",
            geom=self._qs_geometry(),
            screen_w=sw,
        )

        self.qs_frame = tk.Frame(
            self.qs_win,
            bg="#0c1428",
            highlightbackground="#223359",
            highlightthickness=1,
            padx=16,
            pady=14,
        )
        self.qs_frame.pack(fill="both", expand=True)

        tk.Label(self.qs_frame, text="Quick Settings", font=("Segoe UI", 12, "bold"), fg="#ffffff", bg="#0c1428").pack(
            anchor="w", pady=(0, 8)
        )

        grid_f = tk.Frame(self.qs_frame, bg="#0c1428")
        grid_f.pack(fill="x", pady=2)

        self.btn_qs_wifi = tk.Button(
            grid_f, text="Wi-Fi: N/A", font=("Segoe UI", 8, "bold"), bg="#16223d", fg="#8ea4c8",
            relief="flat", padx=8, pady=7, command=self._qs_toggle_wifi,
        )
        self.btn_qs_wifi.grid(row=0, column=0, sticky="ew", padx=3, pady=3)

        self.btn_qs_bt = tk.Button(
            grid_f, text="Bluetooth: N/A", font=("Segoe UI", 8, "bold"), bg="#16223d", fg="#8ea4c8",
            relief="flat", padx=8, pady=7, command=self._qs_toggle_bt,
        )
        self.btn_qs_bt.grid(row=0, column=1, sticky="ew", padx=3, pady=3)

        self.btn_qs_night = tk.Button(
            grid_f, text="Night Light", font=("Segoe UI", 8, "bold"), bg="#16223d", fg="#c2d5ee",
            relief="flat", padx=8, pady=7, command=self._qs_toggle_nightlight,
        )
        self.btn_qs_night.grid(row=1, column=0, sticky="ew", padx=3, pady=3)

        self.btn_qs_dnd = tk.Button(
            grid_f, text="DND: N/A", font=("Segoe UI", 8, "bold"), bg="#16223d", fg="#8ea4c8",
            relief="flat", padx=8, pady=7, command=self._qs_toggle_dnd,
        )
        self.btn_qs_dnd.grid(row=1, column=1, sticky="ew", padx=3, pady=3)

        grid_f.grid_columnconfigure(0, weight=1)
        grid_f.grid_columnconfigure(1, weight=1)

        tk.Label(
            self.qs_frame,
            text="Game Mode / Performance profiles: Unavailable (deferred)",
            font=("Segoe UI", 7),
            fg="#64748b",
            bg="#0c1428",
        ).pack(anchor="w", pady=(4, 6))

        aud_hdr = tk.Frame(self.qs_frame, bg="#0c1428")
        aud_hdr.pack(fill="x", pady=(4, 0))
        self.lbl_qs_vol = tk.Label(aud_hdr, text="Volume: N/A", font=("Segoe UI", 8, "bold"), fg="#8ea4c8", bg="#0c1428")
        self.lbl_qs_vol.pack(side="left")
        self.btn_qs_mute = tk.Button(
            aud_hdr, text="Mute", font=("Segoe UI", 7), bg="#16223d", fg="#c2d5ee",
            relief="flat", padx=6, command=self._qs_toggle_mute,
        )
        self.btn_qs_mute.pack(side="right")
        self.qs_vol_scale = tk.Scale(
            self.qs_frame, from_=0, to=100, orient="horizontal", showvalue=False,
            bg="#0c1428", fg="#00d2ff", troughcolor="#16223d", highlightthickness=0,
            command=self._qs_set_volume,
        )
        self.qs_vol_scale.pack(fill="x")

        self.lbl_qs_bri = tk.Label(self.qs_frame, text="Brightness: N/A", font=("Segoe UI", 8, "bold"), fg="#8ea4c8", bg="#0c1428")
        self.lbl_qs_bri.pack(anchor="w", pady=(6, 0))
        self.qs_bri_scale = tk.Scale(
            self.qs_frame, from_=5, to=100, orient="horizontal", showvalue=False,
            bg="#0c1428", fg="#00d2ff", troughcolor="#16223d", highlightthickness=0,
            command=self._qs_set_brightness,
        )
        self.qs_bri_scale.pack(fill="x")

        tk.Label(self.qs_frame, text="Visual Profile:", font=("Segoe UI", 9, "bold"), fg="#8ea4c8", bg="#0c1428").pack(
            anchor="w", pady=(8, 3)
        )
        p_frame = tk.Frame(self.qs_frame, bg="#0c1428")
        p_frame.pack(fill="x")

        tk.Button(
            p_frame, text="Giri Classic", font=("Segoe UI", 8),
            bg="#1b2a47" if self.profile == "classic" else "#10182c",
            fg="#00d2ff" if self.profile == "classic" else "#8ea4c8",
            relief="flat", command=lambda: self.switch_profile("classic"),
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            p_frame, text="Giri Modern", font=("Segoe UI", 8),
            bg="#0066ff" if self.profile == "modern" else "#10182c",
            fg="#ffffff" if self.profile == "modern" else "#8ea4c8",
            relief="flat", command=lambda: self.switch_profile("modern"),
        ).pack(side="left", expand=True, fill="x", padx=2)

        tk.Label(self.qs_frame, text="Theme Mode:", font=("Segoe UI", 9, "bold"), fg="#8ea4c8", bg="#0c1428").pack(
            anchor="w", pady=(8, 3)
        )
        t_frame = tk.Frame(self.qs_frame, bg="#0c1428")
        t_frame.pack(fill="x")

        cur_theme = self.wallpaper_config.get("theme", "dark")
        self.btn_theme_dark = tk.Button(
            t_frame, text="Dark", font=("Segoe UI", 8, "bold" if cur_theme == "dark" else "normal"),
            bg="#1b2a47" if cur_theme == "dark" else "#10182c",
            fg="#00d2ff" if cur_theme == "dark" else "#8ea4c8",
            relief="flat", command=lambda: self.switch_theme("dark"),
        )
        self.btn_theme_dark.pack(side="left", expand=True, fill="x", padx=2)

        self.btn_theme_light = tk.Button(
            t_frame, text="Light", font=("Segoe UI", 8, "bold" if cur_theme == "light" else "normal"),
            bg="#e2e8f0" if cur_theme == "light" else "#10182c",
            fg="#0f172a" if cur_theme == "light" else "#8ea4c8",
            relief="flat", command=lambda: self.switch_theme("light"),
        )
        self.btn_theme_light.pack(side="left", expand=True, fill="x", padx=2)

        pwr_f = tk.Frame(self.qs_frame, bg="#0c1428")
        pwr_f.pack(fill="x", side="bottom", pady=(8, 0))
        tk.Button(pwr_f, text="Lock", font=("Segoe UI", 8), bg="#0f172a", fg="#c2d5ee", relief="flat", command=self.action_lock).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(pwr_f, text="Log Out", font=("Segoe UI", 8), bg="#0f172a", fg="#c2d5ee", relief="flat", command=self.action_logout).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(pwr_f, text="Reboot", font=("Segoe UI", 8), bg="#0f172a", fg="#ffaa44", relief="flat", command=self.action_reboot).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(pwr_f, text="Power", font=("Segoe UI", 8, "bold"), bg="#2a1418", fg="#ff5555", relief="flat", command=self.action_shutdown).pack(side="left", expand=True, fill="x", padx=2)

        self._qs_updating = False
        if not self.non_interactive:
            self.refresh_quick_settings()

    def refresh_quick_settings(self):
        """Refreshes Quick Settings controls from real system state; never fakes unavailable hardware."""
        if sys_status is None:
            return
        self._qs_updating = True
        try:
            net = sys_status.get_network_status()
            if not net["available"]:
                self.btn_qs_wifi.config(text="Wi-Fi: Unavailable", bg="#10182c", fg="#64748b", state="disabled")
            elif net.get("wifi_enabled") is False:
                self.btn_qs_wifi.config(text="Wi-Fi: Off", bg="#16223d", fg="#8ea4c8", state="normal")
            elif net["connected"]:
                self.btn_qs_wifi.config(text=f"Net: {net['name'][:12]}", bg="#0066ff", fg="#ffffff", state="normal")
            else:
                self.btn_qs_wifi.config(text="Wi-Fi: Disconnected", bg="#16223d", fg="#c2d5ee", state="normal")

            bt = sys_status.get_bluetooth_status()
            if not bt["available"]:
                self.btn_qs_bt.config(text="BT: Unavailable", bg="#10182c", fg="#64748b", state="disabled")
            elif bt["powered"]:
                self.btn_qs_bt.config(text="Bluetooth: On", bg="#0066ff", fg="#ffffff", state="normal")
            else:
                self.btn_qs_bt.config(text="Bluetooth: Off", bg="#16223d", fg="#c2d5ee", state="normal")

            dnd = sys_status.get_dnd_status()
            if not dnd["available"]:
                self.btn_qs_dnd.config(text="DND: Unavailable", bg="#10182c", fg="#64748b", state="disabled")
            else:
                self.dnd_active = bool(dnd["paused"])
                self.btn_qs_dnd.config(
                    text="DND: On" if self.dnd_active else "DND: Off",
                    bg="#0066ff" if self.dnd_active else "#16223d",
                    fg="#ffffff" if self.dnd_active else "#c2d5ee",
                    state="normal",
                )

            aud = sys_status.get_audio_status()
            if not aud["available"]:
                self.lbl_qs_vol.config(text="Volume: Unavailable")
                self.qs_vol_scale.config(state="disabled")
                self.btn_qs_mute.config(state="disabled")
            else:
                label = "Muted" if aud["muted"] else f"{aud['volume']}%"
                self.lbl_qs_vol.config(text=f"Volume: {label}")
                self.qs_vol_scale.config(state="normal")
                self.qs_vol_scale.set(min(100, aud["volume"]))
                self.btn_qs_mute.config(state="normal", text="Unmute" if aud["muted"] else "Mute")

            bri = sys_status.get_brightness_status()
            if not bri["available"]:
                self.lbl_qs_bri.config(text="Brightness: Unavailable")
                self.qs_bri_scale.config(state="disabled")
            else:
                self.lbl_qs_bri.config(text=f"Brightness: {bri['percent']}%")
                self.qs_bri_scale.config(state="normal")
                self.qs_bri_scale.set(bri["percent"])
        finally:
            self._qs_updating = False

    def _qs_toggle_wifi(self):
        if sys_status is None:
            return
        net = sys_status.get_network_status()
        if not net["available"] or net.get("wifi_enabled") is None:
            return
        sys_status.set_wifi_enabled(not net["wifi_enabled"])
        self.refresh_quick_settings()
        self.refresh_telemetry()

    def _qs_toggle_bt(self):
        if sys_status is None:
            return
        bt = sys_status.get_bluetooth_status()
        if not bt["available"]:
            return
        sys_status.set_bluetooth_enabled(not bt["powered"])
        self.refresh_quick_settings()

    def _qs_toggle_nightlight(self):
        self.toggle_night_light()

    def _qs_toggle_dnd(self):
        self.toggle_dnd()
        self.refresh_quick_settings()

    def _qs_toggle_mute(self):
        if sys_status is None:
            return
        sys_status.toggle_audio_mute()
        self.refresh_quick_settings()
        self.refresh_telemetry()

    def _qs_set_volume(self, value):
        if getattr(self, "_qs_updating", False) or sys_status is None:
            return
        sys_status.set_audio_volume(int(float(value)))
        self.lbl_qs_vol.config(text=f"Volume: {int(float(value))}%")

    def _qs_set_brightness(self, value):
        if getattr(self, "_qs_updating", False) or sys_status is None:
            return
        ok, _ = sys_status.set_brightness_percent(int(float(value)))
        if ok:
            self.lbl_qs_bri.config(text=f"Brightness: {int(float(value))}%")

    def _topbar_audio_click(self):
        if sys_status is not None and sys_status.get_audio_status()["available"]:
            sys_status.toggle_audio_mute()
            self.refresh_telemetry()
        else:
            self.toggle_quick_settings()

    def _withdraw_overlay(self, win):
        if win and win.winfo_exists():
            win._glx_synced_wid = None
            win._glx_sync_pending = False
            win.withdraw()

    def _present_overlay(self, win, role, geom_fn):
        if not win or not win.winfo_exists():
            return
        sw, _ = self._query_screen_size()
        w, h, x, y = geom_fn()
        win.geometry(f"{w}x{h}+{x}+{y}")
        win.update_idletasks()
        self._x11.apply_role(win, role, screen_w=sw)
        if not self.non_interactive:
            win.deiconify()
            win.lift()
            win.update_idletasks()
            self._x11.enforce_post_map_stacking(win, role)
            self._schedule_glx_post_map_sync(win, geom_fn, role=role)

    def toggle_launcher(self):
        if self.launcher_open:
            self._withdraw_overlay(self.launcher_win)
            self.launcher_open = False
        else:
            if self.quick_settings_open:
                self.toggle_quick_settings()
            self._present_overlay(self.launcher_win, "launcher", self._launcher_geometry)
            if not self.non_interactive:
                try:
                    self.launcher_win.focus_force()
                    self.search_entry.focus_set()
                except tk.TclError:
                    pass
            self.launcher_open = True

    def toggle_quick_settings(self):
        if self.quick_settings_open:
            self._withdraw_overlay(self.qs_win)
            self.quick_settings_open = False
        else:
            if self.launcher_open:
                self.toggle_launcher()
            if not self.non_interactive:
                self.refresh_quick_settings()
            self._present_overlay(self.qs_win, "quick_settings", self._qs_geometry)
            self.quick_settings_open = True

    def get_shell_surfaces(self):
        """Returns independent shell window descriptors for verification and EWMH tests."""
        return {
            "desktop": {"title": "Giri Space — Desktop Environment", "role": "desktop", "window": self},
            "topbar": {"title": "Giri Top Bar", "role": "topbar", "window": self.topbar_win},
            "dock": {"title": "Giri Floating Dock", "role": "dock", "window": self.dock_win},
            "launcher": {"title": "Giri Launcher", "role": "launcher", "window": self.launcher_win},
            "quick_settings": {"title": "Giri Quick Settings", "role": "quick_settings", "window": self.qs_win},
        }

    def switch_space(self, num):
        self.active_space = num
        for n, btn in self.space_btns:
            if n == num:
                btn.config(bg="#16223d", fg="#ffffff")
            else:
                btn.config(bg=self.colors["topbar_bg"], fg="#8ea4c8")
        if not self.non_interactive and self._win_tracker and self._win_tracker.available:
            self._win_tracker.switch_desktop(num - 1)
        self.draw_wallpaper()

    def switch_profile(self, profile):
        self.profile = profile
        tier_text = "CLASSIC" if self.profile == "classic" else "MODERN"
        self.lbl_tier.config(
            text=f" {tier_text} ",
            bg="#0066ff" if self.profile == "modern" else "#1b2a47",
            fg="#ffffff" if self.profile == "modern" else "#00d2ff",
        )
        self.draw_wallpaper()
        if self.quick_settings_open:
            self.toggle_quick_settings()

    def switch_theme(self, theme):
        self.theme = theme
        self.wallpaper_config["theme"] = theme

        if self.wallpaper_config.get("auto_switch_theme", True):
            target_wp = "giri-os-default-light.png" if theme == "light" else "giri-os-default-dark.png"
            full_path = os.path.join(WALLPAPER_DIR, target_wp)
            if not os.path.isfile(full_path):
                full_path = os.path.join("/usr/share/backgrounds", target_wp)
            if os.path.isfile(full_path):
                self.wallpaper_config["current_wallpaper"] = full_path
                self.wallpaper_config["current_name"] = f"Giri OS — {theme.capitalize()} Edition"
                self.wallpaper_config["is_solid_color"] = False
                for s in ["1", "2", "3", "4"]:
                    self.wallpaper_config["per_space"][s] = full_path

        if hasattr(self, "btn_theme_dark") and hasattr(self, "btn_theme_light"):
            self.btn_theme_dark.config(
                bg="#1b2a47" if theme == "dark" else "#10182c",
                fg="#00d2ff" if theme == "dark" else "#8ea4c8",
                font=("Segoe UI", 9, "bold" if theme == "dark" else "normal"),
            )
            self.btn_theme_light.config(
                bg="#e2e8f0" if theme == "light" else "#10182c",
                fg="#0f172a" if theme == "light" else "#8ea4c8",
                font=("Segoe UI", 9, "bold" if theme == "light" else "normal"),
            )

        self.draw_wallpaper()
        self._save_wallpaper_config()
        if self.quick_settings_open:
            self.toggle_quick_settings()

    def launch_app(self, name, candidates=None):
        if self.launcher_open:
            self.toggle_launcher()

        if "Control" in name:
            self.open_control_center()
            return
        if "Search" in name:
            self.launch_quick_search()
            return
        if "Snip" in name:
            self.launch_screen_snip()
            return
        if "Night" in name:
            self.toggle_night_light()
            return

        app_commands = {
            "Terminal": ["kitty", "xterm", "xfce4-terminal", "gnome-terminal"],
            "Files": ["thunar", "pcmanfm", "nautilus"],
            "Text Editor": ["mousepad", "gedit", "featherpad"],
            "System Monitor": ["xfce4-taskmanager", "gnome-system-monitor"],
            "Image Viewer": ["viewnior", "eog"],
        }

        cmds = list(candidates) if candidates else []
        if not cmds:
            for key, c_list in app_commands.items():
                if key.lower() in name.lower():
                    cmds = c_list
                    break

        for cmd in cmds:
            if shutil.which(cmd):
                if sys_status is not None:
                    ok, _ = sys_status.launch_argv_safely([cmd])
                    if ok:
                        return
                else:
                    try:
                        subprocess.Popen([cmd], shell=False)
                        return
                    except OSError:
                        pass

        messagebox.showwarning(
            "Application Unavailable",
            f"{name} is not installed or no matching executable was found.",
        )

    def open_control_center(self):
        if GiriControlCenter:
            GiriControlCenter(self)
        else:
            messagebox.showinfo("Giri Control", "Opening Giri Control Center...")

    def launch_quick_search(self):
        """Launches the universal HUD search and calculator runner."""
        search_script = os.path.join(ROOT_DIR, "desktop", "giri-space", "launcher", "quick_search.py")
        if os.path.isfile(search_script):
            try:
                subprocess.Popen([sys.executable, search_script])
            except Exception as e:
                print(f"Error launching quick search: {e}")

    def launch_screen_snip(self):
        """Launches the interactive screen snipping tool."""
        snip_script = os.path.join(ROOT_DIR, "desktop", "giri-space", "shortcuts", "giri_snip.py")
        if os.path.isfile(snip_script):
            try:
                subprocess.Popen([sys.executable, snip_script])
            except Exception as e:
                print(f"Error launching screen snip: {e}")

    def toggle_night_light(self):
        """Toggles circadian display color temperature (Daylight vs Warm Night)."""
        nl_script = os.path.join(ROOT_DIR, "desktop", "giri-space", "shell", "giri_nightlight.py")
        if os.path.isfile(nl_script):
            try:
                subprocess.run([sys.executable, nl_script, "--toggle"], check=False)
            except Exception as e:
                print(f"Error toggling night light: {e}")

    def toggle_dnd(self):
        """Toggles Do Not Disturb via dunstctl; reports honestly if unavailable."""
        if sys_status is not None:
            cur = sys_status.get_dnd_status()
            if not cur["available"]:
                if hasattr(self, "btn_dnd") and self.btn_dnd.winfo_exists():
                    self.btn_dnd.config(text="DND: N/A", fg="#64748b")
                return
            target = not bool(cur["paused"])
            ok, _ = sys_status.set_dnd_enabled(target)
            if ok:
                self.dnd_active = target
                if hasattr(self, "btn_dnd") and self.btn_dnd.winfo_exists():
                    self.btn_dnd.config(
                        text="DND" if self.dnd_active else "Alerts",
                        bg="#0066ff" if self.dnd_active else "#101a33",
                        fg="#ffffff" if self.dnd_active else "#8ea4c8",
                    )
            return
        self.dnd_active = not getattr(self, "dnd_active", False)
        if shutil.which("dunstctl"):
            try:
                subprocess.run(["dunstctl", "set-paused", "true" if self.dnd_active else "false"], check=False)
            except Exception:
                pass

    # =========================================================================
    # Session Management & Power Actions
    # =========================================================================
    def show_session_dialog(self):
        """Displays a clean modal dialog for Lock, Log Out, Reboot, and Shutdown."""
        dialog = tk.Toplevel(self)
        dialog.title("Session Actions")
        dialog.geometry("380x280")
        dialog.resizable(False, False)
        dialog.configure(bg="#0a1020")
        dialog.grab_set()

        sw, sh = self._query_screen_size()
        x = max(0, (sw - 380) // 2)
        y = max(0, (sh - 280) // 2)
        dialog.geometry(f"380x280+{x}+{y}")
        dialog.lift()

        tk.Label(
            dialog,
            text="Giri OS Session Control",
            font=("Segoe UI", 13, "bold"),
            fg="#00d2ff",
            bg="#0a1020",
        ).pack(pady=(16, 6))

        tk.Label(
            dialog,
            text="Select an action to perform on your active session:",
            font=("Segoe UI", 9),
            fg="#8ea4c8",
            bg="#0a1020",
        ).pack(pady=(0, 14))

        actions = [
            ("🔒 Lock Session", "#0f172a", "#c2d5ee", lambda: [dialog.destroy(), self.action_lock()]),
            ("🚪 Log Out", "#0f172a", "#c2d5ee", lambda: [dialog.destroy(), self.action_logout()]),
            ("↺ Restart System", "#1b2a47", "#ffaa44", lambda: [dialog.destroy(), self.action_reboot()]),
            ("⏻ Shut Down", "#2a1418", "#ff5555", lambda: [dialog.destroy(), self.action_shutdown()]),
        ]

        for text, bg, fg, cmd in actions:
            btn = tk.Button(
                dialog,
                text=text,
                font=("Segoe UI", 10, "bold" if "Shut" in text or "Restart" in text else "normal"),
                bg=bg,
                fg=fg,
                activebackground="#1e293b",
                activeforeground="#ffffff",
                relief="flat",
                pady=6,
                command=cmd,
            )
            btn.pack(fill="x", padx=30, pady=4)

        tk.Button(
            dialog,
            text="Cancel",
            font=("Segoe UI", 9),
            bg="#0a1020",
            fg="#64748b",
            activeforeground="#94a3b8",
            relief="flat",
            command=dialog.destroy,
        ).pack(pady=(8, 0))

    def _resolve_giri_lock(self):
        candidates = [
            shutil.which("giri-lock"),
            os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri-lock"),
            "/usr/share/giri-space/session/giri-lock",
        ]
        for path in candidates:
            if path and os.path.isfile(path) and os.access(path, os.X_OK):
                return path
        return None

    def action_lock(self):
        """Engages fail-closed secure session locking via giri-lock / i3lock (PAM). Never shows fake locked dialog."""
        lock_bin = self._resolve_giri_lock()
        if lock_bin:
            try:
                res = subprocess.run([lock_bin], check=False)
                if res.returncode == 0:
                    return
                messagebox.showerror(
                    "Session Lock Failed",
                    f"Secure locker exited with error code {res.returncode}.\nThe session was NOT locked.",
                )
                return
            except OSError as exc:
                messagebox.showerror(
                    "Session Lock Failed",
                    f"Failed to invoke secure locker:\n{exc}\nThe session was NOT locked.",
                )
                return
        messagebox.showerror(
            "Session Lock Unavailable",
            "No secure locker (giri-lock / i3lock) is installed.\nThe session was NOT locked.",
        )

    def action_logout(self):
        if messagebox.askyesno("Confirm Log Out", "Are you sure you want to log out of Giri OS?"):
            session_id = os.environ.get("XDG_SESSION_ID", "").strip()
            if session_id and shutil.which("loginctl"):
                try:
                    res = subprocess.run(["loginctl", "terminate-session", session_id], check=False)
                    if res.returncode == 0:
                        return
                except OSError:
                    pass
            self.destroy()

    def action_reboot(self):
        if messagebox.askyesno("Confirm Restart", "Are you sure you want to restart the computer?"):
            for cmd in [["systemctl", "reboot"], ["reboot"]]:
                if shutil.which(cmd[0]):
                    try:
                        res = subprocess.run(cmd, check=False)
                        if res.returncode == 0:
                            return
                    except OSError:
                        pass
            messagebox.showerror("Restart Failed", "Could not initiate system restart via systemctl.")

    def action_shutdown(self):
        if messagebox.askyesno("Confirm Shut Down", "Are you sure you want to shut down Giri OS?"):
            for cmd in [["systemctl", "poweroff"], ["poweroff"], ["shutdown", "-h", "now"]]:
                if shutil.which(cmd[0]):
                    try:
                        res = subprocess.run(cmd, check=False)
                        if res.returncode == 0:
                            return
                    except OSError:
                        pass
            messagebox.showerror("Shutdown Failed", "Could not initiate system shutdown via systemctl.")

    def refresh_telemetry(self):
        """Updates Topbar with real CPU, RAM, network, audio, and battery readings."""
        if sys_status is None:
            return
        cpu = sys_status.get_cpu_percent()
        if hasattr(self, "lbl_cpu") and self.lbl_cpu.winfo_exists():
            self.lbl_cpu.config(text=f"CPU: {cpu:.0f}%" if cpu is not None else "CPU: N/A")

        ram = sys_status.get_ram_usage()
        if hasattr(self, "lbl_ram") and self.lbl_ram.winfo_exists():
            if ram is not None:
                used_mb, total_mb, _ = ram
                self.lbl_ram.config(text=f"RAM: {used_mb}/{total_mb} MB")
            else:
                self.lbl_ram.config(text="RAM: N/A")

        net = sys_status.get_network_status()
        if hasattr(self, "lbl_net") and self.lbl_net.winfo_exists():
            if not net["available"]:
                self.lbl_net.config(text="Net: N/A", fg="#64748b")
            elif net["connected"]:
                self.lbl_net.config(text=f"Net: {net['name'][:12]}", fg="#00d2ff")
            else:
                self.lbl_net.config(text="Net: Off", fg="#8ea4c8")

        aud = sys_status.get_audio_status()
        if hasattr(self, "btn_audio") and self.btn_audio.winfo_exists():
            if not aud["available"]:
                self.btn_audio.config(text="Vol: N/A", fg="#64748b")
            elif aud["muted"]:
                self.btn_audio.config(text="Vol: Muted", fg="#ffaa44")
            else:
                self.btn_audio.config(text=f"Vol: {aud['volume']}%", fg="#c2d5ee")

        bat = sys_status.get_battery_status()
        if hasattr(self, "lbl_battery") and self.lbl_battery.winfo_exists():
            if bat["available"]:
                self.lbl_battery.config(text=f"Bat: {bat['percent']}%", fg="#c2d5ee")
                if not self.lbl_battery.winfo_manager():
                    self.lbl_battery.pack(side="left", padx=4, before=self.btn_dnd)
            elif self.lbl_battery.winfo_manager():
                self.lbl_battery.pack_forget()

    def start_telemetry_timer(self):
        def _tick():
            if self._shutting_down or not self.winfo_exists():
                return
            self.refresh_telemetry()
            self._telemetry_after_id = self.after(3000, _tick)

        _tick()

    def start_window_tracker_timer(self):
        def _tick():
            if self._shutting_down or not self.winfo_exists():
                return
            self.refresh_running_windows()
            self._window_after_id = self.after(1000, _tick)

        _tick()

    def start_clock_timer(self):
        def update():
            if self._shutting_down or not self.winfo_exists():
                return
            if hasattr(self, "lbl_clock") and self.lbl_clock.winfo_exists():
                now_str = time.strftime("%a %b %d  •  %H:%M:%S")
                self.lbl_clock.config(text=now_str)
            self._clock_after_id = self.after(1000, update)

        update()

    def destroy(self):
        self._shutting_down = True
        for attr in ("_clock_after_id", "_telemetry_after_id", "_window_after_id"):
            aid = getattr(self, attr, None)
            if aid is not None:
                try:
                    self.after_cancel(aid)
                except Exception:
                    pass
                setattr(self, attr, None)
        for win, aid in list(self._pending_sync_ids):
            try:
                if win.winfo_exists():
                    win.after_cancel(aid)
            except Exception:
                pass
        self._pending_sync_ids.clear()
        super().destroy()


if __name__ == "__main__":
    profile_arg = "classic"
    if "--profile" in sys.argv:
        idx = sys.argv.index("--profile")
        if idx + 1 < len(sys.argv):
            profile_arg = sys.argv[idx + 1]

    if "--verify" in sys.argv:
        app = GiriSpaceDesktop(profile=profile_arg, non_interactive=True)
        print(
            f"Giri Space Desktop shell ({profile_arg.upper()} profile) with session manager and shortcuts verified successfully."
        )
        app.destroy()
    else:
        app = GiriSpaceDesktop(profile=profile_arg)
        app.mainloop()
