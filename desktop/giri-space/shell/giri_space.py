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
SYS_WALLPAPER_DIR = "/usr/share/backgrounds/giri-os"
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


class _XVisualInfo(ctypes.Structure):
    _fields_ = [
        ("visual", ctypes.c_void_p),
        ("visualid", ctypes.c_ulong),
        ("screen", ctypes.c_int),
        ("depth", ctypes.c_int),
        ("klass", ctypes.c_int),
        ("red_mask", ctypes.c_ulong),
        ("green_mask", ctypes.c_ulong),
        ("blue_mask", ctypes.c_ulong),
        ("colormap_size", ctypes.c_int),
        ("bits_per_rgb", ctypes.c_int),
    ]


class _X11EwmhHelper:
    """Pure-ctypes X11/EWMH + XShape + compositor probe helper; safe no-op off X11."""

    _PROP_MODE_REPLACE = 0
    _XA_ATOM = 4
    _XA_CARDINAL = 6
    _CLIENT_MESSAGE = 33
    _EVENT_MASK = (1 << 20) | (1 << 19)  # SubstructureRedirectMask | SubstructureNotifyMask
    _SHAPE_BOUNDING = 0
    _SHAPE_INPUT = 2
    _SHAPE_SET = 0
    _TRUE_COLOR = 4

    def __init__(self):
        self.available = False
        self._x11 = None
        self._xext = None
        self._noop_err_cb = None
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
        x11.XDefaultScreen.restype = ctypes.c_int
        x11.XDefaultScreen.argtypes = [ctypes.c_void_p]
        x11.XInternAtom.restype = ctypes.c_ulong
        x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        x11.XGetSelectionOwner.restype = ctypes.c_ulong
        x11.XGetSelectionOwner.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x11.XGetWindowProperty.restype = ctypes.c_int
        x11.XGetWindowProperty.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_ulong,
            ctypes.c_long,
            ctypes.c_long,
            ctypes.c_int,
            ctypes.c_ulong,
            c_ulong_p,
            ctypes.POINTER(ctypes.c_int),
            c_ulong_p,
            c_ulong_p,
            ctypes.POINTER(ctypes.c_void_p),
        ]
        x11.XMatchVisualInfo.restype = ctypes.c_int
        x11.XMatchVisualInfo.argtypes = [
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.POINTER(_XVisualInfo),
        ]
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
        x11.XMoveResizeWindow.restype = ctypes.c_int
        x11.XMoveResizeWindow.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_uint,
            ctypes.c_uint,
        ]
        x11.XCreateBitmapFromData.restype = ctypes.c_ulong
        x11.XCreateBitmapFromData.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_char_p,
            ctypes.c_uint,
            ctypes.c_uint,
        ]
        x11.XFreePixmap.restype = ctypes.c_int
        x11.XFreePixmap.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x11.XFlush.restype = ctypes.c_int
        x11.XFlush.argtypes = [ctypes.c_void_p]
        x11.XSync.restype = ctypes.c_int
        x11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]

        err_cb_type = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)
        x11.XSetErrorHandler.restype = ctypes.c_void_p
        x11.XSetErrorHandler.argtypes = [ctypes.c_void_p]
        self._noop_err_cb = err_cb_type(lambda _dpy, _ev: 0)

        # Optional libXext for genuine XShapeCombineMask curved window silhouettes
        xext = None
        ext_name = ctypes.util.find_library("Xext") or "libXext.so.6"
        try:
            xext = ctypes.cdll.LoadLibrary(ext_name)
            xext.XShapeCombineMask.restype = None
            xext.XShapeCombineMask.argtypes = [
                ctypes.c_void_p,
                ctypes.c_ulong,
                ctypes.c_int,
                ctypes.c_int,
                ctypes.c_int,
                ctypes.c_ulong,
                ctypes.c_int,
            ]
        except Exception:
            xext = None

        self._x11 = x11
        self._xext = xext
        self.available = True

    def _with_display(self, fn):
        if not self.available:
            return None
        dpy = self._x11.XOpenDisplay(None)
        if not dpy:
            return None
        prev_handler = None
        if getattr(self, "_noop_err_cb", None) is not None and hasattr(self._x11, "XSetErrorHandler"):
            prev_handler = self._x11.XSetErrorHandler(ctypes.cast(self._noop_err_cb, ctypes.c_void_p))
        try:
            return fn(dpy)
        finally:
            if prev_handler is not None:
                try:
                    self._x11.XSync(dpy, 0)
                except Exception:
                    pass
                self._x11.XSetErrorHandler(prev_handler)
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
                        ["_NET_WM_STATE_STICKY", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER", "_NET_WM_STATE_ABOVE"],
                    )
                    # Reserve bottom workspace so maximized applications never cover or overlap the Dock.
                    end_x = max(0, int(screen_w) - 1) if screen_w else 1919
                    bottom_reserve = int(top_strut_h) if top_strut_h else 76
                    self._set_cardinal_prop(dpy, wid, "_NET_WM_STRUT", [0, 0, 0, bottom_reserve])
                    self._set_cardinal_prop(
                        dpy,
                        wid,
                        "_NET_WM_STRUT_PARTIAL",
                        [0, 0, 0, bottom_reserve, 0, 0, 0, 0, 0, 0, 0, end_x],
                    )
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

    def get_compositor_state(self):
        """
        Probes actual X11 compositor ownership (_NET_WM_CM_S0), backend root property
        (_GIRI_COMPOSITOR_BACKEND), and screen depth-32 support. Explicitly reports that
        Tk 8.6 windows use a 24-bit visual (tk_window_argb=False) so glass status stays honest.
        """
        base = {
            "x11_available": bool(self.available),
            "compositor_active": False,
            "backend": "none",
            "depth32_screen": False,
            "tk_window_argb": False,
            "blur_supported": False,
            "glass_mode": "uncomposited-opaque",
        }
        if not self.available or not hasattr(self._x11, "XGetSelectionOwner"):
            return base

        def _probe(dpy):
            st = dict(base)
            root = self._x11.XDefaultRootWindow(dpy)
            scr = self._x11.XDefaultScreen(dpy)
            cm_atom = self._x11.XInternAtom(dpy, f"_NET_WM_CM_S{scr}".encode("ascii"), 0)
            owner = self._x11.XGetSelectionOwner(dpy, cm_atom) if cm_atom else 0
            st["compositor_active"] = bool(owner)

            vinfo = _XVisualInfo()
            try:
                st["depth32_screen"] = bool(self._x11.XMatchVisualInfo(dpy, scr, 32, self._TRUE_COLOR, ctypes.byref(vinfo)))
            except Exception:
                st["depth32_screen"] = False

            if not st["compositor_active"]:
                return st

            backend = "unknown"
            b_atom = self._x11.XInternAtom(dpy, b"_GIRI_COMPOSITOR_BACKEND", 1)
            if b_atom:
                actual_type = ctypes.c_ulong()
                actual_fmt = ctypes.c_int()
                nitems = ctypes.c_ulong()
                bytes_after = ctypes.c_ulong()
                prop_ptr = ctypes.c_void_p()
                rc = self._x11.XGetWindowProperty(
                    dpy, root, b_atom, 0, 16, 0, 0,
                    ctypes.byref(actual_type), ctypes.byref(actual_fmt),
                    ctypes.byref(nitems), ctypes.byref(bytes_after), ctypes.byref(prop_ptr),
                )
                if rc == 0 and prop_ptr.value and nitems.value > 0:
                    try:
                        val = ctypes.string_at(prop_ptr.value, nitems.value).split(b"\x00", 1)[0].decode("utf-8", errors="ignore").strip().lower()
                        if val in ("glx", "xrender", "none"):
                            backend = val
                    finally:
                        self._x11.XFree(prop_ptr)
                elif prop_ptr.value:
                    self._x11.XFree(prop_ptr)
            st["backend"] = backend
            st["blur_supported"] = (backend == "glx")
            if backend == "glx":
                st["glass_mode"] = "glx-blur"
            elif backend == "xrender":
                st["glass_mode"] = "xrender-fallback"
            else:
                st["glass_mode"] = "compositor-unknown"
            return st

        return self._with_display(_probe) or base

    def apply_glass_properties(self, tk_window, role, compositor_state=None):
        """Sets or clears _GIRI_GLASS_NO_BLUR honestly based on real compositor backend."""
        if not self.available or not tk_window or not tk_window.winfo_exists():
            return
        if not hasattr(self._x11, "XChangeProperty") or not hasattr(self._x11, "XDeleteProperty"):
            return
        st = compositor_state if compositor_state is not None else self.get_compositor_state()
        no_blur = (role == "desktop") or (not st.get("blur_supported", False))
        inner_wid = tk_window.winfo_id()
        try:
            frame_hex = tk_window.wm_frame()
        except tk.TclError:
            frame_hex = "0x0"

        def _apply(dpy):
            for wid in self._resolve_wm_client(dpy, inner_wid, frame_hex):
                if no_blur:
                    self._set_cardinal_prop(dpy, wid, "_GIRI_GLASS_NO_BLUR", [1])
                else:
                    self._del_prop(dpy, wid, "_GIRI_GLASS_NO_BLUR")
            self._x11.XSync(dpy, 0)

        self._with_display(_apply)

    def apply_rounded_shape(self, tk_window, width, height, radius):
        """
        Applies a true rounded window silhouette at the OS/display-server level:
        - Linux X11: libXext XShapeCombineMask (ShapeBounding + ShapeInput)
        - Windows:   Win32 CreateRoundRectRgn + SetWindowRgn
        """
        if not tk_window or not tk_window.winfo_exists():
            return False
        w = max(2, int(width))
        h = max(2, int(height))
        r = max(0, min(int(radius), min(w, h) // 2))
        if r <= 0:
            return False

        if sys.platform.startswith("win"):
            try:
                user32 = ctypes.windll.user32
                gdi32 = ctypes.windll.gdi32
                hwnd = int(tk_window.winfo_id())
                top_hwnd = user32.GetAncestor(hwnd, 2) or hwnd
                hrgn = gdi32.CreateRoundRectRgn(0, 0, w + 1, h + 1, r * 2, r * 2)
                if hrgn:
                    # SetWindowRgn takes ownership of hrgn on success; delete on failure only.
                    res = user32.SetWindowRgn(top_hwnd, hrgn, True)
                    if not res:
                        gdi32.DeleteObject(hrgn)
                    return bool(res)
            except Exception:
                return False
            return False

        xext = getattr(self, "_xext", None)
        if not self.available or xext is None or not hasattr(self._x11, "XCreateBitmapFromData"):
            return False

        xbm_bytes, bw, bh = ui.build_xbm_rounded_mask(w, h, r)
        inner_wid = tk_window.winfo_id()
        try:
            frame_hex = tk_window.wm_frame()
        except tk.TclError:
            frame_hex = "0x0"

        def _shape(dpy):
            targets = self._resolve_wm_client(dpy, inner_wid, frame_hex)
            if not targets:
                return False
            for wid in targets:
                pix = self._x11.XCreateBitmapFromData(dpy, wid, xbm_bytes, bw, bh)
                if pix:
                    try:
                        xext.XShapeCombineMask(dpy, wid, self._SHAPE_BOUNDING, 0, 0, pix, self._SHAPE_SET)
                        xext.XShapeCombineMask(dpy, wid, self._SHAPE_INPUT, 0, 0, pix, self._SHAPE_SET)
                    finally:
                        self._x11.XFreePixmap(dpy, pix)
            self._x11.XSync(dpy, 0)
            return True

        return bool(self._with_display(_shape))

    def move_resize_wm_window(self, tk_window, x, y, width, height):
        """Enforces exact X11 window position and size if a WM overrides Tk pre-map hints."""
        if not self.available or not tk_window or not tk_window.winfo_exists():
            return
        if not hasattr(self._x11, "XMoveResizeWindow"):
            return
        inner_wid = tk_window.winfo_id()
        try:
            frame_hex = tk_window.wm_frame()
        except tk.TclError:
            frame_hex = "0x0"

        def _mr(dpy):
            targets = self._resolve_wm_client(dpy, inner_wid, frame_hex)
            if targets:
                self._x11.XMoveResizeWindow(dpy, targets[0], int(x), int(y), max(2, int(width)), max(2, int(height)))
                self._x11.XSync(dpy, 0)

        self._with_display(_mr)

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
        "/usr/share/backgrounds/giri-os",
        "/usr/share/backgrounds",
        os.path.join(ROOT_DIR, "branding", "wallpapers"),
        WALLPAPER_DIR,
        "/usr/share/wallpapers",
    ]
    for c_dir in candidate_dirs:
        candidate_file = os.path.join(c_dir, basename)
        if os.path.isfile(candidate_file):
            return candidate_file

    for fallback_name in ["wallpaper_001.png"]:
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
    import giri_prefs
except Exception:
    giri_prefs = None

try:
    from x11_windows import X11WindowTracker
except Exception:
    X11WindowTracker = None

import giri_ui_tokens as ui

try:
    import importlib.util

    cc_path = os.path.join(_SHELL_DIR, "..", "control-center", "control_center.py")
    spec = importlib.util.spec_from_file_location("control_center", cc_path)
    cc_mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cc_mod)
    GiriControlCenter = cc_mod.GiriControlCenter
except Exception:
    GiriControlCenter = None


def classify_dock_app_state(matching_windows):
    """Classifies an application's Dock lifecycle strictly from real EWMH window dicts.

    Returns one of: 'closed', 'running', 'active', 'minimized'.
    Minimized windows (_NET_WM_STATE_HIDDEN) are never reported as active or closed.
    """
    if not matching_windows:
        return "closed"
    has_non_minimized = False
    for win in matching_windows:
        is_min = bool(win.get("minimized", False))
        if not is_min:
            has_non_minimized = True
            if win.get("active", False):
                return "active"
    return "running" if has_non_minimized else "minimized"


class OverlayCoordinator:
    """
    Centralized state machine coordinating Giri Space overlays and the Floating Dock.
    Valid states: "idle", "launcher", "quick_settings", "session".
    Ensures mutually exclusive overlay transitions, generation-guarded animation timers,
    and deterministic observer notifications across Dock, Topbar, Launcher, Quick Settings,
    and Session Control.
    """

    VALID_STATES = ("idle", "launcher", "quick_settings", "session")

    def __init__(self):
        self._state = "idle"
        self._generation = 0
        self._listeners = []
        self._timers = {}  # key -> [(widget, after_id), ...]

    @property
    def state(self):
        return self._state

    @property
    def generation(self):
        return self._generation

    def subscribe(self, callback):
        if callback not in self._listeners:
            self._listeners.append(callback)

    def unsubscribe(self, callback):
        if callback in self._listeners:
            self._listeners.remove(callback)

    def transition(self, target_state):
        if target_state not in self.VALID_STATES:
            raise ValueError(f"Unknown overlay state: {target_state}")
        prev = self._state
        if target_state == prev:
            return prev, self._state, False
        self._state = target_state
        self._generation += 1
        gen = self._generation
        for cb in list(self._listeners):
            cb(prev, target_state, gen)
        return prev, target_state, True

    def track_timer(self, key, widget, after_id):
        if after_id is None:
            return
        self._timers.setdefault(key, []).append((widget, after_id))

    def cancel_timers(self, key=None):
        keys = list(self._timers.keys()) if key is None else [key]
        for k in keys:
            entries = self._timers.pop(k, [])
            for widget, after_id in entries:
                try:
                    if widget and widget.winfo_exists():
                        widget.after_cancel(after_id)
                except Exception:
                    pass

    def pending_timer_count(self, key=None):
        if key is not None:
            return len(self._timers.get(key, []))
        return sum(len(v) for v in self._timers.values())


class GiriSpaceDesktop(tk.Tk):
    TOPBAR_HEIGHT = ui.METRICS["topbar_h"]
    DOCK_WIDTH = ui.METRICS["dock_w"]
    DOCK_HEIGHT = ui.METRICS["dock_h"]
    DOCK_BOTTOM_MARGIN = ui.METRICS["dock_bottom_margin"]
    LAUNCHER_WIDTH = ui.METRICS["launcher_w"]
    LAUNCHER_HEIGHT = ui.METRICS["launcher_h"]
    QS_WIDTH = ui.METRICS["qs_w"]
    QS_HEIGHT = ui.METRICS["qs_h"]

    def __init__(self, profile="classic", non_interactive=False):
        super().__init__()
        self.profile = profile.lower()
        self.non_interactive = non_interactive
        self._shutting_down = False
        self._clock_after_id = None
        self._telemetry_after_id = None
        self._window_after_id = None
        self._lock_proc = None
        self._lock_poll_after_id = None
        self._power_action_in_progress = False
        self._pending_sync_ids = set()
        self._x11 = _X11EwmhHelper()
        self._win_tracker = X11WindowTracker() if X11WindowTracker else None
        self._last_canvas_size = (0, 0)
        self._desktop_wm_wid = 0

        # Withdraw root before WM maps it so Openbox reads _NET_WM_WINDOW_TYPE_DESKTOP at MapRequest.
        self.withdraw()
        self.title("Giri Horizon — Desktop Environment")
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
        self.prefs = giri_prefs.PersonalizationManager() if giri_prefs else None
        self._runtime_theme = ui.resolve_runtime_theme(self.prefs.appearance if self.prefs else None)
        self._dock_drop_highlight = False
        self._dock_drag_entry = None
        self._dynamic_unpinned_apps = {}  # app_id -> entry dict for running unpinned X11 windows
        self.overlays = OverlayCoordinator()
        self.overlays.subscribe(self._on_overlay_state_change)
        self._dock_overlay_state = "idle"
        self._active_session_dialog = None
        self.running_windows = []
        self.active_wid = 0
        self.running_apps = set()
        self.selected_category = "All"
        self.filtered_apps = []
        self.launcher_selected_index = 0
        self.launcher_row_buttons = []
        self.dnd_active = False

        # Palette definition (sourced from shared giri_ui_tokens matching GiriGlassKit)
        self.colors = {
            "bg_dark": ui.PALETTE["midnight_canvas"],
            "topbar_bg": ui.PALETTE["topbar_bg"],
            "dock_bg": ui.PALETTE["dock_bg"],
            "dock_border": ui.PALETTE["dock_border"],
            "pane_tl": ui.PALETTE["accent_cyan"],
            "pane_tr": ui.PALETTE["accent_blue"],
            "text_light": ui.PALETTE["text_primary"],
            "text_muted": ui.PALETTE["text_secondary"],
            "surface": ui.PALETTE["card_bg"],
            "surface_active": ui.PALETTE["pill_active"],
            "accent_cyan": ui.PALETTE["accent_cyan"],
            "accent_blue": ui.PALETTE["accent_blue"],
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

    @property
    def launcher_open(self):
        return self.overlays.state == "launcher"

    @property
    def quick_settings_open(self):
        return self.overlays.state == "quick_settings"

    @property
    def session_open(self):
        return self.overlays.state == "session"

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
        """Centers the floating Launcher horizontally directly above the Floating Dock."""
        sw, sh = self._query_screen_size()
        _, _, _, dock_y = self._dock_geometry()
        lw = min(self.LAUNCHER_WIDTH, max(320, sw - 24))
        top_min = self.TOPBAR_HEIGHT + 12
        avail_h = max(240, dock_y - top_min - 14)
        lh = min(self.LAUNCHER_HEIGHT, avail_h)
        lx = max(8, (sw - lw) // 2)
        ly = max(top_min, dock_y - lh - 14)
        return lw, lh, lx, ly

    def _qs_geometry(self):
        sw, sh = self._query_screen_size()
        qw = min(self.QS_WIDTH, max(260, sw - 16))
        qh = min(self.QS_HEIGHT, max(220, sh - self.TOPBAR_HEIGHT - 24))
        qx = max(8, sw - qw - 20)
        return qw, qh, qx, self.TOPBAR_HEIGHT + 4

    def _glass_status_label(self):
        st = self._x11.get_compositor_state()
        if not st["x11_available"]:
            return "Local Tk Render (No X11 Compositor)"
        mode = st["glass_mode"]
        if mode == "glx-blur":
            return "GLX Blur Active (Picom • 24-bit Tk)"
        if mode == "xrender-fallback":
            return "XRender Fallback (No Blur)"
        if mode == "compositor-unknown":
            return "Compositor Active (Backend Unknown)"
        return "Solid Fallback (No Compositor)"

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
        comp_state = self._x11.get_compositor_state()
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
                top_strut_h=(self.TOPBAR_HEIGHT if role == "topbar" else (self.DOCK_HEIGHT + self.DOCK_BOTTOM_MARGIN if role == "dock" else 0)),
                screen_w=sw,
            )
            self._x11.apply_glass_properties(win, role, compositor_state=comp_state)
            win.deiconify()
            win.update_idletasks()
            if role == "dock":
                self._x11.apply_rounded_shape(win, w, h, min(ui.RADII["capsule"], h // 2))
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
            self.overlays.track_timer(f"sync:{role or id(win)}", win, aid2)

        sync_key = f"sync:{role or id(win)}"
        self.overlays.cancel_timers(sync_key)
        aid1 = win.after(60, _nudge)
        self._pending_sync_ids.add((win, aid1))
        self.overlays.track_timer(sync_key, win, aid1)

    def _load_wallpaper_config(self):
        default_wp = resolve_wallpaper_path("wallpaper_001.png")
        if not default_wp:
            default_wp = os.path.join(WALLPAPER_DIR, "wallpaper_001.png")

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
                "current_name": "Wallpaper 001",
                "theme": "dark",
                "auto_switch_theme": False,
                "user_manually_selected": False,
                "mode": "Fill",
                "is_solid_color": False,
                "solid_color": "#050811",
                "per_space": {
                    "1": default_wp,
                    "2": resolve_wallpaper_path("wallpaper_002.png") or default_wp,
                    "3": resolve_wallpaper_path("wallpaper_003.png") or default_wp,
                    "4": resolve_wallpaper_path("wallpaper_004.png") or default_wp,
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
            if hasattr(self, "_dock_canvas") and self._dock_canvas.winfo_exists():
                self._redraw_dock_surface(dw, dh)
            if not self.non_interactive:
                self._x11.apply_rounded_shape(self.dock_win, dw, dh, min(ui.RADII["capsule"], dh // 2))

        if self.launcher_open and hasattr(self, "launcher_win") and self.launcher_win.winfo_exists():
            lw, lh, lx, ly = self._launcher_geometry()
            self.launcher_win.geometry(f"{lw}x{lh}+{lx}+{ly}")
            if hasattr(self, "_redraw_launcher_surface"):
                self._redraw_launcher_surface(lw, lh)
            if not self.non_interactive:
                self._x11.move_resize_wm_window(self.launcher_win, lx, ly, lw, lh)
                self._x11.apply_rounded_shape(self.launcher_win, lw, lh, ui.RADII["launcher"])

        if self.quick_settings_open and hasattr(self, "qs_win") and self.qs_win.winfo_exists():
            qw, qh, qx, qy = self._qs_geometry()
            self.qs_win.geometry(f"{qw}x{qh}+{qx}+{qy}")
            if hasattr(self, "_redraw_qs_surface"):
                self._redraw_qs_surface(qw, qh)
            if not self.non_interactive:
                self._x11.move_resize_wm_window(self.qs_win, qx, qy, qw, qh)
                self._x11.apply_rounded_shape(self.qs_win, qw, qh, ui.RADII["panel"])

        if self.session_open and self._active_session_dialog and self._active_session_dialog.winfo_exists():
            dw, dh = 368, 362
            sx = max(0, (sw - dw) // 2)
            sy = max(0, (sh - dh) // 2)
            self._active_session_dialog.geometry(f"{dw}x{dh}+{sx}+{sy}")
            if not self.non_interactive:
                self._x11.move_resize_wm_window(self._active_session_dialog, sx, sy, dw, dh)
                self._x11.apply_rounded_shape(self._active_session_dialog, dw, dh, ui.RADII["panel"])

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
        """Deterministically returns all coordinated overlays to idle and restores Dock state."""
        cur = self.overlays.state
        if cur == "idle":
            return
        self._withdraw_overlay(getattr(self, "launcher_win", None), role="launcher")
        self._withdraw_overlay(getattr(self, "qs_win", None), role="quick_settings")
        self._destroy_session_dialog_widget()
        self.overlays.transition("idle")

    def draw_wallpaper(self):
        w = self.winfo_width()
        h = self.winfo_height()
        if w <= 1 or h <= 1:
            w, h = self._query_screen_size()
        self.canvas.delete("all")

        if self.wallpaper_config.get("is_solid_color", False):
            sc = self.wallpaper_config.get("solid_color", "#050811")
            self.canvas.create_rectangle(0, 0, w, h, fill=sc, outline="")
            return

        space_key = str(self.active_space)
        wp_file = self.wallpaper_config.get("per_space", {}).get(space_key)
        wp_file = resolve_wallpaper_path(wp_file)
        if not wp_file:
            wp_file = resolve_wallpaper_path(self.wallpaper_config.get("current_wallpaper", ""))
        if not wp_file:
            wp_file = resolve_wallpaper_path("wallpaper_001.png")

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
                return
            except Exception as e:
                print(f"Warning: Could not render wallpaper: {e}")

        self.canvas.create_rectangle(0, 0, w, h, fill="#060a14", outline="")

    def _load_shell_icon(self, filename, size=24):
        """Loads a crisp bundled RGBA PNG shell icon from desktop/giri-space/shell/icons."""
        if not hasattr(self, "_icon_cache"):
            self._icon_cache = {}
        key = (filename, size)
        if key in self._icon_cache:
            return self._icon_cache[key]
        candidates = [
            os.path.join(_SHELL_DIR, "icons", filename),
            os.path.join("/usr/share/giri-space/shell/icons", filename),
        ]
        if filename == "giri-mark.png":
            candidates.extend([
                os.path.join(ROOT_DIR, "branding", "logo", "giri-os-icon.png"),
                os.path.join(ROOT_DIR, "branding", "logo", "icons", "giri-os-icon-48.png"),
            ])
        for path in candidates:
            if os.path.isfile(path):
                try:
                    im = Image.open(path).convert("RGBA")
                    if im.size != (size, size):
                        im = im.resize((size, size), Image.Resampling.LANCZOS)
                    photo = ImageTk.PhotoImage(im)
                    self._icon_cache[key] = photo
                    return photo
                except Exception:
                    continue
        self._icon_cache[key] = None
        return None

    def _load_dimmed_shell_icon(self, filename, size=24, opacity=0.45):
        """Loads and caches a dimmed RGBA PNG shell icon for minimized Dock applications."""
        if not hasattr(self, "_dimmed_icon_cache"):
            self._dimmed_icon_cache = {}
        key = (filename, size, round(float(opacity), 2))
        if key in self._dimmed_icon_cache:
            return self._dimmed_icon_cache[key]
        candidates = [
            os.path.join(_SHELL_DIR, "icons", filename),
            os.path.join("/usr/share/giri-space/shell/icons", filename),
        ]
        if filename == "giri-mark.png":
            candidates.extend([
                os.path.join(ROOT_DIR, "branding", "logo", "giri-os-icon.png"),
                os.path.join(ROOT_DIR, "branding", "logo", "icons", "giri-os-icon-48.png"),
            ])
        for path in candidates:
            if os.path.isfile(path):
                try:
                    im = Image.open(path).convert("RGBA")
                    if im.size != (size, size):
                        im = im.resize((size, size), Image.Resampling.LANCZOS)
                    r, g, b, a = im.split()
                    a = a.point(lambda px: int(px * opacity))
                    dimmed = Image.merge("RGBA", (r, g, b, a))
                    photo = ImageTk.PhotoImage(dimmed)
                    self._dimmed_icon_cache[key] = photo
                    return photo
                except Exception:
                    continue
        self._dimmed_icon_cache[key] = None
        return None

    def _reduced_motion_enabled(self):
        if os.environ.get("GIRI_REDUCED_MOTION", "").strip() in ("1", "true", "yes"):
            return True
        if self.prefs is not None:
            return bool(self.prefs.appearance.get("reduced_motion", False))
        cfg_path = os.path.expanduser("~/.config/giri/desktop-prefs.json")
        if os.path.isfile(cfg_path):
            try:
                with open(cfg_path, "r", encoding="utf-8") as f:
                    return bool(json.load(f).get("reduced_motion", False))
            except Exception:
                pass
        return False

    def apply_personalization_live(self):
        """Re-applies validated appearance & desktop preferences live without restarting shell."""
        if self.prefs is None:
            return
        self._runtime_theme = ui.resolve_runtime_theme(self.prefs.appearance)
        ds = self.prefs.desktop.get("dock_size", "standard")
        self.DOCK_HEIGHT = {"compact": 56, "standard": 64, "large": 72}.get(ds, 64)
        self._rebuild_dock_slots()
        self.sync_layout_to_screen()
        self.update_dock_indicators()

    def _bind_hover(self, widget, normal_bg, hover_bg, sibling=None):
        """Adds restrained hover feedback while respecting Reduced Motion."""
        if self._reduced_motion_enabled():
            return

        def _enter(_e):
            if widget.winfo_exists() and str(widget.cget("state")) != "disabled":
                widget.config(bg=hover_bg)
                if sibling and sibling.winfo_exists():
                    sibling.config(bg=hover_bg)

        def _leave(_e):
            if widget.winfo_exists() and str(widget.cget("state")) != "disabled":
                widget.config(bg=normal_bg)
                if sibling and sibling.winfo_exists():
                    sibling.config(bg=normal_bg)

        widget.bind("<Enter>", _enter, add="+")
        widget.bind("<Leave>", _leave, add="+")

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
        """Minimal, balanced Giri OS Topbar (workspace pills & mode badge intentionally removed)."""
        sw, _ = self._query_screen_size()
        compact = sw <= 1040
        rm = self._reduced_motion_enabled()
        self.topbar_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.topbar_win,
            title="Giri Top Bar",
            role="topbar",
            tk_type="dock",
            geom=self._topbar_geometry(),
            screen_w=sw,
        )

        # Unified edge-to-edge Topbar container with subtle 1px bottom hairline divider
        tb_bg = ui.PALETTE["topbar_bg"]
        tk.Frame(self.topbar_win, bg=ui.PALETTE["topbar_border"], height=1, bd=0, highlightthickness=0).pack(
            side="bottom", fill="x"
        )
        self.topbar = tk.Frame(self.topbar_win, bg=tb_bg, height=self.TOPBAR_HEIGHT - 1, bd=0, highlightthickness=0)
        self.topbar.pack(side="top", fill="both", expand=True)

        # Left cluster: compact Giri OS launcher pill
        left_cluster = tk.Frame(self.topbar, bg=tb_bg, bd=0, highlightthickness=0)
        left_cluster.pack(side="left", padx=(12, 8), fill="y")

        self.logo_topbar_img = self._load_shell_icon("giri-mark.png", ui.ICON_SIZES["topbar_logo"])
        self.power_topbar_img = self._load_shell_icon("power.png", ui.ICON_SIZES["topbar_action"])

        self.btn_logo = ui.PillButton(
            left_cluster,
            text="Giri",
            image=self.logo_topbar_img,
            command=self.toggle_launcher,
            width=74,
            height=28,
            radius=9,
            bg_parent=tb_bg,
            fill=ui.PALETTE["pill_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            fg=ui.PALETTE["text_primary"],
            border=ui.PALETTE["card_border"],
            active_border=ui.PALETTE["accent_cyan"],
            specular=ui.PALETTE["panel_specular"],
            font_spec=ui.font(9, "bold"),
            padx=10,
            reduced_motion=rm,
        )
        self.btn_logo.pack(side="left")

        # Center: Clean readable live clock/date (truly centered when width allows)
        self.lbl_clock = tk.Label(
            self.topbar,
            text="Loading time...",
            font=ui.font(9, "bold"),
            fg=ui.PALETTE["text_primary"],
            bg=tb_bg,
        )
        if sw < 880:
            self.lbl_clock.pack(side="left", expand=True)
        else:
            self.lbl_clock.place(relx=0.5, rely=0.5, anchor="center")

        # Right cluster: grouped telemetry capsule + volume, alerts, controls & power pills
        self.right_frame = tk.Frame(self.topbar, bg=tb_bg, bd=0, highlightthickness=0)
        self.right_frame.pack(side="right", padx=(8, 12), fill="y")

        # Grouped CPU | RAM capsule (Network moved to its own crisp icon pill below)
        tel_w = 154 if compact else 168
        self._tel_bg_ref = ui.render_rounded_rect(
            tel_w, 26, 8, fill_hex=ui.PALETTE["input_bg"], border_hex=ui.PALETTE["divider"], border_width=1, bg_hex=tb_bg
        )
        tel_box = tk.Canvas(self.right_frame, width=tel_w, height=26, bg=tb_bg, bd=0, highlightthickness=0)
        tel_box.pack(side="left", padx=(0, 8))
        tel_box.create_image(0, 0, image=self._tel_bg_ref, anchor="nw")
        tel_inner = tk.Frame(tel_box, bg=ui.PALETTE["input_bg"], bd=0, highlightthickness=0)
        tel_box.create_window(tel_w // 2, 13, window=tel_inner, anchor="center")

        self.lbl_cpu = tk.Label(
            tel_inner, text="CPU N/A", font=ui.font(8), fg=ui.PALETTE["text_secondary"], bg=ui.PALETTE["input_bg"]
        )
        self.lbl_cpu.pack(side="left", padx=(4, 6))
        tk.Frame(tel_inner, bg=ui.PALETTE["divider"], width=1, height=12).pack(side="left")
        self.lbl_ram = tk.Label(
            tel_inner, text="RAM N/A", font=ui.font(8), fg=ui.PALETTE["text_secondary"], bg=ui.PALETTE["input_bg"]
        )
        self.lbl_ram.pack(side="left", padx=(6, 4))

        self.lbl_battery = tk.Label(
            self.right_frame, text="", font=ui.font(8), fg=ui.PALETTE["text_secondary"], bg=tb_bg
        )

        # Shared 16px Lucide-style dynamic status icons (zero fabricated states or fake 5G)
        self._net_icon_img = ui.render_network_icon(16, state="unavailable")
        self._audio_icon_img = ui.render_volume_icon(16, state="unavailable")
        self._notif_icon_img = ui.render_bell_icon(16, color_hex=ui.PALETTE["text_muted"], unread_count=0, paused=False)
        self._net_indicator_state = {"state": "unavailable", "generation": None, "name": "Unavailable"}
        self._audio_indicator_state = {"state": "unavailable", "volume": None, "muted": None}
        self._notif_indicator_state = {"available": False, "unread": 0, "paused": False}

        self.btn_net = ui.PillButton(
            self.right_frame,
            image=self._net_icon_img,
            text="",
            command=self.toggle_quick_settings,
            width=30,
            height=26,
            radius=8,
            bg_parent=tb_bg,
            fill=ui.PALETTE["topbar_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            fg=ui.PALETTE["text_secondary"],
            font_spec=ui.font(7, "bold"),
            padx=6,
            reduced_motion=rm,
        )
        self.btn_net.pack(side="left", padx=2)
        self._tip_net = ui.Tooltip(self.btn_net, "Network: Checking...", reduced_motion=rm)

        self.btn_audio = ui.PillButton(
            self.right_frame,
            image=self._audio_icon_img,
            text="",
            command=self._topbar_audio_click,
            width=30,
            height=26,
            radius=8,
            bg_parent=tb_bg,
            fill=ui.PALETTE["topbar_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            fg=ui.PALETTE["text_muted"],
            font_spec=ui.font(8),
            padx=6,
            reduced_motion=rm,
        )
        self.btn_audio.pack(side="left", padx=2)
        self._tip_audio = ui.Tooltip(self.btn_audio, "Audio: Checking...", reduced_motion=rm)

        self.btn_dnd = ui.PillButton(
            self.right_frame,
            image=self._notif_icon_img,
            text="",
            command=self._open_notifications_menu,
            width=30,
            height=26,
            radius=8,
            bg_parent=tb_bg,
            fill=ui.PALETTE["topbar_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            active_border=ui.PALETTE["accent_cyan"],
            fg=ui.PALETTE["text_secondary"],
            active_fg=ui.PALETTE["accent_cyan"],
            font_spec=ui.font(7, "bold"),
            padx=6,
            reduced_motion=rm,
        )
        self.btn_dnd.pack(side="left", padx=2)
        self._tip_notif = ui.Tooltip(self.btn_dnd, "Notifications: Checking...", reduced_motion=rm)

        self.btn_qs = ui.PillButton(
            self.right_frame,
            text="Controls",
            command=self.toggle_quick_settings,
            width=62 if compact else 68,
            height=26,
            radius=8,
            bg_parent=tb_bg,
            fill=ui.PALETTE["pill_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            fg=ui.PALETTE["accent_cyan"],
            active_fg=ui.PALETTE["accent_cyan"],
            border=ui.PALETTE["card_border"],
            active_border=ui.PALETTE["accent_cyan"],
            font_spec=ui.font(8, "bold"),
            reduced_motion=rm,
        )
        self.btn_qs.pack(side="left", padx=(4, 4))
        self._tip_qs = ui.Tooltip(self.btn_qs, "Quick Settings", reduced_motion=rm)

        self.btn_power = ui.PillButton(
            self.right_frame,
            image=self.power_topbar_img,
            text="" if self.power_topbar_img else "PWR",
            command=self.show_session_dialog,
            width=30,
            height=26,
            radius=8,
            bg_parent=tb_bg,
            fill=ui.PALETTE["danger_bg"],
            hover_fill=ui.PALETTE["danger_hover"],
            active_fill=ui.PALETTE["danger_hover"],
            active_border=ui.PALETTE["danger"],
            fg=ui.PALETTE["danger"],
            active_fg=ui.PALETTE["danger"],
            font_spec=ui.font(7, "bold"),
            reduced_motion=rm,
        )
        self.btn_power.pack(side="left", padx=(2, 0))
        self._tip_power = ui.Tooltip(self.btn_power, "Session Control", reduced_motion=rm)

    def _compute_dock_entries(self):
        """Builds ordered Dock items: Launcher trigger + pinned apps + running unpinned apps."""
        items = [
            {
                "app_id": "__giri_launch__",
                "name": "Giri Launch",
                "icon_file": "giri-mark.png",
                "pinned": True,
                "is_overlay": True,
                "available": True,
                "action": self.toggle_launcher,
                "matchers": None,
                "candidates": [],
                "argv": [],
            }
        ]
        pins = self.prefs.get_pins() if self.prefs is not None else [
            {"app_id": "giri-files", "name": "Giri Files", "icon_file": "files.png", "candidates": ["thunar", "pcmanfm", "nautilus"], "matchers": ["thunar", "pcmanfm", "nautilus", "files"], "argv": []},
            {"app_id": "giri-terminal", "name": "Terminal", "icon_file": "terminal.png", "candidates": ["kitty", "xterm", "xfce4-terminal"], "matchers": ["kitty", "xterm", "xfce4-terminal", "gnome-terminal", "terminal"], "argv": []},
            {"app_id": "giri-editor", "name": "Text Editor", "icon_file": "editor.png", "candidates": ["mousepad", "gedit", "featherpad"], "matchers": ["mousepad", "gedit", "featherpad"], "argv": []},
            {"app_id": "giri-images", "name": "Images", "icon_file": "images.png", "candidates": ["viewnior", "eog", "feh"], "matchers": ["viewnior", "eog"], "argv": []},
            {"app_id": "giri-monitor", "name": "Monitor", "icon_file": "monitor.png", "candidates": ["xfce4-taskmanager", "gnome-system-monitor"], "matchers": ["htop", "xfce4-taskmanager", "gnome-system-monitor"], "argv": []},
            {"app_id": "giri-control", "name": "Giri Control", "icon_file": "settings.png", "candidates": ["giri-control"], "matchers": ["giri control", "control center"], "argv": []},
        ]
        for p in pins:
            nm = p.get("name", p["app_id"])
            cands = list(p.get("candidates", []))
            argv = list(p.get("argv", []))
            avail = True
            if p["app_id"] != "giri-control":
                if argv:
                    avail = bool(shutil.which(argv[0]) or os.path.isfile(argv[0]))
                elif cands:
                    avail = any(bool(shutil.which(c)) for c in cands)
            items.append({
                "app_id": p["app_id"],
                "name": nm,
                "icon_file": p.get("icon_file", ""),
                "category": p.get("category", "Other"),
                "desktop_file": p.get("desktop_file", ""),
                "pinned": True,
                "is_overlay": False,
                "available": avail,
                "action": self.open_control_center if p["app_id"] == "giri-control" else (lambda n=nm, cs=cands, av=argv, aid=p["app_id"]: self.dock_activate_or_launch(n, cs, argv=av, app_id=aid)),
                "matchers": list(p.get("matchers") or [nm.lower()]),
                "candidates": cands,
                "argv": argv,
            })

        # Append active unpinned running X11 apps (disappear cleanly when closed)
        for aid, uentry in self._dynamic_unpinned_apps.items():
            if any(it["app_id"] == aid for it in items):
                continue
            nm = uentry.get("name", aid)
            items.append({
                "app_id": aid,
                "name": nm,
                "icon_file": uentry.get("icon_file", ""),
                "category": uentry.get("category", "Other"),
                "desktop_file": uentry.get("desktop_file", ""),
                "pinned": False,
                "is_overlay": False,
                "available": True,
                "action": (lambda n=nm, m=uentry.get("matchers", [nm.lower()]): self.dock_activate_or_launch(n, [], matchers_override=m)),
                "matchers": list(uentry.get("matchers") or [nm.lower()]),
                "candidates": list(uentry.get("candidates", [])),
                "argv": list(uentry.get("argv", [])),
            })
        return items

    def _rebuild_dock_slots(self):
        if not hasattr(self, "dock_frame") or not self.dock_frame.winfo_exists():
            return
        for child in self.dock_frame.winfo_children():
            child.destroy()

        rm = self._reduced_motion_enabled()
        accent = self._runtime_theme.get("accent", ui.PALETTE["accent_cyan"]) if hasattr(self, "_runtime_theme") else ui.PALETTE["accent_cyan"]
        icon_sz = int(self.prefs.desktop.get("dock_icon_size", ui.ICON_SIZES["dock"])) if self.prefs is not None else ui.ICON_SIZES["dock"]
        icon_hov_sz = min(38, icon_sz + 4)

        entries = self._compute_dock_entries()
        self.dock_items = [(e["icon_file"], e["name"], e["action"], e["matchers"]) for e in entries]
        self.dock_entries_meta = {e["name"]: e for e in entries}
        self.dock_dots = {}
        self.dock_buttons = {}
        self.dock_frames = {}
        self.dock_matchers = {}
        self._dock_icons = []
        self._dock_hover_icons = []
        self._dock_dim_icons = []

        # Keep dock pill wide enough for dynamic pins without overflowing screen
        base_w = max(ui.METRICS["dock_w"], 120 + max(0, len(entries) - 1) * 62)
        self.DOCK_WIDTH = min(base_w, max(400, self._query_screen_size()[0] - 48))

        for idx, ent in enumerate(entries):
            if idx == 1:
                tk.Frame(self.dock_frame, bg=ui.PALETTE["divider"], width=1, height=28, bd=0, highlightthickness=0).pack(
                    side="left", padx=8, pady=12
                )
            icon_file = ent["icon_file"]
            name = ent["name"]
            action = ent["action"]
            matchers = ent["matchers"]

            slot = tk.Canvas(
                self.dock_frame, width=54, height=50, bg=ui.PALETTE["dock_bg"], bd=0, highlightthickness=0, cursor="hand2"
            )
            slot.pack(side="left", padx=4, pady=4)

            if icon_file:
                img = self._load_shell_icon(icon_file, icon_sz)
                img_hov = self._load_shell_icon(icon_file, icon_hov_sz)
                img_dim = self._load_dimmed_shell_icon(icon_file, icon_sz, opacity=0.45)
            else:
                img = ui.render_app_monogram_icon(name, ent.get("category", "Other"), size=icon_sz)
                img_hov = ui.render_app_monogram_icon(name, ent.get("category", "Other"), size=icon_hov_sz)
                img_dim = img
            self._dock_icons.append(img)
            self._dock_hover_icons.append(img_hov)
            self._dock_dim_icons.append(img_dim)

            def _make_redraw(c, nm, im_n, im_h, im_d, is_avail, is_pinned):
                c._hovered = False
                c._app_state = "closed"      # strictly real EWMH: closed | running | active | minimized
                c._window_count = 0          # real count of matching X11 windows
                c._overlay_active = False    # strictly desktop overlay state (Launcher trigger only)
                c._available = is_avail
                c._pinned = is_pinned
                c._pill_ref = None

                def _draw():
                    c.delete("all")
                    is_min = c._app_state == "minimized"
                    is_active = c._app_state == "active"
                    is_running = c._app_state == "running"
                    multi = c._window_count >= 2

                    if c._overlay_active:
                        c._pill_ref = ui.render_rounded_rect(
                            46, 40, 11, fill_hex=ui.PALETTE["pill_active"], border_hex=accent, border_width=1, bg_hex=ui.PALETTE["dock_bg"]
                        )
                        c.create_image(27, 21, image=c._pill_ref, anchor="center")
                    elif is_active:
                        c._pill_ref = ui.render_rounded_rect(
                            46, 40, 11, fill_hex=ui.PALETTE["card_active"], border_hex=ui.PALETTE["card_border"], border_width=1, bg_hex=ui.PALETTE["dock_bg"]
                        )
                        c.create_image(27, 21, image=c._pill_ref, anchor="center")
                    elif c._hovered:
                        c._pill_ref = ui.render_rounded_rect(
                            46, 40, 11, fill_hex=ui.PALETTE["pill_hover"], bg_hex=ui.PALETTE["dock_bg"]
                        )
                        c.create_image(27, 21, image=c._pill_ref, anchor="center")

                    if (is_min or not c._available) and not c._hovered:
                        cur_img = im_d or im_n
                    elif c._hovered and not rm and im_h:
                        cur_img = im_h
                    else:
                        cur_img = im_n

                    if cur_img:
                        cy = 19 if (c._hovered and not rm) else 21
                        c.create_image(27, cy, image=cur_img, anchor="center")
                    else:
                        txt_fg = ui.PALETTE["text_muted"] if ((is_min or not c._available) and not c._hovered) else ui.PALETTE["text_primary"]
                        c.create_text(27, 21, text=nm[:2].upper(), font=ui.font(9, "bold"), fill=txt_fg)

                    # Honest unavailable marker for pinned apps whose binary isn't installed
                    if not c._available and c._app_state == "closed":
                        c.create_oval(37, 6, 43, 12, fill=ui.PALETTE["text_muted"], outline=ui.PALETTE["dock_bg"], width=1)

                    if is_active:
                        if multi:
                            c.create_line(17, 46, 31, 46, fill=accent, width=3, capstyle="round")
                            c.create_oval(35, 44.5, 38, 47.5, fill=accent, outline="")
                        else:
                            c.create_line(19, 46, 35, 46, fill=accent, width=3, capstyle="round")
                    elif is_running:
                        if multi:
                            c.create_line(22, 46, 28, 46, fill=ui.PALETTE["text_secondary"], width=3, capstyle="round")
                            c.create_oval(32, 44.5, 35, 47.5, fill=ui.PALETTE["text_secondary"], outline="")
                        else:
                            c.create_line(24, 46, 30, 46, fill=ui.PALETTE["text_secondary"], width=3, capstyle="round")
                    elif is_min:
                        if multi:
                            c.create_line(20, 46, 28, 46, fill=ui.PALETTE["warning"], width=2, capstyle="round")
                            c.create_oval(32, 44.5, 35, 47.5, fill=ui.PALETTE["warning"], outline="")
                        else:
                            c.create_line(22, 46, 32, 46, fill=ui.PALETTE["warning"], width=2, capstyle="round")

                c._redraw = _draw
                _draw()

            _make_redraw(slot, name, img, img_hov, img_dim, ent["available"], ent["pinned"])

            def _bind_slot(c, act, nm, mts, meta):
                def _enter(_e):
                    if not rm:
                        c._hovered = True
                        c._redraw()

                def _leave(_e):
                    if c._hovered:
                        c._hovered = False
                        c._redraw()

                c.bind("<Enter>", _enter)
                c.bind("<Leave>", _leave)
                c.bind("<ButtonRelease-1>", lambda _e: act())
                if mts:
                    c.bind("<Button-3>", lambda ev, n=nm, m=mts, mt=meta: self._show_dock_context_menu(ev, n, m, meta=mt))

            _bind_slot(slot, action, name, matchers, ent)

            self.dock_dots[name] = slot
            self.dock_buttons[name] = slot
            self.dock_frames[name] = slot
            if matchers:
                self.dock_matchers[name] = matchers

        # Keep live Dock window geometry, rounded capsule surface, and XShape mask synchronized
        # whenever dynamic running unpinned apps expand or shrink the Dock beyond 7 icons.
        if hasattr(self, "dock_win") and self.dock_win.winfo_exists() and hasattr(self, "_dock_canvas"):
            dw, dh, dx, dy = self._dock_geometry()
            self.dock_win.geometry(f"{dw}x{dh}+{dx}+{dy}")
            self._redraw_dock_surface(dw, dh)
            self.dock_frame.lift()
            self.dock_win.update_idletasks()
            if not self.non_interactive:
                self._x11.apply_rounded_shape(self.dock_win, dw, dh, min(ui.RADII["capsule"], dh // 2))

    def setup_dock(self):
        sw, _ = self._query_screen_size()
        dw, dh, _, _ = self._dock_geometry()
        self.dock_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.dock_win,
            title="Giri Floating Dock",
            role="dock",
            tk_type="dock",
            geom=self._dock_geometry(),
            screen_w=sw,
        )
        self.dock_win.configure(bg=ui.PALETTE["dock_bg"])
        self._dock_canvas = tk.Canvas(
            self.dock_win, width=dw, height=dh, bg=ui.PALETTE["dock_bg"], bd=0, highlightthickness=0
        )
        self._dock_canvas.pack(fill="both", expand=True)
        self.dock_frame = tk.Frame(self._dock_canvas, bg=ui.PALETTE["dock_bg"], bd=0, highlightthickness=0)
        self._dock_bg_item = None
        self._dock_win_item = None
        self._rebuild_dock_slots()
        dw, dh, dx, dy = self._dock_geometry()
        self.dock_win.geometry(f"{dw}x{dh}+{dx}+{dy}")
        self._redraw_dock_surface(dw, dh)

    def pin_app_to_dock(self, app_entry):
        """Pins a real XDG application entry to the Dock persistently (deduped)."""
        if self.prefs is None or not isinstance(app_entry, dict):
            return False, "Pinning store unavailable."
        ok, msg = self.prefs.pin_app(app_entry, persist=True)
        if ok:
            aid = giri_prefs.normalize_app_id(app_entry.get("app_id") or app_entry.get("desktop_id") or app_entry.get("desktop_file") or app_entry.get("name"))
            self._dynamic_unpinned_apps.pop(aid, None)
            self._rebuild_dock_slots()
            dw, dh, dx, dy = self._dock_geometry()
            if hasattr(self, "dock_win") and self.dock_win.winfo_exists():
                self.dock_win.geometry(f"{dw}x{dh}+{dx}+{dy}")
                self._redraw_dock_surface(dw, dh)
                if not self.non_interactive:
                    self._x11.apply_rounded_shape(self.dock_win, dw, dh, min(ui.RADII["capsule"], dh // 2))
            self.update_dock_indicators()
        return ok, msg

    def unpin_app_from_dock(self, app_id_or_name):
        """Unpins a pinned application from the Dock; keeps it visible if currently running."""
        if self.prefs is None:
            return False, "Pinning store unavailable."
        meta = self.dock_entries_meta.get(app_id_or_name) if hasattr(self, "dock_entries_meta") else None
        still_running = False
        if meta and meta.get("matchers"):
            still_running = bool(self._find_matching_windows(meta["matchers"]))
        ok, msg = self.prefs.unpin_app(meta["app_id"] if meta else app_id_or_name, persist=True)
        if ok:
            if still_running and meta:
                self._dynamic_unpinned_apps[meta["app_id"]] = meta
            self._rebuild_dock_slots()
            dw, dh, dx, dy = self._dock_geometry()
            if hasattr(self, "dock_win") and self.dock_win.winfo_exists():
                self.dock_win.geometry(f"{dw}x{dh}+{dx}+{dy}")
                self._redraw_dock_surface(dw, dh)
                if not self.non_interactive:
                    self._x11.apply_rounded_shape(self.dock_win, dw, dh, min(ui.RADII["capsule"], dh // 2))
            self.update_dock_indicators()
        return ok, msg

    def restore_default_dock(self):
        if self.prefs is None:
            return
        self.prefs.restore_default_dock(persist=True)
        self._rebuild_dock_slots()
        dw, dh, dx, dy = self._dock_geometry()
        if hasattr(self, "dock_win") and self.dock_win.winfo_exists():
            self.dock_win.geometry(f"{dw}x{dh}+{dx}+{dy}")
            self._redraw_dock_surface(dw, dh)
            if not self.non_interactive:
                self._x11.apply_rounded_shape(self.dock_win, dw, dh, min(ui.RADII["capsule"], dh // 2))
        self.update_dock_indicators()

    def _redraw_dock_surface(self, dw, dh):
        if not hasattr(self, "_dock_canvas") or not self._dock_canvas.winfo_exists():
            return
        self._dock_canvas.configure(width=dw, height=dh)
        cap_r = min(ui.RADII["capsule"], dh // 2)
        ov_state = getattr(self, "_dock_overlay_state", "idle")
        if getattr(self, "_dock_drop_highlight", False):
            border_hex = ui.PALETTE["success"]
            spec_hex = ui.PALETTE["accent_soft_cyan"]
        elif ov_state == "launcher":
            border_hex = self._runtime_theme.get("accent", ui.PALETTE["accent_cyan"]) if hasattr(self, "_runtime_theme") else ui.PALETTE["accent_cyan"]
            spec_hex = ui.PALETTE["accent_soft_cyan"]
        elif ov_state == "quick_settings":
            border_hex = ui.PALETTE["accent_blue"]
            spec_hex = ui.PALETTE["panel_specular"]
        elif ov_state == "session":
            border_hex = ui.PALETTE["divider"]
            spec_hex = None
        else:
            border_hex = ui.PALETTE["dock_border"]
            spec_hex = ui.PALETTE["dock_specular"]
        self._dock_bg_ref = ui.render_rounded_rect(
            dw,
            dh,
            cap_r - 1,
            fill_hex=ui.PALETTE["dock_bg"],
            border_hex=border_hex,
            border_width=1,
            specular_hex=spec_hex,
            bg_hex=ui.PALETTE["dock_bg"],
            edge_pad=1,
        )
        if self._dock_bg_item is None:
            self._dock_bg_item = self._dock_canvas.create_image(0, 0, image=self._dock_bg_ref, anchor="nw")
        else:
            self._dock_canvas.itemconfigure(self._dock_bg_item, image=self._dock_bg_ref)
        if self._dock_win_item is None:
            self._dock_win_item = self._dock_canvas.create_window(dw // 2, dh // 2, window=self.dock_frame, anchor="center")
        else:
            self._dock_canvas.coords(self._dock_win_item, dw // 2, dh // 2)

    def _find_matching_windows(self, matchers):
        """Returns all matching tracked X11 window dicts in EWMH order."""
        keys = [m.lower() for m in (matchers or [])]
        if not keys:
            return []
        matches = []
        for win in self.running_windows:
            hay = " ".join([
                str(win.get("title", "")),
                str(win.get("wm_class", "")),
                str(win.get("wm_instance", "")),
            ]).lower()
            if any(k in hay for k in keys):
                matches.append(win)
        return matches

    def _find_matching_window(self, matchers):
        """Returns preferred matching X11 window dict (active non-min > running > minimized) or None."""
        matches = self._find_matching_windows(matchers)
        for m in matches:
            if not m.get("minimized", False) and m.get("active", False):
                return m
        for m in matches:
            if not m.get("minimized", False):
                return m
        return matches[0] if matches else None

    def dock_activate_or_launch(self, name, candidates, argv=None, app_id=None, matchers_override=None):
        """Implements explicit Dock click policy from real EWMH state:
        - closed: launch installed executable (or warn honestly if unavailable)
        - minimized (all windows hidden): restore & focus first window
        - running (inactive): focus first non-minimized window
        - active (single window): minimize window
        - active (multiple windows): cycle focus to next matching window
        """
        matchers = matchers_override or self.dock_matchers.get(name, [name.lower()])
        matches = self._find_matching_windows(matchers)
        if not matches or not self._win_tracker or not self._win_tracker.available:
            if argv and sys_status is not None:
                ok, msg = sys_status.launch_argv_safely(argv)
                if not ok:
                    messagebox.showwarning("Application Unavailable", f"{name} is unavailable:\n{msg}")
                return
            self.launch_app(name, candidates=candidates)
            return

        state = classify_dock_app_state(matches)
        if state == "minimized":
            self._win_tracker.activate_window(matches[0]["wid"])
            return
        if state == "running":
            target = next((m for m in matches if not m.get("minimized", False)), matches[0])
            self._win_tracker.activate_window(target["wid"])
            return
        # state == "active"
        active_idx = next(
            (i for i, m in enumerate(matches) if not m.get("minimized", False) and m.get("active", False)),
            0,
        )
        if len(matches) == 1:
            self._win_tracker.minimize_window(matches[active_idx]["wid"])
        else:
            next_win = matches[(active_idx + 1) % len(matches)]
            self._win_tracker.activate_window(next_win["wid"])

    def _show_dock_context_menu(self, event, name, matchers, meta=None):
        matches = self._find_matching_windows(matchers)
        menu = tk.Menu(self.dock_win, tearoff=0, bg="#0c1428", fg="#e2e8f0", activebackground="#1b2a47", activeforeground="#00d2ff")
        if matches and self._win_tracker and self._win_tracker.available:
            for win in matches:
                title = str(win.get("title", name))[:32]
                if win.get("minimized", False):
                    label = f"Restore {title} [Minimized]"
                elif win.get("active", False):
                    label = f"Focus {title} [Active]"
                else:
                    label = f"Switch to {title}"
                menu.add_command(
                    label=label,
                    command=lambda w=win["wid"]: self._win_tracker.activate_window(w),
                )
            menu.add_separator()
            primary = self._find_matching_window(matchers) or matches[0]
            p_title = str(primary.get("title", name))[:28]
            if not primary.get("minimized", False):
                menu.add_command(
                    label=f"Minimize {p_title}",
                    command=lambda w=primary["wid"]: self._win_tracker.minimize_window(w),
                )
            menu.add_command(
                label=f"Close {p_title}",
                command=lambda w=primary["wid"]: self._win_tracker.close_window(w),
            )
            menu.add_separator()

        if meta and not meta.get("is_overlay"):
            if meta.get("pinned"):
                menu.add_command(
                    label=f"Unpin {name} from Dock",
                    command=lambda n=name: self.unpin_app_from_dock(n),
                )
            else:
                menu.add_command(
                    label=f"Pin {name} to Dock",
                    command=lambda m=meta: self.pin_app_to_dock(m),
                )
        menu.add_command(label="Restore Default Dock", command=self.restore_default_dock)
        try:
            menu.tk_popup(event.x_root, event.y_root)
        finally:
            menu.grab_release()

    def _sync_unpinned_running_apps(self):
        """Adds running unpinned X11 windows to the Dock and removes them cleanly on close."""
        if not hasattr(self, "dock_entries_meta"):
            return
        pinned_matchers = [
            m for nm, m in self.dock_matchers.items()
            if self.dock_entries_meta.get(nm, {}).get("pinned", True)
        ]
        new_unpinned = {}
        for win in self.running_windows:
            hay = " ".join([
                str(win.get("title", "")),
                str(win.get("wm_class", "")),
                str(win.get("wm_instance", "")),
            ]).lower()
            matched_pinned = any(any(k in hay for k in mts) for mts in pinned_matchers)
            if matched_pinned:
                continue
            cls_tok = str(win.get("wm_class") or win.get("wm_instance") or win.get("title") or "").strip()
            if not cls_tok:
                continue
            aid = giri_prefs.normalize_app_id(cls_tok) if giri_prefs else cls_tok.lower()
            if not aid or aid in new_unpinned:
                continue
            new_unpinned[aid] = {
                "app_id": aid,
                "name": str(win.get("wm_class") or win.get("title") or aid)[:24],
                "icon_file": "",
                "category": "Other",
                "matchers": [cls_tok.lower()],
                "candidates": [],
                "argv": [],
                "pinned": False,
            }
        if set(new_unpinned.keys()) != set(self._dynamic_unpinned_apps.keys()):
            self._dynamic_unpinned_apps = new_unpinned
            self._rebuild_dock_slots()

    def refresh_running_windows(self):
        """Updates Dock running/active/minimized indicators strictly from real X11 EWMH properties."""
        if not self._win_tracker or not self._win_tracker.available:
            return
        state = self._win_tracker.list_windows(exclude_pids={os.getpid()})
        self.running_windows = state.get("windows", [])
        self.active_wid = state.get("active_wid", 0)
        cur_desk = state.get("current_desktop", 0)
        if isinstance(cur_desk, int) and 0 <= cur_desk <= 3 and (cur_desk + 1) != self.active_space:
            self.active_space = cur_desk + 1
            self.draw_wallpaper()

        self.running_apps = {w.get("title", "") for w in self.running_windows if w.get("title")}
        self._sync_unpinned_running_apps()
        self.update_dock_indicators()

    def update_dock_indicators(self):
        """Separates real EWMH application lifecycle (_app_state) from desktop overlays (_overlay_active).

        Opening Quick Settings or Session Control never marks Giri Control or any other
        application slot as running, active, or minimized.
        """
        ov_state = self.overlays.state
        for name, slot in self.dock_dots.items():
            if ov_state == "session":
                slot._hovered = False
            if name == "Giri Launch":
                # Launcher is a desktop overlay trigger, never a running application.
                slot._app_state = "closed"
                slot._window_count = 0
                slot._overlay_active = (ov_state == "launcher")
                if hasattr(slot, "_redraw"):
                    slot._redraw()
                continue
            matchers = self.dock_matchers.get(name)
            matches = self._find_matching_windows(matchers) if matchers else []
            slot._app_state = classify_dock_app_state(matches)
            slot._window_count = len(matches)
            slot._overlay_active = False
            if hasattr(slot, "_redraw"):
                slot._redraw()

    def _redraw_launcher_surface(self, lw, lh):
        if not hasattr(self, "_launcher_canvas") or not self._launcher_canvas.winfo_exists():
            return
        self._launcher_canvas.configure(width=lw, height=lh)
        self._launcher_bg_ref = ui.render_rounded_rect(
            lw,
            lh,
            ui.RADII["launcher"],
            fill_hex=ui.PALETTE["panel_bg"],
            border_hex=ui.PALETTE["panel_border"],
            border_width=1,
            specular_hex=ui.PALETTE["panel_specular"],
            bg_hex=ui.PALETTE["panel_bg"],
        )
        if self._launcher_bg_item is None:
            self._launcher_bg_item = self._launcher_canvas.create_image(0, 0, image=self._launcher_bg_ref, anchor="nw")
        else:
            self._launcher_canvas.itemconfigure(self._launcher_bg_item, image=self._launcher_bg_ref)
        inner_w = max(260, lw - 44)
        inner_h = max(200, lh - 32)
        if self._launcher_win_item is None:
            self._launcher_win_item = self._launcher_canvas.create_window(
                22, 18, window=self.launcher_frame, width=inner_w, height=inner_h, anchor="nw"
            )
        else:
            self._launcher_canvas.coords(self._launcher_win_item, 22, 18)
            self._launcher_canvas.itemconfigure(self._launcher_win_item, width=inner_w, height=inner_h)

    def _draw_launcher_search_bg(self, focused=False):
        if not hasattr(self, "_launcher_search_canvas") or not self._launcher_search_canvas.winfo_exists():
            return
        sw = int(self._launcher_search_canvas.winfo_reqwidth()) or 596
        border_col = ui.PALETTE["input_focus"] if focused else ui.PALETTE["input_border"]
        self._launcher_search_bg_ref = ui.render_rounded_rect(
            sw,
            46,
            ui.RADII["input"],
            fill_hex=ui.PALETTE["input_bg"],
            border_hex=border_col,
            border_width=1,
            specular_hex=ui.PALETTE["panel_specular"] if focused else None,
            bg_hex=ui.PALETTE["panel_bg"],
        )
        self._launcher_search_canvas.itemconfigure(self._launcher_search_bg_item, image=self._launcher_search_bg_ref)

    def _sync_search_placeholder(self):
        if hasattr(self, "_search_placeholder_lbl") and self._search_placeholder_lbl.winfo_exists():
            if self.search_entry.get():
                self._search_placeholder_lbl.place_forget()
            else:
                self._search_placeholder_lbl.place(x=66, y=23, anchor="w")

    def setup_launcher(self):
        """Builds the modern centered floating Giri Launcher (4-col glass tile grid + command search)."""
        sw, _ = self._query_screen_size()
        lw, lh, _, _ = self._launcher_geometry()
        rm = self._reduced_motion_enabled()
        pbg = ui.PALETTE["panel_bg"]
        inner_w = max(260, lw - 44)

        self.launcher_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.launcher_win,
            title="Giri Launcher",
            role="launcher",
            tk_type="dialog",
            geom=self._launcher_geometry(),
            screen_w=sw,
        )
        self.launcher_win.configure(bg=pbg)

        self._launcher_canvas = tk.Canvas(
            self.launcher_win, width=lw, height=lh, bg=pbg, bd=0, highlightthickness=0
        )
        self._launcher_canvas.pack(fill="both", expand=True)
        self.launcher_frame = tk.Frame(self._launcher_canvas, bg=pbg, bd=0, highlightthickness=0)
        self._launcher_bg_item = None
        self._launcher_win_item = None
        self._redraw_launcher_surface(lw, lh)

        # Prominent floating glass command search bar (brand mark + search icon + entry + count pill)
        self._launcher_logo_img = self._load_shell_icon("giri-mark.png", 20)
        self._launcher_search_icon = ui.render_search_icon(16, ui.PALETTE["accent_soft_cyan"])
        self._launcher_empty_icon = ui.render_search_icon(34, ui.PALETTE["text_muted"])
        self._launcher_search_canvas = tk.Canvas(
            self.launcher_frame, width=inner_w, height=46, bg=pbg, bd=0, highlightthickness=0
        )
        self._launcher_search_canvas.pack(fill="x", pady=(0, 12))
        self._launcher_search_bg_item = self._launcher_search_canvas.create_image(0, 0, anchor="nw")
        self._draw_launcher_search_bg(focused=False)
        if self._launcher_logo_img:
            self._launcher_search_canvas.create_image(20, 23, image=self._launcher_logo_img, anchor="center")
        self._launcher_search_canvas.create_line(36, 13, 36, 33, fill=ui.PALETTE["divider"], width=1)
        self._launcher_search_canvas.create_image(52, 23, image=self._launcher_search_icon, anchor="center")

        self.search_entry = tk.Entry(
            self._launcher_search_canvas,
            font=ui.font(11),
            bg=ui.PALETTE["input_bg"],
            fg=ui.PALETTE["text_primary"],
            insertbackground=ui.PALETTE["accent_cyan"],
            relief="flat",
            bd=0,
            highlightthickness=0,
        )
        self._launcher_search_canvas.create_window(
            66, 23, window=self.search_entry, width=max(120, inner_w - 154), height=28, anchor="w"
        )
        self._search_placeholder_lbl = tk.Label(
            self._launcher_search_canvas,
            text="Search apps, tools, or actions...",
            font=ui.font(11),
            fg=ui.PALETTE["text_muted"],
            bg=ui.PALETTE["input_bg"],
            cursor="xterm",
        )
        self._search_placeholder_lbl.bind("<Button-1>", lambda _e: self.search_entry.focus_set())
        self._sync_search_placeholder()

        self.lbl_launcher_count = tk.Label(
            self._launcher_search_canvas,
            text="0 apps",
            font=ui.font(8),
            fg=ui.PALETTE["text_muted"],
            bg=ui.PALETTE["input_bg"],
        )
        self._launcher_search_canvas.create_window(inner_w - 14, 23, window=self.lbl_launcher_count, anchor="e")

        self.search_entry.bind("<FocusIn>", lambda _e: self._draw_launcher_search_bg(focused=True))
        self.search_entry.bind("<FocusOut>", lambda _e: self._draw_launcher_search_bg(focused=False))
        self.search_entry.bind("<KeyRelease>", self._on_launcher_key)
        self.search_entry.bind("<Down>", lambda _e: self._launcher_move_selection(4))
        self.search_entry.bind("<Up>", lambda _e: self._launcher_move_selection(-4))
        self.search_entry.bind("<Right>", lambda _e: self._launcher_move_selection(1))
        self.search_entry.bind("<Left>", lambda _e: self._launcher_move_selection(-1))
        self.search_entry.bind("<Return>", lambda _e: self._launcher_activate_selected())

        # Restrained borderless filter strip (active pill gets soft electric-blue highlight)
        cat_frame = tk.Frame(self.launcher_frame, bg=pbg, bd=0, highlightthickness=0)
        cat_frame.pack(fill="x", pady=(0, 12))

        self.categories = ["All", "System", "Dev", "Media", "Settings", "Office"]
        cat_widths = {"All": 46, "System": 64, "Dev": 50, "Media": 58, "Settings": 68, "Office": 56}
        self.cat_buttons = {}
        for i, cat in enumerate(self.categories):
            is_act = cat == "All"
            btn = ui.PillButton(
                cat_frame,
                text=cat,
                command=lambda c=cat: self.select_category(c),
                width=cat_widths[cat],
                height=26,
                radius=13,
                bg_parent=pbg,
                fill=pbg,
                hover_fill=ui.PALETTE["card_hover"],
                active_fill=ui.PALETTE["pill_active"],
                fg=ui.PALETTE["text_muted"],
                active_fg=ui.PALETTE["accent_cyan"],
                active_border=ui.PALETTE["accent_blue"],
                font_spec=ui.font(8, "bold" if is_act else "normal"),
                active=is_act,
                reduced_motion=rm,
            )
            btn.pack(side="left", padx=(0 if i == 0 else 6, 0))
            self.cat_buttons[cat] = btn

        # Right-side subtle glass backend indicator (honest — never fakes FULL GLASS)
        self.lbl_launcher_mode = tk.Label(
            cat_frame,
            text=self._glass_status_label(),
            font=ui.font(7),
            fg=ui.PALETTE["text_muted"],
            bg=pbg,
        )
        self.lbl_launcher_mode.pack(side="right")

        # Scrollable 4-column modern application tile grid
        list_outer = tk.Frame(self.launcher_frame, bg=pbg, bd=0, highlightthickness=0)
        list_outer.pack(fill="both", expand=True, pady=(0, 6))
        self._app_scroll_canvas = tk.Canvas(list_outer, bg=pbg, bd=0, highlightthickness=0)
        self._app_scroll_canvas.pack(fill="both", expand=True)
        self.app_list_frame = tk.Frame(self._app_scroll_canvas, bg=pbg, bd=0, highlightthickness=0)
        self._app_scroll_win = self._app_scroll_canvas.create_window(0, 0, window=self.app_list_frame, anchor="nw", width=inner_w)
        self.app_list_frame.bind(
            "<Configure>",
            lambda _e: self._app_scroll_canvas.configure(scrollregion=self._app_scroll_canvas.bbox("all")),
        )
        self._app_scroll_canvas.bind(
            "<MouseWheel>",
            lambda e: self._app_scroll_canvas.yview_scroll(int(-1 * (e.delta / 120)), "units"),
        )
        self._app_scroll_canvas.bind("<Button-4>", lambda _e: self._app_scroll_canvas.yview_scroll(-1, "units"))
        self._app_scroll_canvas.bind("<Button-5>", lambda _e: self._app_scroll_canvas.yview_scroll(1, "units"))

        self._launcher_cat_icons = {}
        self.apps = self._discover_launcher_apps()
        self.populate_apps(self.apps)

        # Ultra-minimal footer: keyboard hint left, compact session triggers right
        tk.Frame(self.launcher_frame, bg=ui.PALETTE["divider"], height=1, bd=0, highlightthickness=0).pack(
            fill="x", side="bottom", pady=(0, 0)
        )
        pwr_footer = tk.Frame(self.launcher_frame, bg=pbg, bd=0, highlightthickness=0)
        pwr_footer.pack(fill="x", side="bottom", pady=(8, 0))

        tk.Label(
            pwr_footer,
            text="↑↓←→ Navigate   •   Enter Launch   •   Esc Close",
            font=ui.font(7),
            fg=ui.PALETTE["text_muted"],
            bg=pbg,
        ).pack(side="left")

        right_actions = tk.Frame(pwr_footer, bg=pbg, bd=0, highlightthickness=0)
        right_actions.pack(side="right")
        for idx, (label, cmd, w_px, fill_c, hov_c, fg_c, brd_c, bold) in enumerate([
            ("Lock", self.action_lock, 50, pbg, ui.PALETTE["card_hover"], ui.PALETTE["text_secondary"], None, False),
            ("Log Out", self.action_logout, 60, pbg, ui.PALETTE["card_hover"], ui.PALETTE["text_secondary"], None, False),
            ("Reboot", self.action_reboot, 56, pbg, ui.PALETTE["card_hover"], ui.PALETTE["warning"], None, False),
            ("Power", self.action_shutdown, 56, ui.PALETTE["danger_bg"], ui.PALETTE["danger_hover"], ui.PALETTE["danger"], "#4c1d2e", True),
        ]):
            pb = ui.PillButton(
                right_actions,
                text=label,
                command=cmd,
                width=w_px,
                height=26,
                radius=8,
                bg_parent=pbg,
                fill=fill_c,
                hover_fill=hov_c,
                fg=fg_c,
                border=brd_c,
                font_spec=ui.font(7, "bold" if bold else "normal"),
                reduced_motion=rm,
            )
            pb.pack(side="left", padx=(0 if idx == 0 else 6, 0))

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
        self._sync_search_placeholder()
        if os.environ.get("GIRI_DEBUG_KEYS") == "1" and event is not None:
            print(f"LAUNCHER_KEY keysym={event.keysym!r} char={event.char!r} val={self.search_entry.get()!r}", flush=True)
        if event is not None and event.keysym in ("Up", "Down", "Left", "Right", "Return", "Escape"):
            return
        self.filter_apps()
        if not self.non_interactive and not self._shutting_down and hasattr(self, "launcher_win") and self.launcher_win.winfo_exists():
            if self.overlays.state == "launcher":
                self.launcher_win._glx_synced_wid = None
                self._schedule_glx_post_map_sync(self.launcher_win, self._launcher_geometry, role="launcher")

    def _launcher_move_selection(self, delta):
        if not self.filtered_apps:
            return "break"
        self.launcher_selected_index = (self.launcher_selected_index + delta) % len(self.filtered_apps)
        self._update_launcher_selection_highlight()
        # Auto-scroll selected grid row into view (4 columns per row, stride 98px)
        row_idx = self.launcher_selected_index // 4
        row_h = 98
        y_top = row_idx * row_h
        y_bot = y_top + row_h
        total_rows = max(1, (len(self.filtered_apps) + 3) // 4)
        total_h = max(1, total_rows * row_h)
        vis_h = max(1, self._app_scroll_canvas.winfo_height())
        cur_top = self._app_scroll_canvas.yview()[0] * total_h
        if y_top < cur_top:
            self._app_scroll_canvas.yview_moveto(y_top / total_h)
        elif y_bot > cur_top + vis_h:
            self._app_scroll_canvas.yview_moveto(max(0.0, (y_bot - vis_h) / total_h))
        return "break"

    def _launcher_activate_selected(self):
        if not self.filtered_apps:
            return "break"
        idx = max(0, min(self.launcher_selected_index, len(self.filtered_apps) - 1))
        entry = self.filtered_apps[idx]
        self._launch_desktop_entry(entry)
        return "break"

    def _update_launcher_selection_highlight(self):
        for i, tile in enumerate(self.launcher_row_buttons):
            if not tile.winfo_exists():
                continue
            tile._selected = (i == self.launcher_selected_index)
            if hasattr(tile, "_redraw"):
                tile._redraw()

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
            is_act = (c == cat)
            btn.set_state(active=is_act, font_spec=ui.font(8, "bold" if is_act else "normal"))
        self.filter_apps()

    def _resolve_launcher_app_icon(self, name, category):
        """Reuses bundled crisp PNG icons for core apps; falls back to rounded monogram badge."""
        nl = str(name).lower()
        icon_file = None
        if any(k in nl for k in ("terminal", "kitty", "xterm", "console", "shell")):
            icon_file = "terminal.png"
        elif any(k in nl for k in ("file", "thunar", "pcmanfm", "nautilus", "folder")):
            icon_file = "files.png"
        elif any(k in nl for k in ("editor", "code", "mousepad", "gedit", "featherpad", "writer")):
            icon_file = "editor.png"
        elif any(k in nl for k in ("image", "photo", "viewnior", "eog", "gallery", "media")):
            icon_file = "images.png"
        elif any(k in nl for k in ("monitor", "task", "system monitor", "htop")):
            icon_file = "monitor.png"
        elif any(k in nl for k in ("control", "setting", "preference")):
            icon_file = "settings.png"
        if icon_file:
            loaded = self._load_shell_icon(icon_file, 34)
            if loaded is not None:
                return loaded
        key = (str(name).strip()[:1].upper() or "A", category)
        if key not in self._launcher_cat_icons:
            self._launcher_cat_icons[key] = ui.render_app_monogram_icon(name, category, size=34)
        return self._launcher_cat_icons[key]

    def populate_apps(self, app_list):
        pbg = ui.PALETTE["panel_bg"]
        rm = self._reduced_motion_enabled()
        for w in self.app_list_frame.winfo_children():
            w.destroy()

        total_count = len(app_list)
        visible = list(app_list)[:12]
        self.filtered_apps = visible
        self.launcher_row_buttons = []
        self.launcher_selected_index = 0

        if hasattr(self, "lbl_launcher_count") and self.lbl_launcher_count.winfo_exists():
            suffix = "app" if total_count == 1 else "apps"
            self.lbl_launcher_count.config(text=f"{total_count} {suffix}")

        if not visible:
            empty = tk.Frame(self.app_list_frame, bg=pbg, pady=68, bd=0, highlightthickness=0)
            empty.pack(fill="both", expand=True)
            if getattr(self, "_launcher_empty_icon", None):
                tk.Label(empty, image=self._launcher_empty_icon, bg=pbg, bd=0).pack(pady=(0, 10))
            tk.Label(
                empty, text="No applications found", font=ui.font(11, "bold"), fg=ui.PALETTE["text_primary"], bg=pbg
            ).pack(pady=(0, 4))
            tk.Label(
                empty,
                text="Try another search term or switch the filter to All.",
                font=ui.font(8),
                fg=ui.PALETTE["text_muted"],
                bg=pbg,
            ).pack()
            return

        cols = 4
        gap_x = 12
        gap_y = 10
        inner_w = max(260, self._launcher_geometry()[0] - 44)
        tile_w = max(96, (inner_w - gap_x * (cols - 1)) // cols)
        tile_h = 88

        for c_i in range(cols):
            self.app_list_frame.grid_columnconfigure(c_i, weight=1, uniform="launcher_col")

        for i, item in enumerate(visible):
            name = item.get("name", "Application")
            cat = item.get("category", "Other")
            short_name = name if len(name) <= 16 else (name[:15].rstrip() + "…")
            app_icon = self._resolve_launcher_app_icon(name, cat)

            r_idx, c_idx = divmod(i, cols)
            pad_l = 0 if c_idx == 0 else gap_x // 2
            pad_r = 0 if c_idx == cols - 1 else gap_x // 2

            tile = tk.Canvas(
                self.app_list_frame, width=tile_w, height=tile_h, bg=pbg, bd=0, highlightthickness=0, cursor="hand2"
            )
            tile.grid(row=r_idx, column=c_idx, padx=(pad_l, pad_r), pady=(0, gap_y), sticky="ew")

            def _init_tile(c, idx, nm, ct, ic, tw, th):
                c._selected = (idx == 0)
                c._hovered = False
                c._bg_ref = None

                def _draw():
                    c.delete("all")
                    if c._selected:
                        fill_h = ui.PALETTE["card_active"]
                        brd_h = ui.PALETTE["accent_cyan"]
                        spec_h = ui.PALETTE["panel_specular"]
                        name_fg = ui.PALETTE["accent_cyan"]
                    elif c._hovered:
                        fill_h = ui.PALETTE["card_hover"]
                        brd_h = ui.PALETTE["panel_border"]
                        spec_h = ui.PALETTE["panel_specular"]
                        name_fg = ui.PALETTE["text_primary"]
                    else:
                        fill_h = ui.PALETTE["card_bg"]
                        brd_h = ui.PALETTE["divider"]
                        spec_h = None
                        name_fg = ui.PALETTE["text_primary"]
                    c._bg_ref = ui.render_rounded_rect(
                        tw, th, 14, fill_hex=fill_h, border_hex=brd_h, border_width=1, specular_hex=spec_h, bg_hex=pbg
                    )
                    c.create_image(0, 0, image=c._bg_ref, anchor="nw")
                    cx = tw // 2
                    c.create_image(cx, 28, image=ic, anchor="center")
                    c.create_text(cx, 58, text=nm, font=ui.font(8, "bold"), fill=name_fg, anchor="center")
                    c.create_text(cx, 74, text=ct, font=ui.font(7), fill=ui.PALETTE["text_muted"], anchor="center")

                c._redraw = _draw
                _draw()

            _init_tile(tile, i, short_name, cat, app_icon, tile_w, tile_h)

            def _bind_tile(c, idx, ent):
                drag_state = {"x0": 0, "y0": 0, "dragging": False}

                def _enter(_e):
                    if not rm:
                        c._hovered = True
                        c._redraw()

                def _leave(_e):
                    if c._hovered:
                        c._hovered = False
                        c._redraw()

                def _press(e):
                    drag_state["x0"] = e.x_root
                    drag_state["y0"] = e.y_root
                    drag_state["dragging"] = False

                def _motion(e):
                    if abs(e.x_root - drag_state["x0"]) + abs(e.y_root - drag_state["y0"]) >= 12:
                        drag_state["dragging"] = True
                        over = self._is_point_over_dock(e.x_root, e.y_root)
                        if over != self._dock_drop_highlight:
                            self._dock_drop_highlight = over
                            dw, dh, _, _ = self._dock_geometry()
                            self._redraw_dock_surface(dw, dh)

                def _release(e):
                    was_drag = drag_state["dragging"]
                    drag_state["dragging"] = False
                    if self._dock_drop_highlight:
                        self._dock_drop_highlight = False
                        dw, dh, _, _ = self._dock_geometry()
                        self._redraw_dock_surface(dw, dh)
                    if was_drag and self._is_point_over_dock(e.x_root, e.y_root):
                        self.pin_app_to_dock(ent)
                        return
                    if not was_drag:
                        self.launcher_selected_index = idx
                        self._launch_desktop_entry(ent)

                c.bind("<Enter>", _enter)
                c.bind("<Leave>", _leave)
                c.bind("<ButtonPress-1>", _press)
                c.bind("<B1-Motion>", _motion)
                c.bind("<ButtonRelease-1>", _release)
                c.bind("<Button-4>", lambda _e: self._app_scroll_canvas.yview_scroll(-1, "units"))
                c.bind("<Button-5>", lambda _e: self._app_scroll_canvas.yview_scroll(1, "units"))
                c.bind("<MouseWheel>", lambda e: self._app_scroll_canvas.yview_scroll(int(-1 * (e.delta / 120)), "units"))

            _bind_tile(tile, i, item)
            self.launcher_row_buttons.append(tile)

    def filter_apps(self, event=None):
        self._sync_search_placeholder()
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
        if hasattr(self, "_app_scroll_canvas") and self._app_scroll_canvas.winfo_exists():
            self._app_scroll_canvas.yview_moveto(0.0)

    def _redraw_qs_surface(self, qw, qh):
        if not hasattr(self, "_qs_canvas") or not self._qs_canvas.winfo_exists():
            return
        self._qs_canvas.configure(width=qw, height=qh)
        self._qs_bg_ref = ui.render_rounded_rect(
            qw,
            qh,
            ui.RADII["panel"],
            fill_hex=ui.PALETTE["panel_bg"],
            border_hex=ui.PALETTE["panel_border"],
            border_width=1,
            specular_hex=ui.PALETTE["panel_specular"],
            bg_hex=ui.PALETTE["panel_bg"],
        )
        if self._qs_bg_item is None:
            self._qs_bg_item = self._qs_canvas.create_image(0, 0, image=self._qs_bg_ref, anchor="nw")
        else:
            self._qs_canvas.itemconfigure(self._qs_bg_item, image=self._qs_bg_ref)
        inner_w = max(220, qw - 32)
        inner_h = max(180, qh - 24)
        if self._qs_win_item is None:
            self._qs_win_item = self._qs_canvas.create_window(
                16, 12, window=self.qs_frame, width=inner_w, height=inner_h, anchor="nw"
            )
        else:
            self._qs_canvas.coords(self._qs_win_item, 16, 12)
            self._qs_canvas.itemconfigure(self._qs_win_item, width=inner_w, height=inner_h)

    def _read_nightlight_state(self):
        cfg_path = os.path.expanduser("~/.config/giri/nightlight.json")
        if sys.platform.startswith("linux") and not shutil.which("xrandr"):
            return {"available": False, "enabled": False, "preset": "Unavailable"}
        enabled = False
        preset = "Daylight"
        if os.path.isfile(cfg_path):
            try:
                with open(cfg_path, "r", encoding="utf-8") as f:
                    data = json.load(f)
                    enabled = bool(data.get("enabled", False))
                    p = str(data.get("current_preset", "day"))
                    preset = {"day": "Daylight", "sunset": "Sunset 4500K", "warm": "Warm 3500K", "bedtime": "Bedtime"}.get(p, p.title())
            except Exception:
                pass
        return {"available": True, "enabled": enabled, "preset": preset}

    def setup_quick_settings(self):
        sw, _ = self._query_screen_size()
        qw, qh, _, _ = self._qs_geometry()
        rm = self._reduced_motion_enabled()
        pbg = ui.PALETTE["panel_bg"]
        cbg = ui.PALETTE["card_bg"]
        inner_w = max(220, qw - 32)

        self.qs_win = tk.Toplevel(self)
        self._apply_panel_attributes(
            self.qs_win,
            title="Giri Quick Settings",
            role="quick_settings",
            tk_type="dialog",
            geom=self._qs_geometry(),
            screen_w=sw,
        )

        self.qs_win.configure(bg=pbg)
        self._qs_canvas = tk.Canvas(
            self.qs_win, width=qw, height=qh, bg=pbg, bd=0, highlightthickness=0
        )
        self._qs_canvas.pack(fill="both", expand=True)
        self.qs_frame = tk.Frame(self._qs_canvas, bg=pbg, bd=0, highlightthickness=0)
        self._qs_bg_item = None
        self._qs_win_item = None
        self._redraw_qs_surface(qw, qh)

        # Header row
        hdr = tk.Frame(self.qs_frame, bg=pbg, bd=0, highlightthickness=0)
        hdr.pack(fill="x", pady=(0, 6))
        title_col = tk.Frame(hdr, bg=pbg, bd=0, highlightthickness=0)
        title_col.pack(side="left")
        tk.Label(title_col, text="Quick Settings", font=ui.font(12, "bold"), fg=ui.PALETTE["text_primary"], bg=pbg).pack(
            anchor="w"
        )
        tk.Label(
            title_col, text="Live device & appearance controls", font=ui.font(7), fg=ui.PALETTE["text_muted"], bg=pbg
        ).pack(anchor="w")
        ui.PillButton(
            hdr,
            text="×",
            command=self.toggle_quick_settings,
            width=26,
            height=26,
            radius=13,
            bg_parent=pbg,
            fill=ui.PALETTE["card_bg"],
            hover_fill=ui.PALETTE["card_hover"],
            fg=ui.PALETTE["text_secondary"],
            font_spec=ui.font(10, "bold"),
            reduced_motion=rm,
        ).pack(side="right", pady=2)

        # 2x2 rounded ToggleCard grid with real pill switches
        card_w = max(106, (inner_w - 8) // 2)
        grid_f = tk.Frame(self.qs_frame, bg=pbg, bd=0, highlightthickness=0)
        grid_f.pack(fill="x", pady=(0, 6))

        self.btn_qs_wifi = ui.ToggleCard(
            grid_f, "Wi-Fi", subtitle="Unavailable", command=self._qs_toggle_wifi, width=card_w, height=54, bg_parent=pbg, on=False, available=False, reduced_motion=rm
        )
        self.btn_qs_wifi.grid(row=0, column=0, padx=(0, 4), pady=(0, 3))

        self.btn_qs_bt = ui.ToggleCard(
            grid_f, "Bluetooth", subtitle="Unavailable", command=self._qs_toggle_bt, width=card_w, height=54, bg_parent=pbg, on=False, available=False, reduced_motion=rm
        )
        self.btn_qs_bt.grid(row=0, column=1, padx=(4, 0), pady=(0, 3))

        nl_init = self._read_nightlight_state()
        self.btn_qs_night = ui.ToggleCard(
            grid_f, "Night Light", subtitle=nl_init["preset"], command=self._qs_toggle_nightlight, width=card_w, height=54, bg_parent=pbg, on=nl_init["enabled"], available=nl_init["available"], reduced_motion=rm
        )
        self.btn_qs_night.grid(row=1, column=0, padx=(0, 4), pady=(3, 0))

        self.btn_qs_dnd = ui.ToggleCard(
            grid_f, "Do Not Disturb", subtitle="Unavailable", command=self._qs_toggle_dnd, width=card_w, height=54, bg_parent=pbg, on=False, available=False, reduced_motion=rm
        )
        self.btn_qs_dnd.grid(row=1, column=1, padx=(4, 0), pady=(3, 0))

        # Grouped sliders card (Volume + Brightness using sleek rounded PillSlider — zero raw tk.Scale)
        self._qs_sliders_bg = ui.render_rounded_rect(
            inner_w, 108, ui.RADII["card"], fill_hex=cbg, border_hex=ui.PALETTE["card_border"], border_width=1, bg_hex=pbg
        )
        sliders_canvas = tk.Canvas(self.qs_frame, width=inner_w, height=108, bg=pbg, bd=0, highlightthickness=0)
        sliders_canvas.pack(fill="x", pady=(0, 5))
        sliders_canvas.create_image(0, 0, image=self._qs_sliders_bg, anchor="nw")
        sliders_inner = tk.Frame(sliders_canvas, bg=cbg, bd=0, highlightthickness=0)
        sliders_canvas.create_window(12, 8, window=sliders_inner, width=inner_w - 24, height=92, anchor="nw")

        aud_hdr = tk.Frame(sliders_inner, bg=cbg, bd=0, highlightthickness=0)
        aud_hdr.pack(fill="x")
        self.lbl_qs_vol = tk.Label(aud_hdr, text="Volume  •  Unavailable", font=ui.font(8, "bold"), fg=ui.PALETTE["text_secondary"], bg=cbg)
        self.lbl_qs_vol.pack(side="left")
        self.btn_qs_mute = ui.PillButton(
            aud_hdr,
            text="Mute",
            command=self._qs_toggle_mute,
            width=58,
            height=20,
            radius=7,
            bg_parent=cbg,
            fill=ui.PALETTE["pill_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            fg=ui.PALETTE["text_secondary"],
            font_spec=ui.font(7, "bold"),
            enabled=False,
            reduced_motion=rm,
        )
        self.btn_qs_mute.pack(side="right")

        self.qs_vol_scale = ui.PillSlider(
            sliders_inner, width=inner_w - 24, height=20, min_val=0, max_val=100, value=0, available=False, command=self._qs_set_volume, bg_parent=cbg
        )
        self.qs_vol_scale.pack(fill="x", pady=(2, 4))

        tk.Frame(sliders_inner, bg=ui.PALETTE["divider"], height=1, bd=0, highlightthickness=0).pack(fill="x", pady=(0, 4))

        self.lbl_qs_bri = tk.Label(sliders_inner, text="Brightness  •  Unavailable", font=ui.font(8, "bold"), fg=ui.PALETTE["text_secondary"], bg=cbg)
        self.lbl_qs_bri.pack(anchor="w")
        self.qs_bri_scale = ui.PillSlider(
            sliders_inner, width=inner_w - 24, height=20, min_val=5, max_val=100, value=50, available=False, command=self._qs_set_brightness, bg_parent=cbg
        )
        self.qs_bri_scale.pack(fill="x", pady=(2, 0))

        tk.Label(
            self.qs_frame,
            text="Game Mode / Performance profiles unavailable (deferred)",
            font=ui.font(7),
            fg=ui.PALETTE["text_muted"],
            bg=pbg,
        ).pack(anchor="w", pady=(0, 5))

        # Segmented Visual Profile Switcher
        tk.Label(self.qs_frame, text="Visual Profile", font=ui.font(8, "bold"), fg=ui.PALETTE["text_secondary"], bg=pbg).pack(
            anchor="w", pady=(0, 3)
        )
        seg_btn_w = (inner_w - 10) // 2
        self._qs_prof_bg = ui.render_rounded_rect(
            inner_w, 32, 9, fill_hex=ui.PALETTE["input_bg"], border_hex=ui.PALETTE["divider"], border_width=1, bg_hex=pbg
        )
        prof_c = tk.Canvas(self.qs_frame, width=inner_w, height=32, bg=pbg, bd=0, highlightthickness=0)
        prof_c.pack(fill="x", pady=(0, 6))
        prof_c.create_image(0, 0, image=self._qs_prof_bg, anchor="nw")
        self.btn_profile_classic = ui.PillButton(
            prof_c,
            text="Giri Classic",
            command=lambda: self.switch_profile("classic"),
            width=seg_btn_w,
            height=24,
            radius=7,
            bg_parent=ui.PALETTE["input_bg"],
            fill=ui.PALETTE["input_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            fg=ui.PALETTE["text_secondary"],
            active_fg=ui.PALETTE["accent_cyan"],
            active_border=ui.PALETTE["accent_blue"],
            font_spec=ui.font(8, "bold" if self.profile == "classic" else "normal"),
            active=(self.profile == "classic"),
            reduced_motion=rm,
        )
        prof_c.create_window(4, 4, window=self.btn_profile_classic, anchor="nw")
        self.btn_profile_modern = ui.PillButton(
            prof_c,
            text="Giri Modern",
            command=lambda: self.switch_profile("modern"),
            width=seg_btn_w,
            height=24,
            radius=7,
            bg_parent=ui.PALETTE["input_bg"],
            fill=ui.PALETTE["input_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["accent_blue"],
            fg=ui.PALETTE["text_secondary"],
            active_fg="#ffffff",
            active_border=ui.PALETTE["accent_blue"],
            font_spec=ui.font(8, "bold" if self.profile == "modern" else "normal"),
            active=(self.profile == "modern"),
            reduced_motion=rm,
        )
        prof_c.create_window(6 + seg_btn_w, 4, window=self.btn_profile_modern, anchor="nw")

        # Segmented Theme Mode Switcher
        tk.Label(self.qs_frame, text="Theme Mode", font=ui.font(8, "bold"), fg=ui.PALETTE["text_secondary"], bg=pbg).pack(
            anchor="w", pady=(0, 3)
        )
        self._qs_theme_bg = ui.render_rounded_rect(
            inner_w, 32, 9, fill_hex=ui.PALETTE["input_bg"], border_hex=ui.PALETTE["divider"], border_width=1, bg_hex=pbg
        )
        theme_c = tk.Canvas(self.qs_frame, width=inner_w, height=32, bg=pbg, bd=0, highlightthickness=0)
        theme_c.pack(fill="x", pady=(0, 6))
        theme_c.create_image(0, 0, image=self._qs_theme_bg, anchor="nw")
        cur_theme = self.wallpaper_config.get("theme", "dark")
        self.btn_theme_dark = ui.PillButton(
            theme_c,
            text="Dark",
            command=lambda: self.switch_theme("dark"),
            width=seg_btn_w,
            height=24,
            radius=7,
            bg_parent=ui.PALETTE["input_bg"],
            fill=ui.PALETTE["input_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["pill_active"],
            fg=ui.PALETTE["text_secondary"],
            active_fg=ui.PALETTE["accent_cyan"],
            active_border=ui.PALETTE["accent_blue"],
            font_spec=ui.font(8, "bold" if cur_theme == "dark" else "normal"),
            active=(cur_theme == "dark"),
            reduced_motion=rm,
        )
        theme_c.create_window(4, 4, window=self.btn_theme_dark, anchor="nw")
        self.btn_theme_light = ui.PillButton(
            theme_c,
            text="Light",
            command=lambda: self.switch_theme("light"),
            width=seg_btn_w,
            height=24,
            radius=7,
            bg_parent=ui.PALETTE["input_bg"],
            fill=ui.PALETTE["input_bg"],
            hover_fill=ui.PALETTE["pill_hover"],
            active_fill=ui.PALETTE["light_surface"],
            fg=ui.PALETTE["text_secondary"],
            active_fg=ui.PALETTE["light_text"],
            font_spec=ui.font(8, "bold" if cur_theme == "light" else "normal"),
            active=(cur_theme == "light"),
            reduced_motion=rm,
        )
        theme_c.create_window(6 + seg_btn_w, 4, window=self.btn_theme_light, anchor="nw")

        # Footer action bar + honest glass/compositor status caption
        self.lbl_qs_glass_status = tk.Label(
            self.qs_frame,
            text=self._glass_status_label(),
            font=ui.font(7),
            fg=ui.PALETTE["text_muted"],
            bg=pbg,
        )
        self.lbl_qs_glass_status.pack(side="bottom", anchor="w", pady=(5, 0))
        tk.Frame(self.qs_frame, bg=ui.PALETTE["divider"], height=1, bd=0, highlightthickness=0).pack(fill="x", side="bottom")
        pwr_f = tk.Frame(self.qs_frame, bg=pbg, bd=0, highlightthickness=0)
        pwr_f.pack(fill="x", side="bottom", pady=(6, 0))
        foot_w = max(56, (inner_w - 24) // 4)
        for idx, (label, cmd, fill_c, hov_c, fg_c, bold) in enumerate([
            ("Lock", self.action_lock, ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["text_primary"], False),
            ("Log Out", self.action_logout, ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["text_primary"], False),
            ("Reboot", self.action_reboot, ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["warning"], False),
            ("Power", self.action_shutdown, ui.PALETTE["danger_bg"], ui.PALETTE["danger_hover"], ui.PALETTE["danger"], True),
        ]):
            pb = ui.PillButton(
                pwr_f,
                text=label,
                command=cmd,
                width=foot_w,
                height=30,
                radius=8,
                bg_parent=pbg,
                fill=fill_c,
                hover_fill=hov_c,
                fg=fg_c,
                border=ui.PALETTE["card_border"] if label != "Power" else "#4c1d2e",
                font_spec=ui.font(8, "bold" if bold else "normal"),
                reduced_motion=rm,
            )
            pb.pack(side="left", padx=(0 if idx == 0 else 8, 0))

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
                self.btn_qs_wifi.set_state(subtitle="Unavailable", on=False, available=False)
            elif net.get("wifi_enabled") is False:
                self.btn_qs_wifi.set_state(subtitle="Off", on=False, available=True)
            elif net["connected"]:
                self.btn_qs_wifi.set_state(subtitle=str(net["name"])[:16], on=True, available=True)
            else:
                self.btn_qs_wifi.set_state(subtitle="Disconnected", on=False, available=True)

            bt = sys_status.get_bluetooth_status()
            if not bt["available"]:
                self.btn_qs_bt.set_state(subtitle="Unavailable", on=False, available=False)
            elif bt["powered"]:
                self.btn_qs_bt.set_state(subtitle="On", on=True, available=True)
            else:
                self.btn_qs_bt.set_state(subtitle="Off", on=False, available=True)

            nl = self._read_nightlight_state()
            self.btn_qs_night.set_state(subtitle=nl["preset"], on=nl["enabled"], available=nl["available"])

            dnd = sys_status.get_dnd_status()
            if not dnd["available"]:
                self.btn_qs_dnd.set_state(subtitle="Unavailable", on=False, available=False)
            else:
                self.dnd_active = bool(dnd["paused"])
                self.btn_qs_dnd.set_state(subtitle="On" if self.dnd_active else "Off", on=self.dnd_active, available=True)

            aud = sys_status.get_audio_status()
            if not aud["available"]:
                self.lbl_qs_vol.config(text="Volume  •  Unavailable", fg=ui.PALETTE["text_muted"])
                self.qs_vol_scale.set_state(value=0, available=False)
                self.btn_qs_mute.set_state(text="Mute", enabled=False)
            else:
                label = "Muted" if aud["muted"] else f"{aud['volume']}%"
                self.lbl_qs_vol.config(text=f"Volume  •  {label}", fg=ui.PALETTE["text_primary"])
                self.qs_vol_scale.set_state(value=min(100, aud["volume"]), available=True)
                self.btn_qs_mute.set_state(text="Unmute" if aud["muted"] else "Mute", enabled=True, active=bool(aud["muted"]))

            bri = sys_status.get_brightness_status()
            if not bri["available"]:
                self.lbl_qs_bri.config(text="Brightness  •  Unavailable", fg=ui.PALETTE["text_muted"])
                self.qs_bri_scale.set_state(value=5, available=False)
            else:
                self.lbl_qs_bri.config(text=f"Brightness  •  {bri['percent']}%", fg=ui.PALETTE["text_primary"])
                self.qs_bri_scale.set_state(value=bri["percent"], available=True)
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
        self.refresh_quick_settings()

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
        v = int(float(value))
        sys_status.set_audio_volume(v)
        self.lbl_qs_vol.config(text=f"Volume  •  {v}%", fg=ui.PALETTE["text_primary"])

    def _qs_set_brightness(self, value):
        if getattr(self, "_qs_updating", False) or sys_status is None:
            return
        v = int(float(value))
        ok, _ = sys_status.set_brightness_percent(v)
        if ok:
            self.lbl_qs_bri.config(text=f"Brightness  •  {v}%", fg=ui.PALETTE["text_primary"])

    def _topbar_audio_click(self):
        if sys_status is not None and sys_status.get_audio_status()["available"]:
            sys_status.toggle_audio_mute()
            self.refresh_telemetry()
        else:
            self.toggle_quick_settings()

    def _on_overlay_state_change(self, _prev, current, _gen):
        """Synchronizes Topbar triggers, Floating Dock capsule rim, slot states, and X11 stacking."""
        self._dock_overlay_state = current
        if hasattr(self, "btn_logo") and self.btn_logo.winfo_exists():
            self.btn_logo.set_state(active=(current == "launcher"))
        if hasattr(self, "btn_qs") and self.btn_qs.winfo_exists():
            self.btn_qs.set_state(active=(current == "quick_settings"))
        if hasattr(self, "btn_power") and self.btn_power.winfo_exists():
            self.btn_power.set_state(active=(current == "session"))
        if hasattr(self, "dock_win") and self.dock_win.winfo_exists():
            dw, dh, _, _ = self._dock_geometry()
            self._redraw_dock_surface(dw, dh)
            if hasattr(self, "dock_dots"):
                self.update_dock_indicators()
            if not self.non_interactive and current != "session":
                self._x11.enforce_post_map_stacking(self.dock_win, "dock")

    def _withdraw_overlay(self, win, role=None):
        key = role or (str(id(win)) if win else None)
        if key:
            self.overlays.cancel_timers(f"anim:{key}")
            self.overlays.cancel_timers(f"sync:{key}")
        if win and win.winfo_exists():
            win._glx_synced_wid = None
            win._glx_sync_pending = False
            try:
                win.wm_attributes("-alpha", 1.0)
            except tk.TclError:
                pass
            win.withdraw()

    def _animate_overlay_fade_in(self, win, role=None):
        """Generation-guarded alpha fade-in (cancels prior animation; rests cleanly at 1.0)."""
        if self.non_interactive or self._reduced_motion_enabled() or not win or not win.winfo_exists():
            return
        anim_key = f"anim:{role or id(win)}"
        self.overlays.cancel_timers(anim_key)
        gen = self.overlays.generation
        try:
            win.wm_attributes("-alpha", 0.72)
        except tk.TclError:
            return
        steps = (0.82, 0.91, 1.0)
        for i, alpha in enumerate(steps, start=1):
            def _step(a=alpha, w=win, expected_gen=gen):
                if (not self._shutting_down) and (self.overlays.generation == expected_gen) and w.winfo_exists():
                    try:
                        w.wm_attributes("-alpha", a)
                    except tk.TclError:
                        pass
            aid = win.after(i * 32, _step)
            self._pending_sync_ids.add((win, aid))
            self.overlays.track_timer(anim_key, win, aid)

    def _present_overlay(self, win, role, geom_fn):
        if not win or not win.winfo_exists():
            return
        sw, _ = self._query_screen_size()
        w, h, x, y = geom_fn()
        win.geometry(f"{w}x{h}+{x}+{y}")
        win.update_idletasks()
        comp_state = self._x11.get_compositor_state()
        self._x11.apply_role(win, role, screen_w=sw)
        self._x11.apply_glass_properties(win, role, compositor_state=comp_state)
        if not self.non_interactive:
            win.deiconify()
            win.geometry(f"{w}x{h}+{x}+{y}")
            win.lift()
            win.update_idletasks()
            self._x11.move_resize_wm_window(win, x, y, w, h)
            rad = ui.RADII["launcher"] if role == "launcher" else ui.RADII["panel"]
            self._x11.apply_rounded_shape(win, w, h, rad)
            self._x11.enforce_post_map_stacking(win, role)
            self._animate_overlay_fade_in(win, role=role)
            self._schedule_glx_post_map_sync(win, geom_fn, role=role)
        if role == "launcher" and hasattr(self, "lbl_launcher_mode") and self.lbl_launcher_mode.winfo_exists():
            self.lbl_launcher_mode.config(text=self._glass_status_label())
        if role == "quick_settings" and hasattr(self, "lbl_qs_glass_status") and self.lbl_qs_glass_status.winfo_exists():
            self.lbl_qs_glass_status.config(text=self._glass_status_label())

    def toggle_launcher(self):
        if self.overlays.state == "launcher":
            self._withdraw_overlay(self.launcher_win, role="launcher")
            self.overlays.transition("idle")
        else:
            self._withdraw_overlay(getattr(self, "qs_win", None), role="quick_settings")
            self._destroy_session_dialog_widget()
            self.overlays.transition("launcher")
            self._present_overlay(self.launcher_win, "launcher", self._launcher_geometry)
            self._sync_search_placeholder()
            if not self.non_interactive:
                try:
                    self.launcher_win.focus_force()
                    self.search_entry.focus_force()
                except tk.TclError:
                    pass
                self.after(60, self._focus_launcher_entry)

    def _focus_launcher_entry(self):
        if self.overlays.state != "launcher":
            return
        if not hasattr(self, "search_entry") or not self.search_entry.winfo_exists():
            return
        try:
            if hasattr(self, "launcher_win") and self.launcher_win.winfo_exists():
                self.launcher_win.lift()
                self.launcher_win.focus_force()
            self.search_entry.focus_force()
        except tk.TclError:
            pass

    def toggle_quick_settings(self):
        if self.overlays.state == "quick_settings":
            self._withdraw_overlay(self.qs_win, role="quick_settings")
            self.overlays.transition("idle")
        else:
            self._withdraw_overlay(getattr(self, "launcher_win", None), role="launcher")
            self._destroy_session_dialog_widget()
            if not self.non_interactive:
                self.refresh_quick_settings()
            self.overlays.transition("quick_settings")
            self._present_overlay(self.qs_win, "quick_settings", self._qs_geometry)

    def get_shell_surfaces(self):
        """Returns independent shell window descriptors for verification and EWMH tests."""
        return {
            "desktop": {"title": "Giri Horizon — Desktop Environment", "role": "desktop", "window": self},
            "topbar": {"title": "Giri Top Bar", "role": "topbar", "window": self.topbar_win},
            "dock": {"title": "Giri Floating Dock", "role": "dock", "window": self.dock_win},
            "launcher": {"title": "Giri Launcher", "role": "launcher", "window": self.launcher_win},
            "quick_settings": {"title": "Giri Quick Settings", "role": "quick_settings", "window": self.qs_win},
        }

    def switch_space(self, num):
        """Preserves underlying EWMH workspace switching (Alt+1..4 / Ctrl+1..4) without Topbar clutter."""
        self.active_space = num
        self.draw_wallpaper()
        self.update_idletasks()
        if not self.non_interactive and self._win_tracker and self._win_tracker.available:
            self._win_tracker.switch_desktop(num - 1)
        if not self.non_interactive and self._x11.available:
            self._x11.sync_display()

    def switch_profile(self, profile):
        """Switches Modern/Classic visual profile without relying on a Topbar badge."""
        self.profile = profile
        if hasattr(self, "btn_profile_classic") and hasattr(self, "btn_profile_modern"):
            self.btn_profile_classic.set_state(
                active=(profile == "classic"),
                font_spec=ui.font(8, "bold" if profile == "classic" else "normal"),
            )
            self.btn_profile_modern.set_state(
                active=(profile == "modern"),
                font_spec=ui.font(8, "bold" if profile == "modern" else "normal"),
            )
        self.draw_wallpaper()
        if self.quick_settings_open:
            self.toggle_quick_settings()

    def switch_theme(self, theme):
        self.theme = theme
        self.wallpaper_config["theme"] = theme

        if self.wallpaper_config.get("auto_switch_theme", False):
            target_wp = "wallpaper_001.png"
            full_path = resolve_wallpaper_path(target_wp)
            if full_path and os.path.isfile(full_path):
                self.wallpaper_config["current_wallpaper"] = full_path
                self.wallpaper_config["current_name"] = "Wallpaper 001"
                self.wallpaper_config["is_solid_color"] = False
                for s in ["1", "2", "3", "4"]:
                    self.wallpaper_config["per_space"][s] = full_path

        if hasattr(self, "btn_theme_dark") and hasattr(self, "btn_theme_light"):
            self.btn_theme_dark.set_state(
                active=(theme == "dark"),
                font_spec=ui.font(8, "bold" if theme == "dark" else "normal"),
            )
            self.btn_theme_light.set_state(
                active=(theme == "light"),
                font_spec=ui.font(8, "bold" if theme == "light" else "normal"),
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

    def _open_notifications_menu(self):
        """Opens the real Dunst notification menu (never fabricates notifications)."""
        st = sys_status.get_notification_status() if sys_status is not None else {"available": False, "paused": None, "unread": 0, "displayed": 0, "history": 0}
        self._update_notif_indicator(st)
        menu = tk.Menu(
            self.topbar_win,
            tearoff=0,
            bg=ui.PALETTE["panel_bg"],
            fg=ui.PALETTE["text_primary"],
            activebackground=ui.PALETTE["pill_active"],
            activeforeground=ui.PALETTE["accent_cyan"],
            bd=1,
            relief="solid",
        )
        if not st.get("available"):
            menu.add_command(label="Notifications unavailable (dunstctl missing)", state="disabled")
        else:
            unread = int(st.get("unread", 0))
            displayed = int(st.get("displayed", 0))
            history = int(st.get("history", 0))
            menu.add_command(
                label=f"{unread} unread  •  {displayed} active" if unread > 0 else f"No unread notifications ({displayed} active)",
                state="disabled",
            )
            menu.add_separator()
            if history > 0 or unread > 0:
                menu.add_command(
                    label="Show Latest Notification",
                    command=lambda: [sys_status.pop_notification_history(), self.refresh_telemetry()],
                )
            pause_label = "Resume Notifications" if st.get("paused") else "Pause Notifications (DND)"
            menu.add_command(label=pause_label, command=self.toggle_dnd)
            if history > 0:
                menu.add_separator()
                menu.add_command(
                    label="Clear Notification History",
                    command=lambda: [sys_status.clear_notification_history(), self.refresh_telemetry()],
                )
        try:
            x = self.btn_dnd.winfo_rootx()
            y = self.btn_dnd.winfo_rooty() + self.btn_dnd.winfo_height() + 4
            menu.tk_popup(x, y)
        finally:
            menu.grab_release()

    def toggle_dnd(self):
        """Toggles Do Not Disturb via dunstctl and refreshes bell icon state."""
        if sys_status is not None:
            cur = sys_status.get_dnd_status()
            if not cur["available"]:
                self._update_notif_indicator({"available": False, "paused": None, "unread": 0})
                return
            target = not bool(cur["paused"])
            ok, _ = sys_status.set_dnd_enabled(target)
            if ok:
                self.dnd_active = target
                self._update_notif_indicator(sys_status.get_notification_status())
            return
        self.dnd_active = not getattr(self, "dnd_active", False)
        if shutil.which("dunstctl"):
            try:
                subprocess.run(["dunstctl", "set-paused", "true" if self.dnd_active else "false"], check=False)
            except Exception:
                pass
        self._update_notif_indicator({"available": True, "paused": self.dnd_active, "unread": 0})

    # =========================================================================
    # Session Management & Power Actions
    # =========================================================================
    def _destroy_session_dialog_widget(self):
        dlg = getattr(self, "_active_session_dialog", None)
        self._active_session_dialog = None
        if dlg is not None:
            try:
                if dlg.winfo_exists():
                    try:
                        dlg.grab_release()
                    except Exception:
                        pass
                    dlg.destroy()
            except Exception:
                pass

    def close_session_dialog(self):
        self._destroy_session_dialog_widget()
        if self.overlays.state == "session":
            self.overlays.transition("idle")

    def show_session_dialog(self):
        """Displays a coordinated rounded GiriGlassKit modal dialog for Session Control."""
        if self.overlays.state == "session" and self._active_session_dialog is not None:
            try:
                if self._active_session_dialog.winfo_exists():
                    self._active_session_dialog.lift()
                    return
            except Exception:
                pass

        # Close conflicting overlays before presenting the modal Session Control dialog
        self._withdraw_overlay(getattr(self, "launcher_win", None), role="launcher")
        self._withdraw_overlay(getattr(self, "qs_win", None), role="quick_settings")
        self._destroy_session_dialog_widget()

        rm = self._reduced_motion_enabled()
        dw, dh = 368, 362
        pbg = ui.PALETTE["panel_bg"]

        dialog = tk.Toplevel(self)
        dialog.withdraw()
        self._active_session_dialog = dialog
        dialog.title("Session Actions")
        dialog.resizable(False, False)
        dialog.configure(bg=pbg)
        sw, sh = self._query_screen_size()
        x = max(0, (sw - dw) // 2)
        y = max(0, (sh - dh) // 2)
        dialog.geometry(f"{dw}x{dh}+{x}+{y}")
        dialog.protocol("WM_DELETE_WINDOW", self.close_session_dialog)
        dialog.bind("<Escape>", lambda _e: self.close_session_dialog())
        self.overlays.transition("session")

        canvas = tk.Canvas(dialog, width=dw, height=dh, bg=pbg, bd=0, highlightthickness=0)
        canvas.pack(fill="both", expand=True)
        dialog._bg_ref = ui.render_rounded_rect(
            dw, dh, ui.RADII["panel"], fill_hex=pbg, border_hex=ui.PALETTE["panel_border"], border_width=1, specular_hex=ui.PALETTE["panel_specular"], bg_hex=pbg
        )
        canvas.create_image(0, 0, image=dialog._bg_ref, anchor="nw")
        inner = tk.Frame(canvas, bg=pbg, bd=0, highlightthickness=0)
        canvas.create_window(20, 18, window=inner, width=dw - 40, height=dh - 36, anchor="nw")

        tk.Label(inner, text="Session Control", font=ui.font(13, "bold"), fg=ui.PALETTE["text_primary"], bg=pbg).pack(
            pady=(2, 2)
        )
        tk.Label(
            inner,
            text="Choose an action for your active Giri OS session.",
            font=ui.font(8),
            fg=ui.PALETTE["text_secondary"],
            bg=pbg,
        ).pack(pady=(0, 14))

        pwr_ic = self._load_shell_icon("power.png", 16)
        dialog._pwr_ic = pwr_ic
        actions = [
            ("Lock Session", ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["text_primary"], ui.PALETTE["card_border"], None, lambda: [self.close_session_dialog(), self.action_lock()]),
            ("Switch Account", ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["accent_soft_cyan"], ui.PALETTE["card_border"], None, lambda: [self.close_session_dialog(), self.action_switch_account()]),
            ("Log Out", ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["text_primary"], ui.PALETTE["card_border"], None, lambda: [self.close_session_dialog(), self.action_logout()]),
            ("Restart System", ui.PALETTE["card_bg"], ui.PALETTE["card_hover"], ui.PALETTE["warning"], ui.PALETTE["card_border"], None, lambda: [self.close_session_dialog(), self.action_reboot()]),
            ("Shut Down", ui.PALETTE["danger_bg"], ui.PALETTE["danger_hover"], ui.PALETTE["danger"], "#4c1d2e", pwr_ic, lambda: [self.close_session_dialog(), self.action_shutdown()]),
        ]

        for text, fill_c, hov_c, fg_c, brd_c, ic, cmd in actions:
            ui.PillButton(
                inner,
                text=text,
                image=ic,
                command=cmd,
                width=dw - 56,
                height=38,
                radius=10,
                bg_parent=pbg,
                fill=fill_c,
                hover_fill=hov_c,
                fg=fg_c,
                border=brd_c,
                font_spec=ui.font(9, "bold" if text in ("Shut Down", "Restart System") else "normal"),
                padx=14,
                reduced_motion=rm,
            ).pack(pady=4)

        ui.PillButton(
            inner,
            text="Cancel",
            command=self.close_session_dialog,
            width=110,
            height=28,
            radius=8,
            bg_parent=pbg,
            fill=pbg,
            hover_fill=ui.PALETTE["card_bg"],
            fg=ui.PALETTE["text_muted"],
            font_spec=ui.font(8),
            reduced_motion=rm,
        ).pack(pady=(10, 0))
        inner.lift()
        dialog.update_idletasks()
        if not self.non_interactive:
            self._x11.apply_role(dialog, "dialog", screen_w=sw)
            self._x11.apply_glass_properties(dialog, "dialog")
            dialog.deiconify()
            dialog.geometry(f"{dw}x{dh}+{x}+{y}")
            dialog.lift()
            dialog.update_idletasks()
            self._x11.move_resize_wm_window(dialog, x, y, dw, dh)
            self._x11.apply_rounded_shape(dialog, dw, dh, ui.RADII["panel"])
            self._x11.enforce_post_map_stacking(dialog, "dialog")
            try:
                dialog.grab_set()
            except tk.TclError:
                pass
            try:
                dialog.update()
            except tk.TclError:
                pass

    def _is_point_over_dock(self, x_root, y_root):
        if not hasattr(self, "dock_win") or not self.dock_win.winfo_exists():
            return False
        try:
            dx = self.dock_win.winfo_rootx()
            dy = self.dock_win.winfo_rooty()
            dw = self.dock_win.winfo_width()
            dh = self.dock_win.winfo_height()
            return (dx - 16) <= x_root <= (dx + dw + 16) and (dy - 16) <= y_root <= (dy + dh + 16)
        except Exception:
            return False

    def action_switch_account(self):
        """Launches the fluid sliding multi-user Account Switcher (PAM-protected)."""
        if self._is_session_locked():
            return
        self.close_all_overlays()
        switcher = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri_account_switcher.py")
        if not os.path.isfile(switcher):
            switcher = "/usr/share/giri-space/session/giri_account_switcher.py"
        if os.path.isfile(switcher):
            try:
                subprocess.Popen([sys.executable, switcher], shell=False)
                return
            except OSError as exc:
                messagebox.showerror("Account Switcher Failed", f"Could not launch account switcher:\n{exc}")
                return
        messagebox.showerror("Unavailable", "Account switcher component is not installed.")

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

    def _is_session_locked(self):
        proc = getattr(self, "_lock_proc", None)
        return proc is not None and proc.poll() is None

    def _cancel_lock_poll(self):
        aid = getattr(self, "_lock_poll_after_id", None)
        if aid is not None:
            try:
                self.after_cancel(aid)
            except Exception:
                pass
            self._lock_poll_after_id = None

    def _poll_lock_process(self):
        self._lock_poll_after_id = None
        if self._shutting_down:
            return
        proc = getattr(self, "_lock_proc", None)
        if proc is None:
            return
        rc = proc.poll()
        if rc is None:
            self._lock_poll_after_id = self.after(250, self._poll_lock_process)
            return
        self._lock_proc = None
        if rc != 0:
            messagebox.showerror(
                "Session Lock Failed",
                f"Secure locker exited with error code {rc}.\nThe session was NOT locked.",
            )

    def action_lock(self):
        """Engages fail-closed secure session locking via giri-lock / i3lock (PAM) without freezing the UI loop."""
        if self._is_session_locked():
            return
        self.close_all_overlays()
        lock_bin = self._resolve_giri_lock()
        if not lock_bin:
            messagebox.showerror(
                "Session Lock Unavailable",
                "No secure locker (giri-lock / i3lock) is installed.\nThe session was NOT locked.",
            )
            return
        try:
            proc = subprocess.Popen([lock_bin], shell=False)
        except OSError as exc:
            messagebox.showerror(
                "Session Lock Failed",
                f"Failed to invoke secure locker:\n{exc}\nThe session was NOT locked.",
            )
            return
        self._lock_proc = proc
        if self.non_interactive:
            return
        self._cancel_lock_poll()
        self._lock_poll_after_id = self.after(250, self._poll_lock_process)

    def action_logout(self):
        if self._is_session_locked() or getattr(self, "_power_action_in_progress", False):
            return
        self.close_all_overlays()
        self._power_action_in_progress = True
        try:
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
        finally:
            self._power_action_in_progress = False

    def action_reboot(self):
        if self._is_session_locked() or getattr(self, "_power_action_in_progress", False):
            return
        self.close_all_overlays()
        self._power_action_in_progress = True
        try:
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
        finally:
            self._power_action_in_progress = False

    def action_shutdown(self):
        if self._is_session_locked() or getattr(self, "_power_action_in_progress", False):
            return
        self.close_all_overlays()
        self._power_action_in_progress = True
        try:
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
        finally:
            self._power_action_in_progress = False

    def _update_net_indicator(self, net):
        """Maps real NetworkManager/ModemManager state to icon + optional genuine cellular generation."""
        if not net or not net.get("available"):
            state, gen, tip = "unavailable", None, "Network unavailable (nmcli missing)"
        elif net.get("connected"):
            kind = str(net.get("kind", "")).lower()
            name = str(net.get("name", kind or "Connected"))
            if kind in ("wifi", "802-11-wireless", "wireless"):
                state, gen, tip = "wifi", None, f"Wi-Fi: {name}"
            elif kind in ("ethernet", "wired", "802-3-ethernet"):
                state, gen, tip = "ethernet", None, f"Ethernet: {name}"
            elif kind in ("cellular", "gsm", "cdma", "wwan"):
                # Never fabricate 5G: show generation ONLY when ModemManager explicitly reported it.
                raw_gen = net.get("generation")
                gen = raw_gen if raw_gen in ("5G", "4G", "3G", "2G") else None
                gen_lbl = f" ({gen})" if gen else ""
                state, tip = "cellular", f"Cellular{gen_lbl}: {name}"
            else:
                state, gen, tip = "wifi", None, f"Network: {name}"
        else:
            state, gen, tip = "disconnected", None, "Network disconnected"

        self._net_indicator_state = {"state": state, "generation": gen, "name": tip}
        if hasattr(self, "btn_net") and self.btn_net.winfo_exists():
            self._net_icon_img = ui.render_network_icon(16, state=state)
            if gen:
                self.btn_net.set_state(
                    image=self._net_icon_img,
                    text=gen,
                    width=54,
                    fg=ui.PALETTE["accent_cyan"],
                )
            else:
                self.btn_net.set_state(
                    image=self._net_icon_img,
                    text="",
                    width=30,
                    fg=ui.PALETTE["accent_cyan"] if state in ("wifi", "ethernet", "cellular") else ui.PALETTE["text_muted"],
                )
        if hasattr(self, "_tip_net"):
            self._tip_net.set_text(tip)

    def _update_audio_indicator(self, aud):
        """Maps real PipeWire/PulseAudio/ALSA state to dynamic speaker icon (up/low/muted/unavailable)."""
        if not aud or not aud.get("available"):
            state, tip = "unavailable", "Audio unavailable"
        elif aud.get("muted") or (aud.get("volume") is not None and int(aud["volume"]) == 0):
            vol_txt = f"{aud.get('volume')}%" if aud.get("volume") is not None else "0%"
            backend = aud.get("backend") or "audio"
            state, tip = "muted", f"Volume: Muted ({vol_txt}, {backend})"
        else:
            vol = int(aud.get("volume") or 0)
            backend = aud.get("backend") or "audio"
            state = "low" if vol < 50 else "up"
            tip = f"Volume: {vol}% ({backend})"

        self._audio_indicator_state = {"state": state, "volume": aud.get("volume") if aud else None, "muted": aud.get("muted") if aud else None}
        if hasattr(self, "btn_audio") and self.btn_audio.winfo_exists():
            self._audio_icon_img = ui.render_volume_icon(16, state=state)
            self.btn_audio.set_state(image=self._audio_icon_img, text="")
        if hasattr(self, "_tip_audio"):
            self._tip_audio.set_text(tip)

    def _update_notif_indicator(self, notif):
        """Maps real Dunst state to bell icon (normal, paused slash, or highlighted unread badge)."""
        if not notif or not notif.get("available"):
            unread, paused, available = 0, False, False
            col, tip = ui.PALETTE["text_muted"], "Notifications unavailable (dunstctl missing)"
        else:
            available = True
            unread = max(0, int(notif.get("unread", 0)))
            paused = bool(notif.get("paused", False))
            self.dnd_active = paused
            if paused:
                col, tip = ui.PALETTE["warning"], "Notifications paused (Do Not Disturb)"
            elif unread > 0:
                col, tip = ui.PALETTE["accent_cyan"], f"Notifications: {unread} unread"
            else:
                col, tip = ui.PALETTE["text_secondary"], "Notifications (none unread)"

        self._notif_indicator_state = {"available": available, "unread": unread, "paused": paused}
        if hasattr(self, "btn_dnd") and self.btn_dnd.winfo_exists():
            self._notif_icon_img = ui.render_bell_icon(16, color_hex=col, unread_count=unread, paused=paused)
            # Only highlight pill & show badge when genuinely unread > 0 (never permanent badge)
            badge_txt = str(min(unread, 99)) if (available and unread > 0 and not paused) else ""
            w_px = 46 if badge_txt else 30
            self.btn_dnd.set_state(
                image=self._notif_icon_img,
                text=badge_txt,
                width=w_px,
                active=(available and unread > 0 and not paused),
                fg=col,
            )
        if hasattr(self, "_tip_notif"):
            self._tip_notif.set_text(tip)

    def refresh_telemetry(self):
        """Updates Topbar with real CPU, RAM, network, audio, notifications, and battery readings."""
        if sys_status is None:
            return
        cpu = sys_status.get_cpu_percent()
        if hasattr(self, "lbl_cpu") and self.lbl_cpu.winfo_exists():
            self.lbl_cpu.config(text=f"CPU {cpu:.0f}%" if cpu is not None else "CPU N/A")

        ram = sys_status.get_ram_usage()
        if hasattr(self, "lbl_ram") and self.lbl_ram.winfo_exists():
            if ram is not None:
                used_mb, total_mb, _ = ram
                if total_mb >= 1024:
                    self.lbl_ram.config(text=f"RAM {used_mb / 1024:.1f}/{total_mb / 1024:.1f}G")
                else:
                    self.lbl_ram.config(text=f"RAM {used_mb}/{total_mb}M")
            else:
                self.lbl_ram.config(text="RAM N/A")

        self._update_net_indicator(sys_status.get_network_status())
        self._update_audio_indicator(sys_status.get_audio_status())
        self._update_notif_indicator(sys_status.get_notification_status())

        bat = sys_status.get_battery_status()
        if hasattr(self, "lbl_battery") and self.lbl_battery.winfo_exists():
            if bat["available"]:
                self.lbl_battery.config(text=f"Bat {bat['percent']}%", fg=ui.PALETTE["text_primary"])
                if not self.lbl_battery.winfo_manager():
                    self.lbl_battery.pack(side="left", padx=4, before=self.btn_net)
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
                use_12h = self.prefs is not None and self.prefs.desktop.get("clock_format") == "12h"
                show_sec = True if self.prefs is None else bool(self.prefs.desktop.get("show_seconds", True))
                if use_12h:
                    t_fmt = "%I:%M:%S %p" if show_sec else "%I:%M %p"
                else:
                    t_fmt = "%H:%M:%S" if show_sec else "%H:%M"
                now_str = time.strftime(f"%a %b %d  •  {t_fmt}")
                self.lbl_clock.config(text=now_str)
            self._clock_after_id = self.after(1000, update)

        update()

    def destroy(self):
        self._shutting_down = True
        if hasattr(self, "overlays"):
            self.overlays.cancel_timers()
        self._destroy_session_dialog_widget()
        self._cancel_lock_poll()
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
