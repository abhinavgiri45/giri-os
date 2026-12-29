#include "girisys/girisys.h"
#include "giri_bounded_copy.h"

#include <string.h>

#if defined(GIRI_HAVE_X11)
#  include <X11/Xatom.h>
#  include <X11/Xlib.h>

static int wm_ignore_x11_error(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    return 0;
}

static bool wm_get_atom_list(Display *dpy, Window win, Atom prop, Atom *out_atoms, size_t max_atoms, size_t *out_count) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0UL;
    unsigned long bytes_after = 0UL;
    unsigned char *data = NULL;
    size_t i;

    *out_count = 0U;
    if (prop == None || max_atoms == 0U) {
        return false;
    }
    if (XGetWindowProperty(dpy, win, prop, 0L, (long)max_atoms, False, XA_ATOM,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) != Success || !data) {
        if (data) {
            XFree(data);
        }
        return false;
    }
    if (actual_format == 32 && nitems > 0UL) {
        size_t copy_n = nitems < max_atoms ? (size_t)nitems : max_atoms;
        const unsigned long *arr = (const unsigned long *)(const void *)data;
        for (i = 0U; i < copy_n; ++i) {
            out_atoms[i] = (Atom)arr[i];
        }
        *out_count = copy_n;
    }
    XFree(data);
    return *out_count > 0U;
}

static bool wm_get_cardinal(Display *dpy, Window win, Atom prop, unsigned long *out_val) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0UL;
    unsigned long bytes_after = 0UL;
    unsigned char *data = NULL;

    if (prop == None || !out_val) {
        return false;
    }
    if (XGetWindowProperty(dpy, win, prop, 0L, 1L, False, XA_CARDINAL,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) != Success || !data) {
        if (data) {
            XFree(data);
        }
        return false;
    }
    if (actual_format == 32 && nitems >= 1UL) {
        unsigned long tmp = 0UL;
        memcpy(&tmp, data, sizeof(tmp));
        *out_val = tmp;
        XFree(data);
        return true;
    }
    XFree(data);
    return false;
}

static void wm_get_text_prop(Display *dpy, Window win, Atom prop, Atom req_type, char *out, size_t out_sz) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0UL;
    unsigned long bytes_after = 0UL;
    unsigned char *data = NULL;

    if (!out || out_sz == 0U) {
        return;
    }
    out[0] = '\0';
    if (prop == None) {
        return;
    }
    if (XGetWindowProperty(dpy, win, prop, 0L, 256L, False, req_type,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) == Success &&
        data && actual_format == 8 && nitems > 0UL) {
        size_t n = (size_t)nitems;
        if (n >= out_sz) {
            n = out_sz - 1U;
        }
        memcpy(out, data, n);
        out[n] = '\0';
    }
    if (data) {
        XFree(data);
    }
}

static void wm_get_class_prop(Display *dpy, Window win, char *out_inst, size_t inst_sz, char *out_cls, size_t cls_sz) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0UL;
    unsigned long bytes_after = 0UL;
    unsigned char *data = NULL;

    if (out_inst && inst_sz > 0U) {
        out_inst[0] = '\0';
    }
    if (out_cls && cls_sz > 0U) {
        out_cls[0] = '\0';
    }
    if (XGetWindowProperty(dpy, win, XA_WM_CLASS, 0L, 128L, False, XA_STRING,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) == Success &&
        data && actual_format == 8 && nitems > 0UL) {
        const char *first = (const char *)data;
        size_t first_len = strnlen(first, (size_t)nitems);
        if (out_inst) {
            giri_bounded_copy(out_inst, inst_sz, first);
        }
        if (first_len + 1U < (size_t)nitems) {
            const char *second = first + first_len + 1U;
            size_t rem = (size_t)nitems - (first_len + 1U);
            if (out_cls && cls_sz > 0U) {
                size_t copy_n = strnlen(second, rem);
                if (copy_n >= cls_sz) {
                    copy_n = cls_sz - 1U;
                }
                memcpy(out_cls, second, copy_n);
                out_cls[copy_n] = '\0';
            }
        } else if (out_cls) {
            giri_bounded_copy(out_cls, cls_sz, first);
        }
    }
    if (data) {
        XFree(data);
    }
}

static giri_sys_status_t wm_send_root_msg(uint64_t wid, const char *atom_name, long d0, long d1, long d2) {
    Display *dpy;
    Window root;
    Atom msg_atom;
    XEvent ev;
    int (*old_handler)(Display *, XErrorEvent *);

    if (wid == 0ULL || !atom_name) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    old_handler = XSetErrorHandler(wm_ignore_x11_error);
    root = DefaultRootWindow(dpy);
    msg_atom = XInternAtom(dpy, atom_name, False);
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = (Window)wid;
    ev.xclient.message_type = msg_atom;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = d0;
    ev.xclient.data.l[1] = d1;
    ev.xclient.data.l[2] = d2;
    XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XSync(dpy, False);
    XSetErrorHandler(old_handler);
    XCloseDisplay(dpy);
    return GIRI_SYS_OK;
}
#endif

giri_sys_window_state_t giri_sys_classify_app_state(
    const giri_sys_window_info_t *windows,
    size_t count
) {
    bool has_non_min = false;
    size_t i;

    if (!windows || count == 0U) {
        return GIRI_WIN_CLOSED;
    }
    for (i = 0U; i < count; ++i) {
        if (!windows[i].minimized) {
            has_non_min = true;
            if (windows[i].active) {
                return GIRI_WIN_ACTIVE;
            }
        }
    }
    return has_non_min ? GIRI_WIN_RUNNING : GIRI_WIN_MINIMIZED;
}

giri_sys_status_t giri_sys_list_windows(
    giri_sys_window_info_t *out_windows,
    size_t max_windows,
    size_t *out_count,
    uint64_t *out_active_wid
) {
    if (!out_count || (max_windows > 0U && !out_windows)) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    *out_count = 0U;
    if (out_active_wid) {
        *out_active_wid = 0ULL;
    }

#if !defined(GIRI_HAVE_X11)
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    Display *dpy = XOpenDisplay(NULL);
    Window root;
    Atom prop_clist;
    Atom prop_active;
    Atom prop_wtype;
    Atom prop_state;
    Atom prop_pid;
    Atom prop_desk;
    Atom prop_net_name;
    Atom utf8_str;
    Atom a_type_desk;
    Atom a_type_dock;
    Atom a_type_splash;
    Atom a_state_hidden;
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0UL;
    unsigned long bytes_after = 0UL;
    unsigned char *data = NULL;
    Window active_win = None;
    size_t count = 0U;
    unsigned long i;
    int (*old_handler)(Display *, XErrorEvent *);

    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    old_handler = XSetErrorHandler(wm_ignore_x11_error);
    root = DefaultRootWindow(dpy);
    prop_clist = XInternAtom(dpy, "_NET_CLIENT_LIST", True);
    prop_active = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
    prop_wtype = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", True);
    prop_state = XInternAtom(dpy, "_NET_WM_STATE", True);
    prop_pid = XInternAtom(dpy, "_NET_WM_PID", True);
    prop_desk = XInternAtom(dpy, "_NET_WM_DESKTOP", True);
    prop_net_name = XInternAtom(dpy, "_NET_WM_NAME", True);
    utf8_str = XInternAtom(dpy, "UTF8_STRING", False);
    a_type_desk = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    a_type_dock = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    a_type_splash = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", False);
    a_state_hidden = XInternAtom(dpy, "_NET_WM_STATE_HIDDEN", False);

    if (prop_active != None &&
        XGetWindowProperty(dpy, root, prop_active, 0L, 1L, False, XA_WINDOW,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) == Success &&
        data && actual_format == 32 && nitems >= 1UL) {
        unsigned long tmp = 0UL;
        memcpy(&tmp, data, sizeof(tmp));
        active_win = (Window)tmp;
    }
    if (data) {
        XFree(data);
        data = NULL;
    }
    if (out_active_wid) {
        *out_active_wid = (uint64_t)active_win;
    }

    if (prop_clist != None &&
        XGetWindowProperty(dpy, root, prop_clist, 0L, 1024L, False, XA_WINDOW,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) == Success &&
        data && actual_format == 32 && nitems > 0UL) {
        const unsigned long *wids = (const unsigned long *)(const void *)data;
        for (i = 0UL; i < nitems && count < max_windows; ++i) {
            Window w = (Window)wids[i];
            Atom types[8];
            size_t type_n = 0U;
            Atom states[16];
            size_t state_n = 0U;
            bool skip = false;
            bool is_min = false;
            size_t k;
            unsigned long pid_val = 0UL;
            unsigned long desk_val = 0UL;
            giri_sys_window_info_t *info;

            if (w == None) {
                continue;
            }
            if (wm_get_atom_list(dpy, w, prop_wtype, types, 8U, &type_n)) {
                for (k = 0U; k < type_n; ++k) {
                    if (types[k] == a_type_desk || types[k] == a_type_dock || types[k] == a_type_splash) {
                        skip = true;
                        break;
                    }
                }
            }
            if (skip) {
                continue;
            }
            if (wm_get_atom_list(dpy, w, prop_state, states, 16U, &state_n)) {
                for (k = 0U; k < state_n; ++k) {
                    if (states[k] == a_state_hidden) {
                        is_min = true;
                        break;
                    }
                }
            }

            info = &out_windows[count];
            memset(info, 0, sizeof(*info));
            info->wid = (uint64_t)w;
            if (wm_get_cardinal(dpy, w, prop_pid, &pid_val)) {
                info->pid = (uint32_t)pid_val;
            }
            if (wm_get_cardinal(dpy, w, prop_desk, &desk_val)) {
                info->desktop = (uint32_t)desk_val;
            }
            wm_get_text_prop(dpy, w, prop_net_name, utf8_str, info->title, sizeof(info->title));
            if (info->title[0] == '\0') {
                wm_get_text_prop(dpy, w, XA_WM_NAME, AnyPropertyType, info->title, sizeof(info->title));
            }
            wm_get_class_prop(dpy, w, info->wm_instance, sizeof(info->wm_instance), info->wm_class, sizeof(info->wm_class));
            info->minimized = is_min;
            info->active = (w == active_win) && !is_min;
            ++count;
        }
    }
    if (data) {
        XFree(data);
    }

    XSync(dpy, False);
    XSetErrorHandler(old_handler);
    XCloseDisplay(dpy);
    *out_count = count;
    return GIRI_SYS_OK;
#endif
}

giri_sys_status_t giri_sys_activate_window(uint64_t wid) {
#if !defined(GIRI_HAVE_X11)
    (void)wid;
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    return wm_send_root_msg(wid, "_NET_ACTIVE_WINDOW", 2L, 0L, 0L);
#endif
}

giri_sys_status_t giri_sys_minimize_window(uint64_t wid) {
#if !defined(GIRI_HAVE_X11)
    (void)wid;
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    /* IconicState = 3 per ICCCM 4.1.4 */
    return wm_send_root_msg(wid, "WM_CHANGE_STATE", 3L, 0L, 0L);
#endif
}

giri_sys_status_t giri_sys_toggle_maximize_window(uint64_t wid) {
#if !defined(GIRI_HAVE_X11)
    (void)wid;
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    Display *dpy;
    Window root;
    Atom a_state;
    Atom a_vert;
    Atom a_horz;
    XEvent ev;
    int (*old_handler)(Display *, XErrorEvent *);

    if (wid == 0ULL) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    old_handler = XSetErrorHandler(wm_ignore_x11_error);
    root = DefaultRootWindow(dpy);
    a_state = XInternAtom(dpy, "_NET_WM_STATE", False);
    a_vert = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
    a_horz = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = (Window)wid;
    ev.xclient.message_type = a_state;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2L; /* _NET_WM_STATE_TOGGLE */
    ev.xclient.data.l[1] = (long)a_vert;
    ev.xclient.data.l[2] = (long)a_horz;
    ev.xclient.data.l[3] = 2L; /* source: pager/shell */
    ev.xclient.data.l[4] = 0L;
    XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XSync(dpy, False);
    XSetErrorHandler(old_handler);
    XCloseDisplay(dpy);
    return GIRI_SYS_OK;
#endif
}

giri_sys_status_t giri_sys_move_window_to_desktop(uint64_t wid, uint32_t desktop) {
#if !defined(GIRI_HAVE_X11)
    (void)wid;
    (void)desktop;
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    return wm_send_root_msg(wid, "_NET_WM_DESKTOP", (long)desktop, 2L, 0L);
#endif
}

giri_sys_status_t giri_sys_get_desktop_count(uint32_t *out_count) {
#if !defined(GIRI_HAVE_X11)
    (void)out_count;
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    Display *dpy;
    Window root;
    Atom a_num;
    unsigned long val = 0UL;
    int (*old_handler)(Display *, XErrorEvent *);

    if (!out_count) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    *out_count = 0U;
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    old_handler = XSetErrorHandler(wm_ignore_x11_error);
    root = DefaultRootWindow(dpy);
    a_num = XInternAtom(dpy, "_NET_NUMBER_OF_DESKTOPS", False);
    if (wm_get_cardinal(dpy, root, a_num, &val) && val > 0UL && val <= 64UL) {
        *out_count = (uint32_t)val;
    }
    XSync(dpy, False);
    XSetErrorHandler(old_handler);
    XCloseDisplay(dpy);
    return (*out_count > 0U) ? GIRI_SYS_OK : GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_close_window(uint64_t wid) {
#if !defined(GIRI_HAVE_X11)
    (void)wid;
    return GIRI_SYS_ERR_UNAVAILABLE;
#else
    return wm_send_root_msg(wid, "_NET_CLOSE_WINDOW", 0L, 2L, 0L);
#endif
}
