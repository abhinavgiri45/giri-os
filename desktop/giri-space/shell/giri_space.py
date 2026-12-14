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


# Import local control center
sys.path.insert(0, ROOT_DIR)
try:
    import importlib.util

    cc_path = os.path.join(os.path.dirname(__file__), "..", "control-center", "control_center.py")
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
    QS_WIDTH = 320
    QS_HEIGHT = 360

    def __init__(self, profile="classic", non_interactive=False):
        super().__init__()
        self.profile = profile.lower()
        self.non_interactive = non_interactive
        self._shutting_down = False
        self._clock_after_id = None
        self._pending_sync_ids = set()
        self._x11 = _X11EwmhHelper()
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

        # System state
        self.active_space = 1
        self.launcher_open = False
        self.quick_settings_open = False
        self.running_apps = {"Giri Files", "Giri Control"}
        self.selected_category = "All"

        # Palette definition
        self.colors = {
            "bg_dark": "#050811",
            "topbar_bg": "#0a1020",
            "dock_bg": "#0c1428",
            "dock_border": "#1c2b4d",
            "pane_tl": "#00d2ff",
            "pane_tr": "#0066ff",
            "pane_bl": "#7928ca",
            "pane_br": "#a855f7",
            "text_light": "#e2e8f0",
            "text_muted": "#8ea4c8",
        }

        self.wallpaper_config = self._load_wallpaper_config()
        self.bg_photo = None

        self.setup_desktop()
        self.setup_keyboard_shortcuts()
        self.start_clock_timer()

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
            self.right_frame, text="CPU: 5%", font=("Segoe UI", 9), fg="#8ea4c8", bg=self.colors["topbar_bg"]
        )
        self.lbl_cpu.pack(side="left", padx=6)

        self.lbl_ram = tk.Label(
            self.right_frame, text="RAM: 410 MB", font=("Segoe UI", 9), fg="#8ea4c8", bg=self.colors["topbar_bg"]
        )
        self.lbl_ram.pack(side="left", padx=6)

        self.btn_qs = tk.Button(
            self.right_frame,
            text=" ⚙️ ",
            font=("Segoe UI", 10),
            bg="#101a33",
            fg=self.colors["pane_tl"],
            activebackground="#1a274c",
            relief="flat",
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
            ("G", "Giri Launch", self.toggle_launcher),
            ("📁", "Giri Files", lambda: self.launch_app("Giri Files")),
            ("🌉", "Giri Bridge", lambda: self.launch_app("Giri Bridge")),
            ("🎮", "Giri Gaming", lambda: self.launch_app("Giri Gaming")),
            ("💻", "Terminal", lambda: self.launch_app("Terminal")),
            ("⚙️", "Giri Control", self.open_control_center),
            ("🔄", "Giri Update", lambda: self.launch_app("Giri Update")),
        ]

        self.dock_dots = {}
        for icon, name, action in self.dock_items:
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

            is_running = name in self.running_apps
            dot = tk.Label(
                f,
                text="•" if is_running else " ",
                font=("Segoe UI", 8),
                fg=self.colors["pane_tl"],
                bg=self.colors["dock_bg"],
            )
            dot.pack(side="bottom")
            self.dock_dots[name] = dot

    def update_dock_indicators(self):
        for name, dot in self.dock_dots.items():
            is_running = name in self.running_apps
            dot.config(text="•" if is_running else " ")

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
        self.search_entry.bind("<KeyRelease>", self.filter_apps)

        cat_frame = tk.Frame(self.launcher_frame, bg="#0a1020")
        cat_frame.pack(fill="x", pady=(0, 8))

        self.categories = ["All", "System", "Dev", "Media", "Settings", "Bridge"]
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

        self.apps = [
            ("📁 Giri Files", "File Manager & Storage Browser", "System"),
            ("🌉 Giri Bridge", "Windows Application Compatibility (.exe)", "Bridge"),
            ("🎮 Giri Gaming Dashboard", "Steam, GameMode & Controller Manager", "Media"),
            ("⚙️ Giri Control", "System Settings, Display & Hardware", "Settings"),
            ("🔄 Giri Update", "Debian Package & Kernel Updater", "System"),
            ("💻 Giri Terminal", "Bash Console & Shell Utilities", "Dev"),
            ("🌐 Giri Browser", "Secure Web Browser", "Media"),
            ("📝 Text Editor", "Lightweight Code & Document Editor", "Dev"),
            ("📊 System Monitor", "Live CPU, Memory & Disk Activity", "System"),
            ("📦 Software Center", "Install & Manage Debian Packages", "System"),
        ]
        self.populate_apps(self.apps)

        pwr_footer = tk.Frame(self.launcher_frame, bg="#060c18", pady=6)
        pwr_footer.pack(fill="x", side="bottom")

        tk.Button(
            pwr_footer, text="🔒 Lock", font=("Segoe UI", 8), bg="#0f172a", fg="#c2d5ee", relief="flat", command=self.action_lock
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            pwr_footer, text="🚪 Log Out", font=("Segoe UI", 8), bg="#0f172a", fg="#c2d5ee", relief="flat", command=self.action_logout
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            pwr_footer, text="↺ Reboot", font=("Segoe UI", 8), bg="#0f172a", fg="#ffaa44", relief="flat", command=self.action_reboot
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            pwr_footer,
            text="⏻ Shut Down",
            font=("Segoe UI", 8, "bold"),
            bg="#1a1216",
            fg="#ff5555",
            relief="flat",
            command=self.action_shutdown,
        ).pack(side="left", expand=True, fill="x", padx=2)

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

        for item in app_list:
            name, desc = item[0], item[1]
            btn = tk.Button(
                self.app_list_frame,
                text=f"{name}\n   {desc}",
                font=("Segoe UI", 9),
                justify="left",
                anchor="w",
                bg="#0f172a",
                fg="#c2d5ee",
                activebackground="#162447",
                activeforeground="#00d2ff",
                relief="flat",
                padx=8,
                pady=4,
                command=lambda n=name: self.launch_app(n),
            )
            btn.pack(fill="x", pady=2)

    def filter_apps(self, event=None):
        query = self.search_entry.get().lower().strip()
        filtered = []
        for item in self.apps:
            name, desc, cat = item[0], item[1], item[2]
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
            pady=16,
        )
        self.qs_frame.pack(fill="both", expand=True)

        tk.Label(self.qs_frame, text="Quick Settings", font=("Segoe UI", 12, "bold"), fg="#ffffff", bg="#0c1428").pack(
            anchor="w", pady=(0, 10)
        )

        toggles = [
            ("📶 Wi-Fi: Connected", True),
            ("🎮 Game Mode: Ready", True),
            ("🌙 Night Light", False),
            ("⚡ High Performance", False),
        ]
        grid_f = tk.Frame(self.qs_frame, bg="#0c1428")
        grid_f.pack(fill="x", pady=4)

        for i, (text, active) in enumerate(toggles):
            btn = tk.Button(
                grid_f,
                text=text,
                font=("Segoe UI", 9, "bold" if active else "normal"),
                bg="#0066ff" if active else "#16223d",
                fg="#ffffff" if active else "#8ea4c8",
                activebackground="#0088ff",
                relief="flat",
                padx=8,
                pady=8,
            )
            btn.grid(row=i // 2, column=i % 2, sticky="ew", padx=4, pady=4)
        grid_f.grid_columnconfigure(0, weight=1)
        grid_f.grid_columnconfigure(1, weight=1)

        tk.Label(self.qs_frame, text="Visual Profile:", font=("Segoe UI", 10, "bold"), fg="#8ea4c8", bg="#0c1428").pack(
            anchor="w", pady=(10, 4)
        )
        p_frame = tk.Frame(self.qs_frame, bg="#0c1428")
        p_frame.pack(fill="x")

        tk.Button(
            p_frame,
            text="Giri Classic",
            font=("Segoe UI", 9),
            bg="#1b2a47" if self.profile == "classic" else "#10182c",
            fg="#00d2ff" if self.profile == "classic" else "#8ea4c8",
            relief="flat",
            command=lambda: self.switch_profile("classic"),
        ).pack(side="left", expand=True, fill="x", padx=2)
        tk.Button(
            p_frame,
            text="Giri Modern",
            font=("Segoe UI", 9),
            bg="#0066ff" if self.profile == "modern" else "#10182c",
            fg="#ffffff" if self.profile == "modern" else "#8ea4c8",
            relief="flat",
            command=lambda: self.switch_profile("modern"),
        ).pack(side="left", expand=True, fill="x", padx=2)

        tk.Label(self.qs_frame, text="Theme Mode:", font=("Segoe UI", 10, "bold"), fg="#8ea4c8", bg="#0c1428").pack(
            anchor="w", pady=(10, 4)
        )
        t_frame = tk.Frame(self.qs_frame, bg="#0c1428")
        t_frame.pack(fill="x")

        cur_theme = self.wallpaper_config.get("theme", "dark")
        self.btn_theme_dark = tk.Button(
            t_frame,
            text="🌙 Dark",
            font=("Segoe UI", 9, "bold" if cur_theme == "dark" else "normal"),
            bg="#1b2a47" if cur_theme == "dark" else "#10182c",
            fg="#00d2ff" if cur_theme == "dark" else "#8ea4c8",
            relief="flat",
            command=lambda: self.switch_theme("dark"),
        )
        self.btn_theme_dark.pack(side="left", expand=True, fill="x", padx=2)

        self.btn_theme_light = tk.Button(
            t_frame,
            text="☀ Light",
            font=("Segoe UI", 9, "bold" if cur_theme == "light" else "normal"),
            bg="#e2e8f0" if cur_theme == "light" else "#10182c",
            fg="#0f172a" if cur_theme == "light" else "#8ea4c8",
            relief="flat",
            command=lambda: self.switch_theme("light"),
        )
        self.btn_theme_light.pack(side="left", expand=True, fill="x", padx=2)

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

    def launch_app(self, name):
        clean_name = name.split(" ", 1)[-1]
        self.running_apps.add(clean_name)
        self.update_dock_indicators()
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
            "Terminal": ["kitty", "xterm", "xfce4-terminal", "gnome-terminal", "powershell.exe", "cmd.exe"],
            "Files": ["thunar", "pcmanfm", "nautilus", "explorer.exe"],
            "Text Editor": ["mousepad", "gedit", "featherpad", "notepad.exe"],
            "System Monitor": ["gnome-system-monitor", "htop", "taskmgr.exe"],
            "Browser": ["firefox", "chromium", "google-chrome"],
        }

        matched = False
        for key, cmds in app_commands.items():
            if key.lower() in name.lower():
                for cmd in cmds:
                    if shutil.which(cmd):
                        try:
                            subprocess.Popen([cmd])
                            matched = True
                            break
                        except Exception:
                            pass
                if matched:
                    break

        if not matched:
            messagebox.showinfo(
                "Giri Space Application",
                f"Application: {name}\nProfile: Giri {self.profile.capitalize()}\nStatus: Launched or registered in session.",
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
        """Toggles Do Not Disturb (Focus Mode) to mute desktop notifications."""
        self.dnd_active = not getattr(self, "dnd_active", False)
        if shutil.which("dunstctl"):
            try:
                subprocess.run(["dunstctl", "set-paused", "true" if self.dnd_active else "false"], check=False)
            except Exception:
                pass
        mode_str = "Enabled (Notifications Paused)" if self.dnd_active else "Disabled (Notifications Active)"
        print(f"[+] Do Not Disturb: {mode_str}")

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

    def action_lock(self):
        for cmd in [["loginctl", "lock-session"], ["xflock4"], ["slock"], ["i3lock"]]:
            if shutil.which(cmd[0]):
                try:
                    subprocess.run(cmd, check=True)
                    return
                except Exception:
                    pass
        messagebox.showinfo("Session Locked", "Giri OS session locked.")

    def action_logout(self):
        if messagebox.askyesno("Confirm Log Out", "Are you sure you want to log out of Giri OS?"):
            for cmd in [["loginctl", "terminate-user", os.environ.get("USER", "")], ["xfce4-session-logout", "--logout"]]:
                if cmd[0] and shutil.which(cmd[0]):
                    try:
                        subprocess.run(cmd, check=True)
                        return
                    except Exception:
                        pass
            self.destroy()

    def action_reboot(self):
        if messagebox.askyesno("Confirm Restart", "Are you sure you want to restart the computer?"):
            for cmd in [["systemctl", "reboot"], ["reboot"]]:
                if shutil.which(cmd[0]):
                    try:
                        subprocess.run(cmd, check=True)
                        return
                    except Exception:
                        pass
            messagebox.showinfo("System Reboot", "Reboot requested via systemctl.")

    def action_shutdown(self):
        if messagebox.askyesno("Confirm Shut Down", "Are you sure you want to shut down Giri OS?"):
            for cmd in [["systemctl", "poweroff"], ["poweroff"], ["shutdown", "-h", "now"]]:
                if shutil.which(cmd[0]):
                    try:
                        subprocess.run(cmd, check=True)
                        return
                    except Exception:
                        pass
            messagebox.showinfo("System Shutdown", "Shutdown requested via systemctl.")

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
        if self._clock_after_id is not None:
            try:
                self.after_cancel(self._clock_after_id)
            except Exception:
                pass
            self._clock_after_id = None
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
