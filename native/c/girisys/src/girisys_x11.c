#include "girisys/girisys.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef GIRI_HAVE_X11
#  include <X11/Xatom.h>
#  include <X11/Xlib.h>
#  ifdef GIRI_HAVE_XRANDR
#    include <X11/extensions/Xrandr.h>
#  endif

static int x11_ignore_error(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    return 0;
}

static bool get_cardinal_prop(Display *dpy, Window win, Atom prop, unsigned long *out_val) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0;
    unsigned long bytes_after = 0;
    unsigned char *data = NULL;
    int rc;

    if (prop == None || !out_val) {
        return false;
    }
    rc = XGetWindowProperty(dpy, win, prop, 0L, 1L, False, XA_CARDINAL,
                            &actual_type, &actual_format, &nitems, &bytes_after, &data);
    if (rc == Success && data && nitems >= 1UL && actual_format == 32) {
        unsigned long tmp = 0;
        memcpy(&tmp, data, sizeof(tmp));
        *out_val = tmp;
        XFree(data);
        return true;
    }
    if (data) {
        XFree(data);
    }
    return false;
}

static bool get_window_prop(Display *dpy, Window win, Atom prop, Window *out_win) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0;
    unsigned long bytes_after = 0;
    unsigned char *data = NULL;
    int rc;

    if (prop == None || !out_win) {
        return false;
    }
    rc = XGetWindowProperty(dpy, win, prop, 0L, 1L, False, XA_WINDOW,
                            &actual_type, &actual_format, &nitems, &bytes_after, &data);
    if (rc == Success && data && nitems >= 1UL && actual_format == 32) {
        unsigned long tmp = 0;
        memcpy(&tmp, data, sizeof(tmp));
        *out_win = (Window)tmp;
        XFree(data);
        return true;
    }
    if (data) {
        XFree(data);
    }
    return false;
}

static void get_window_title_utf8(Display *dpy, Window win, char *out, size_t out_sz) {
    Atom net_wm_name = XInternAtom(dpy, "_NET_WM_NAME", False);
    Atom utf8_str = XInternAtom(dpy, "UTF8_STRING", False);
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0;
    unsigned long bytes_after = 0;
    unsigned char *data = NULL;
    int (*old_handler)(Display *, XErrorEvent *);

    if (!out || out_sz == 0 || win == None) {
        return;
    }
    out[0] = '\0';
    old_handler = XSetErrorHandler(x11_ignore_error);

    if (net_wm_name != None && utf8_str != None &&
        XGetWindowProperty(dpy, win, net_wm_name, 0L, 256L, False, utf8_str,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) == Success &&
        data && actual_format == 8 && nitems > 0) {
        snprintf(out, out_sz, "%.*s", (int)(nitems > 255UL ? 255UL : nitems), (const char *)data);
        XFree(data);
        XSetErrorHandler(old_handler);
        return;
    }
    if (data) {
        XFree(data);
        data = NULL;
    }

    if (XGetWindowProperty(dpy, win, XA_WM_NAME, 0L, 256L, False, AnyPropertyType,
                           &actual_type, &actual_format, &nitems, &bytes_after, &data) == Success &&
        data && actual_format == 8 && nitems > 0) {
        snprintf(out, out_sz, "%.*s", (int)(nitems > 255UL ? 255UL : nitems), (const char *)data);
    }
    if (data) {
        XFree(data);
    }
    XSetErrorHandler(old_handler);
}
#endif

giri_sys_status_t giri_sys_query_display_state(giri_sys_display_state_t *out) {
#ifdef GIRI_HAVE_X11
    Display *dpy;
    int screen;
    Window root;
    char cm_atom_name[64];
    Atom cm_atom;
    Atom cur_desk_atom;
    Atom num_desk_atom;
    Atom active_win_atom;
    unsigned long cur_desk = 0;
    unsigned long num_desk = 0;
    Window active_win = None;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    out->x11_available = true;
    screen = DefaultScreen(dpy);
    root = RootWindow(dpy, screen);

    /* Genuine EWMH compositing check (_NET_WM_CM_S<screen>) */
    snprintf(cm_atom_name, sizeof(cm_atom_name), "_NET_WM_CM_S%d", screen);
    cm_atom = XInternAtom(dpy, cm_atom_name, True);
    if (cm_atom != None && XGetSelectionOwner(dpy, cm_atom) != None) {
        out->compositor_active = true;
    }

    cur_desk_atom = XInternAtom(dpy, "_NET_CURRENT_DESKTOP", True);
    if (get_cardinal_prop(dpy, root, cur_desk_atom, &cur_desk)) {
        out->current_desktop = (uint32_t)cur_desk;
    }
    num_desk_atom = XInternAtom(dpy, "_NET_NUMBER_OF_DESKTOPS", True);
    if (get_cardinal_prop(dpy, root, num_desk_atom, &num_desk)) {
        out->desktop_count = (uint32_t)num_desk;
    }

    active_win_atom = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", True);
    if (get_window_prop(dpy, root, active_win_atom, &active_win) && active_win != None) {
        get_window_title_utf8(dpy, active_win, out->active_window_title, sizeof(out->active_window_title));
    }

#  ifdef GIRI_HAVE_XRANDR
    {
        XRRScreenResources *res = XRRGetScreenResourcesCurrent(dpy, root);
        if (res) {
            RROutput primary = XRRGetOutputPrimary(dpy, root);
            int i;
            for (i = 0; i < res->noutput; ++i) {
                XRROutputInfo *oinfo = XRRGetOutputInfo(dpy, res, res->outputs[i]);
                if (!oinfo) {
                    continue;
                }
                if (oinfo->connection == RR_Connected) {
                    ++out->output_count;
                    if ((res->outputs[i] == primary || out->primary_width == 0U) && oinfo->crtc != None) {
                        XRRCrtcInfo *cinfo = XRRGetCrtcInfo(dpy, res, oinfo->crtc);
                        if (cinfo) {
                            out->primary_width = cinfo->width;
                            out->primary_height = cinfo->height;
                            if (oinfo->name) {
                                snprintf(out->primary_output, sizeof(out->primary_output), "%s", oinfo->name);
                            }
                            XRRFreeCrtcInfo(cinfo);
                        }
                    }
                }
                XRRFreeOutputInfo(oinfo);
            }
            XRRFreeScreenResources(res);
        }
    }
#  endif

    if (out->primary_width == 0U) {
        out->primary_width = (uint32_t)DisplayWidth(dpy, screen);
        out->primary_height = (uint32_t)DisplayHeight(dpy, screen);
    }

    XCloseDisplay(dpy);
    return GIRI_SYS_OK;
#else
    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_switch_workspace(uint32_t workspace_idx) {
#ifdef GIRI_HAVE_X11
    Display *dpy = XOpenDisplay(NULL);
    Window root;
    Atom msg_type;
    XEvent ev;

    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    root = DefaultRootWindow(dpy);
    msg_type = XInternAtom(dpy, "_NET_CURRENT_DESKTOP", False);
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = root;
    ev.xclient.message_type = msg_type;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = (long)workspace_idx;
    ev.xclient.data.l[1] = CurrentTime;

    XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(dpy);
    XCloseDisplay(dpy);
    return GIRI_SYS_OK;
#else
    (void)workspace_idx;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_xrandr_brightness(double factor_0_to_1) {
#if defined(GIRI_HAVE_X11) && defined(GIRI_HAVE_XRANDR)
    Display *dpy;
    Window root;
    XRRScreenResources *res;
    int i;
    bool applied = false;

    if (!isfinite(factor_0_to_1) || factor_0_to_1 < 0.1 || factor_0_to_1 > 1.0) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    root = DefaultRootWindow(dpy);
    res = XRRGetScreenResourcesCurrent(dpy, root);
    if (!res) {
        XCloseDisplay(dpy);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    for (i = 0; i < res->noutput; ++i) {
        XRROutputInfo *oinfo = XRRGetOutputInfo(dpy, res, res->outputs[i]);
        if (oinfo && oinfo->connection == RR_Connected && oinfo->crtc != None) {
            int gsize = XRRGetCrtcGammaSize(dpy, oinfo->crtc);
            if (gsize > 1) {
                XRRCrtcGamma *crtc_gamma = XRRAllocGamma(gsize);
                if (crtc_gamma) {
                    int g;
                    for (g = 0; g < gsize; ++g) {
                        double norm = (double)g / (double)(gsize - 1);
                        double scaled = norm * factor_0_to_1 * 65535.0;
                        unsigned short v;
                        if (scaled < 0.0) {
                            scaled = 0.0;
                        }
                        if (scaled > 65535.0) {
                            scaled = 65535.0;
                        }
                        v = (unsigned short)(scaled + 0.5);
                        crtc_gamma->red[g] = v;
                        crtc_gamma->green[g] = v;
                        crtc_gamma->blue[g] = v;
                    }
                    XRRSetCrtcGamma(dpy, oinfo->crtc, crtc_gamma);
                    XRRFreeGamma(crtc_gamma);
                    applied = true;
                }
            }
        }
        if (oinfo) {
            XRRFreeOutputInfo(oinfo);
        }
    }

    XRRFreeScreenResources(res);
    XFlush(dpy);
    XCloseDisplay(dpy);
    return applied ? GIRI_SYS_OK : GIRI_SYS_ERR_UNAVAILABLE;
#else
    (void)factor_0_to_1;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}
