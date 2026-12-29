#include "girisys/girisys.h"

#include <string.h>

#ifdef GIRI_HAVE_X11
#  include <X11/XKBlib.h>
#  include <X11/Xlib.h>
#endif

giri_sys_status_t giri_sys_query_a11y_xkb(giri_sys_a11y_xkb_t *out) {
#ifdef GIRI_HAVE_X11
    Display *dpy = NULL;
    XkbDescPtr xkb = NULL;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    xkb = XkbGetMap(dpy, 0, XkbUseCoreKbd);
    if (!xkb) {
        XCloseDisplay(dpy);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (XkbGetControls(dpy, XkbAllControlsMask, xkb) != Success || !xkb->ctrls) {
        XkbFreeKeyboard(xkb, 0, True);
        XCloseDisplay(dpy);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    out->available = true;
    out->sticky_keys = (xkb->ctrls->enabled_ctrls & XkbStickyKeysMask) != 0U;
    out->slow_keys = (xkb->ctrls->enabled_ctrls & XkbSlowKeysMask) != 0U;
    out->bounce_keys = (xkb->ctrls->enabled_ctrls & XkbBounceKeysMask) != 0U;
    out->mouse_keys = (xkb->ctrls->enabled_ctrls & XkbMouseKeysMask) != 0U;
    out->visual_bell = (xkb->ctrls->enabled_ctrls & XkbAudibleBellMask) == 0U;
    XkbFreeKeyboard(xkb, 0, True);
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

giri_sys_status_t giri_sys_apply_a11y_xkb(const giri_sys_a11y_xkb_t *cfg) {
#ifdef GIRI_HAVE_X11
    Display *dpy = NULL;
    unsigned int change = XkbStickyKeysMask | XkbSlowKeysMask | XkbBounceKeysMask |
                          XkbMouseKeysMask | XkbAudibleBellMask;
    unsigned int values = 0U;

    if (!cfg) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (cfg->sticky_keys) values |= XkbStickyKeysMask;
    if (cfg->slow_keys) values |= XkbSlowKeysMask;
    if (cfg->bounce_keys) values |= XkbBounceKeysMask;
    if (cfg->mouse_keys) values |= XkbMouseKeysMask;
    if (!cfg->visual_bell) values |= XkbAudibleBellMask;

    (void)XkbChangeEnabledControls(dpy, XkbUseCoreKbd, change, values);
    XSync(dpy, False);
    XCloseDisplay(dpy);
    return GIRI_SYS_OK;
#else
    (void)cfg;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}
