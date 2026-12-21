#!/usr/bin/env python3
"""
Giri Space — Pure libX11 EWMH Window Tracker
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Tracks real X11 client windows via EWMH properties (_NET_CLIENT_LIST,
_NET_ACTIVE_WINDOW, _NET_CURRENT_DESKTOP, _NET_WM_NAME, WM_NAME,
WM_CLASS, _NET_WM_WINDOW_TYPE, _NET_WM_DESKTOP, _NET_WM_PID) and
dispatches standard WM ClientMessages (activate, close, switch desktop).

Safe no-op off Linux/X11 or when DISPLAY is unset.
"""

import ctypes
import ctypes.util
import os
import sys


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


_IGNORED_WINDOW_TYPES = {
    "_NET_WM_WINDOW_TYPE_DESKTOP",
    "_NET_WM_WINDOW_TYPE_DOCK",
    "_NET_WM_WINDOW_TYPE_SPLASH",
}


class X11WindowTracker:
    """Queries and controls managed X11 windows through libX11 ctypes."""

    _CLIENT_MESSAGE = 33
    _EVENT_MASK = (1 << 20) | (1 << 19)  # SubstructureRedirectMask | SubstructureNotifyMask
    _ANY_PROPERTY_TYPE = 0
    _XA_WINDOW = 33
    _XA_CARDINAL = 6
    _XA_ATOM = 4
    _XA_STRING = 31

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

        x11.XOpenDisplay.restype = ctypes.c_void_p
        x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
        x11.XCloseDisplay.restype = ctypes.c_int
        x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
        x11.XDefaultRootWindow.restype = ctypes.c_ulong
        x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        x11.XInternAtom.restype = ctypes.c_ulong
        x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        x11.XGetAtomName.restype = ctypes.c_void_p
        x11.XGetAtomName.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x11.XFree.restype = ctypes.c_int
        x11.XFree.argtypes = [ctypes.c_void_p]
        x11.XGetWindowProperty.restype = ctypes.c_int
        x11.XGetWindowProperty.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_ulong,
            ctypes.c_long,
            ctypes.c_long,
            ctypes.c_int,
            ctypes.c_ulong,
            ctypes.POINTER(ctypes.c_ulong),
            ctypes.POINTER(ctypes.c_int),
            ctypes.POINTER(ctypes.c_ulong),
            ctypes.POINTER(ctypes.c_ulong),
            ctypes.POINTER(ctypes.c_void_p),
        ]
        x11.XSendEvent.restype = ctypes.c_int
        x11.XSendEvent.argtypes = [
            ctypes.c_void_p,
            ctypes.c_ulong,
            ctypes.c_int,
            ctypes.c_long,
            ctypes.POINTER(_XEvent),
        ]
        x11.XFlush.restype = ctypes.c_int
        x11.XFlush.argtypes = [ctypes.c_void_p]
        x11.XSync.restype = ctypes.c_int
        x11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        self._err_handler_type = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)
        x11.XSetErrorHandler.restype = ctypes.c_void_p
        x11.XSetErrorHandler.argtypes = [ctypes.c_void_p]
        self._noop_err_cb = self._err_handler_type(lambda _dpy, _ev: 0)

        self._x11 = x11
        self.available = True

    def _with_display(self, fn):
        if not self.available:
            return None
        dpy = self._x11.XOpenDisplay(None)
        if not dpy:
            return None
        # Guard against transient BadWindow when an X11 client closes between
        # _NET_CLIENT_LIST read and per-window property inspection.
        prev_handler = self._x11.XSetErrorHandler(ctypes.cast(self._noop_err_cb, ctypes.c_void_p))
        try:
            return fn(dpy)
        finally:
            try:
                self._x11.XSync(dpy, 0)
            except Exception:
                pass
            self._x11.XSetErrorHandler(prev_handler)
            self._x11.XCloseDisplay(dpy)

    def _atom(self, dpy, name):
        return self._x11.XInternAtom(dpy, name.encode("ascii"), 0)

    def _atom_name(self, dpy, atom):
        if not atom:
            return ""
        ptr = self._x11.XGetAtomName(dpy, atom)
        if not ptr:
            return ""
        try:
            val = ctypes.string_at(ptr)
            return val.decode("ascii", errors="ignore")
        finally:
            self._x11.XFree(ptr)

    def _get_prop(self, dpy, wid, prop_name, req_type=0, long_len=1024):
        atom = self._x11.XInternAtom(dpy, prop_name.encode("ascii"), 1)
        if not atom:
            return None, 0, 0
        actual_type = ctypes.c_ulong()
        actual_format = ctypes.c_int()
        nitems = ctypes.c_ulong()
        bytes_after = ctypes.c_ulong()
        prop_ptr = ctypes.c_void_p()
        rc = self._x11.XGetWindowProperty(
            dpy,
            wid,
            atom,
            0,
            long_len,
            0,
            req_type,
            ctypes.byref(actual_type),
            ctypes.byref(actual_format),
            ctypes.byref(nitems),
            ctypes.byref(bytes_after),
            ctypes.byref(prop_ptr),
        )
        if rc != 0 or not prop_ptr.value or nitems.value == 0:
            if prop_ptr.value:
                self._x11.XFree(prop_ptr)
            return None, 0, 0
        try:
            fmt = actual_format.value
            count = nitems.value
            if fmt == 32:
                arr = (ctypes.c_ulong * count).from_address(prop_ptr.value)
                data = [int(arr[i]) for i in range(count)]
            elif fmt == 8:
                data = ctypes.string_at(prop_ptr.value, count)
            else:
                data = None
            return data, fmt, actual_type.value
        finally:
            self._x11.XFree(prop_ptr)

    def _get_string_prop(self, dpy, wid, prop_name):
        data, fmt, _ = self._get_prop(dpy, wid, prop_name, req_type=0, long_len=256)
        if not data or fmt != 8:
            return ""
        return data.split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip()

    def _get_wm_class(self, dpy, wid):
        data, fmt, _ = self._get_prop(dpy, wid, "WM_CLASS", req_type=self._XA_STRING, long_len=128)
        if not data or fmt != 8:
            return "", ""
        parts = [p.decode("utf-8", errors="replace").strip() for p in data.split(b"\x00") if p]
        instance = parts[0] if len(parts) >= 1 else ""
        cls_name = parts[1] if len(parts) >= 2 else instance
        return instance, cls_name

    def _send_root_client_message(self, dpy, wid, msg_atom_name, data0=0, data1=0, data2=0):
        root = self._x11.XDefaultRootWindow(dpy)
        ev = _XEvent()
        ev.xclient.type = self._CLIENT_MESSAGE
        ev.xclient.display = dpy
        ev.xclient.window = wid
        ev.xclient.message_type = self._atom(dpy, msg_atom_name)
        ev.xclient.format = 32
        ev.xclient.l[0] = data0
        ev.xclient.l[1] = data1
        ev.xclient.l[2] = data2
        ev.xclient.l[3] = 0
        ev.xclient.l[4] = 0
        self._x11.XSendEvent(dpy, root, 0, self._EVENT_MASK, ctypes.byref(ev))
        self._x11.XSync(dpy, 0)

    def list_windows(self, exclude_pids=None, include_all_types=False):
        """Returns {'active_wid': int, 'current_desktop': int, 'windows': [dict, ...]}."""
        exclude_pids = set(exclude_pids or ())

        def _query(dpy):
            root = self._x11.XDefaultRootWindow(dpy)
            cur_desk_data, _, _ = self._get_prop(dpy, root, "_NET_CURRENT_DESKTOP", self._XA_CARDINAL, 1)
            cur_desktop = int(cur_desk_data[0]) if cur_desk_data else 0

            act_data, _, _ = self._get_prop(dpy, root, "_NET_ACTIVE_WINDOW", self._XA_WINDOW, 1)
            active_wid = int(act_data[0]) if act_data else 0

            clist, _, _ = self._get_prop(dpy, root, "_NET_CLIENT_LIST", self._XA_WINDOW, 1024)
            windows = []
            for wid in (clist or []):
                if wid == 0:
                    continue
                try:
                    wtype_atoms, _, _ = self._get_prop(dpy, wid, "_NET_WM_WINDOW_TYPE", self._XA_ATOM, 8)
                    wtypes = [self._atom_name(dpy, a) for a in (wtype_atoms or []) if a]
                    if not include_all_types and any(t in _IGNORED_WINDOW_TYPES for t in wtypes):
                        continue

                    pid_data, _, _ = self._get_prop(dpy, wid, "_NET_WM_PID", self._XA_CARDINAL, 1)
                    pid = int(pid_data[0]) if pid_data else 0
                    if pid and pid in exclude_pids:
                        continue

                    title = self._get_string_prop(dpy, wid, "_NET_WM_NAME")
                    if not title:
                        title = self._get_string_prop(dpy, wid, "WM_NAME")
                    instance, wm_class = self._get_wm_class(dpy, wid)

                    desk_data, _, _ = self._get_prop(dpy, wid, "_NET_WM_DESKTOP", self._XA_CARDINAL, 1)
                    desktop = int(desk_data[0]) if desk_data else 0

                    state_atoms, _, _ = self._get_prop(dpy, wid, "_NET_WM_STATE", self._XA_ATOM, 16)
                    wstates = [self._atom_name(dpy, a) for a in (state_atoms or []) if a]
                    minimized = "_NET_WM_STATE_HIDDEN" in wstates

                    windows.append(
                        {
                            "wid": wid,
                            "title": title or wm_class or f"Window 0x{wid:x}",
                            "wm_instance": instance,
                            "wm_class": wm_class,
                            "pid": pid,
                            "desktop": desktop,
                            "types": wtypes,
                            "states": wstates,
                            "minimized": minimized,
                            "active": (wid == active_wid) and (not minimized),
                        }
                    )
                except Exception:
                    continue

            return {
                "active_wid": active_wid,
                "current_desktop": cur_desktop,
                "windows": windows,
            }

        res = self._with_display(_query)
        if res is None:
            return {"active_wid": 0, "current_desktop": 0, "windows": []}
        return res

    def activate_window(self, wid):
        """Requests the WM to focus/raise the specified window (_NET_ACTIVE_WINDOW)."""
        if not wid:
            return False

        def _act(dpy):
            # source indication = 2 (pager/panel), timestamp = 0 (CurrentTime)
            self._send_root_client_message(dpy, int(wid), "_NET_ACTIVE_WINDOW", 2, 0, 0)
            return True

        return bool(self._with_display(_act))

    def minimize_window(self, wid):
        """Requests the WM to iconify/minimize the specified window (ICCCM WM_CHANGE_STATE)."""
        if not wid:
            return False

        def _min(dpy):
            # IconicState = 3 per ICCCM 4.1.4
            self._send_root_client_message(dpy, int(wid), "WM_CHANGE_STATE", 3, 0, 0)
            return True

        return bool(self._with_display(_min))

    def close_window(self, wid):
        """Requests graceful window close via EWMH _NET_CLOSE_WINDOW."""
        if not wid:
            return False

        def _close(dpy):
            self._send_root_client_message(dpy, int(wid), "_NET_CLOSE_WINDOW", 0, 2, 0)
            return True

        return bool(self._with_display(_close))

    def switch_desktop(self, desktop_index):
        """Requests EWMH workspace switch (_NET_CURRENT_DESKTOP, 0-based index)."""
        idx = max(0, int(desktop_index))

        def _switch(dpy):
            root = self._x11.XDefaultRootWindow(dpy)
            self._send_root_client_message(dpy, root, "_NET_CURRENT_DESKTOP", idx, 0, 0)
            return True

        return bool(self._with_display(_switch))
