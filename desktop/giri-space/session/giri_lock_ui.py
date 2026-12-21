#!/usr/bin/env python3
"""
Giri Space — Circle-Free Minimal Lock Screen Backdrop Renderer (Transitional Fallback)
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Pure visual renderer generating a clean, circle-free frosted-glass PNG backdrop
for stock Debian 12 `i3lock -u -i <png>`.

NOTE:
- All decorative circles, concentric dials, halos, ticks, and ring markers
  have been permanently removed at the source.
- Preferred renderer is native C++20/Qt6 `giri-lock-ui-native`; this Python
  module remains only as a controlled fallback until native CI completes.
- SECURITY BOUNDARY: Never accepts, reads, stores, compares, or logs passwords.
"""

import argparse
import getpass
import json
import os
import sys
import tempfile
import time

try:
    from PIL import Image, ImageDraw, ImageFilter, ImageFont
except ImportError:
    print("ERROR: Pillow is required to render the Giri lock-screen backdrop.", file=sys.stderr)
    sys.exit(1)

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "../../../"))
SHELL_DIR = os.path.join(ROOT_DIR, "desktop", "giri-space", "shell")
if os.path.isdir(SHELL_DIR) and SHELL_DIR not in sys.path:
    sys.path.insert(0, SHELL_DIR)
elif os.path.isdir("/usr/share/giri-space/shell") and "/usr/share/giri-space/shell" not in sys.path:
    sys.path.insert(0, "/usr/share/giri-space/shell")

try:
    import system_status as sys_status
except Exception:
    sys_status = None

try:
    import giri_accounts
except Exception:
    giri_accounts = None

try:
    import giri_prefs
except Exception:
    giri_prefs = None

try:
    import giri_ui_tokens as ui_tokens
    PALETTE = ui_tokens.PALETTE
except Exception:
    PALETTE = {
        "midnight_canvas": "#050811",
        "panel_bg": "#0a1122",
        "panel_border": "#22365c",
        "panel_specular": "#3a5c99",
        "accent_blue": "#2563eb",
        "accent_cyan": "#00d2ff",
        "accent_soft_cyan": "#38bdf8",
        "text_primary": "#f1f5f9",
        "text_secondary": "#94a3b8",
        "text_muted": "#64748b",
        "divider": "#1a2947",
    }


def _hex_rgba(hex_color, alpha=255):
    h = str(hex_color or "#0a1122").lstrip("#")
    if len(h) != 6:
        return (10, 17, 34, alpha)
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


def _load_font(size, bold=False):
    candidates = (
        [
            "C:/Windows/Fonts/segoeuib.ttf",
            "/usr/share/fonts/truetype/inter/Inter-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        ]
        if bold
        else [
            "C:/Windows/Fonts/segoeui.ttf",
            "/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        ]
    )
    for path in candidates:
        if os.path.isfile(path):
            try:
                return ImageFont.truetype(path, max(8, int(size)))
            except Exception:
                continue
    return ImageFont.load_default()


def _detect_screen_size():
    env_w = os.environ.get("GIRI_LOCK_WIDTH", "").strip()
    env_h = os.environ.get("GIRI_LOCK_HEIGHT", "").strip()
    if env_w.isdigit() and env_h.isdigit():
        w, h = int(env_w), int(env_h)
        if 640 <= w <= 7680 and 480 <= h <= 4320:
            return w, h

    if sys.platform.startswith("linux") and os.environ.get("DISPLAY"):
        try:
            import ctypes
            import ctypes.util

            lib_name = ctypes.util.find_library("X11") or "libX11.so.6"
            x11 = ctypes.cdll.LoadLibrary(lib_name)
            x11.XOpenDisplay.restype = ctypes.c_void_p
            x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
            x11.XDefaultScreen.restype = ctypes.c_int
            x11.XDefaultScreen.argtypes = [ctypes.c_void_p]
            x11.XDisplayWidth.restype = ctypes.c_int
            x11.XDisplayWidth.argtypes = [ctypes.c_void_p, ctypes.c_int]
            x11.XDisplayHeight.restype = ctypes.c_int
            x11.XDisplayHeight.argtypes = [ctypes.c_void_p, ctypes.c_int]
            x11.XCloseDisplay.argtypes = [ctypes.c_void_p]

            dpy = x11.XOpenDisplay(None)
            if dpy:
                try:
                    scr = x11.XDefaultScreen(dpy)
                    w = int(x11.XDisplayWidth(dpy, scr))
                    h = int(x11.XDisplayHeight(dpy, scr))
                    if 640 <= w <= 7680 and 480 <= h <= 4320:
                        return w, h
                finally:
                    x11.XCloseDisplay(dpy)
        except Exception:
            pass
    return 1920, 1080


def _resolve_wallpaper():
    for cfg in (
        os.path.expanduser("~/.config/giri/wallpaper.json"),
        "/etc/giri-wallpaper.json",
    ):
        if os.path.isfile(cfg):
            try:
                with open(cfg, "r", encoding="utf-8") as f:
                    data = json.load(f)
                wp = str(data.get("current_wallpaper", "")).strip()
                if wp and os.path.isfile(wp):
                    return wp
                if wp:
                    base = os.path.basename(wp)
                    for d in (
                        "/usr/share/backgrounds",
                        os.path.join(ROOT_DIR, "branding", "wallpapers"),
                    ):
                        cand = os.path.join(d, base)
                        if os.path.isfile(cand):
                            return cand
            except Exception:
                pass

    for fallback in (
        "/usr/share/backgrounds/giri-os-default-dark.png",
        "/usr/share/backgrounds/giri-origin.png",
        os.path.join(ROOT_DIR, "branding", "wallpapers", "giri-os-default-dark.png"),
        os.path.join(ROOT_DIR, "branding", "wallpapers", "giri-origin.png"),
    ):
        if os.path.isfile(fallback):
            return fallback
    return None


def _resolve_accent_and_blur():
    accent = PALETTE["accent_cyan"]
    blur_pct = 55
    if giri_prefs is not None:
        try:
            pm = giri_prefs.PersonalizationManager()
            accent = pm.appearance.get("accent_color", accent)
            blur_pct = int(pm.appearance.get("blur_intensity", 55))
            if pm.appearance.get("surface_style") == "solid":
                blur_pct = 0
        except Exception:
            pass
    return accent, blur_pct


def _resolve_logo():
    for path in (
        os.path.join(SHELL_DIR, "icons", "giri-mark.png"),
        "/usr/share/giri-space/shell/icons/giri-mark.png",
        os.path.join(ROOT_DIR, "branding", "logo", "giri-os-icon.png"),
        "/usr/share/pixmaps/giri-os-icon.png",
    ):
        if os.path.isfile(path):
            return path
    return None


def _get_identity():
    uname = ""
    disp = ""
    count = 1
    if sys.platform.startswith("linux"):
        try:
            import pwd

            pw = pwd.getpwuid(os.getuid())
            uname = pw.pw_name
            disp = (pw.pw_gecos or "").split(",", 1)[0].strip() or uname
        except Exception:
            pass
        if giri_accounts is not None:
            try:
                info = giri_accounts.discover_accounts()
                if info.get("available"):
                    count = max(1, len(info.get("accounts", [])))
            except Exception:
                pass
    if not uname:
        try:
            uname = getpass.getuser().strip() or "user"
        except Exception:
            uname = "user"
    if not disp:
        disp = uname
    return disp, uname, count


def _gather_honest_status(skip_status=False):
    if skip_status or sys_status is None:
        return {"net_label": None, "battery_label": None}
    net_label = None
    try:
        net = sys_status.get_network_status()
        if net.get("available"):
            if net.get("connected"):
                kind = str(net.get("kind", "")).lower()
                if kind in ("wifi", "802-11-wireless", "wireless"):
                    net_label = "Wi-Fi Connected"
                elif kind in ("ethernet", "wired", "802-3-ethernet"):
                    net_label = "Ethernet Connected"
                elif kind in ("cellular", "gsm", "cdma", "wwan"):
                    gen = net.get("generation")
                    net_label = f"Cellular {gen}" if gen in ("5G", "4G", "3G", "2G") else "Cellular"
                else:
                    net_label = "Connected"
            else:
                net_label = "Offline"
    except Exception:
        net_label = None

    bat_label = None
    try:
        bat = sys_status.get_battery_status()
        if bat.get("available") and bat.get("percent") is not None:
            bat_label = f"{int(bat['percent'])}%"
    except Exception:
        bat_label = None

    return {"net_label": net_label, "battery_label": bat_label}


def _cover_resize(im, target_w, target_h):
    iw, ih = im.size
    if iw <= 0 or ih <= 0:
        return im.resize((target_w, target_h), Image.Resampling.BILINEAR)
    scale = max(target_w / iw, target_h / ih)
    nw, nh = max(target_w, int(round(iw * scale))), max(target_h, int(round(ih * scale)))
    resized = im.resize((nw, nh), Image.Resampling.LANCZOS)
    ox = (nw - target_w) // 2
    oy = (nh - target_h) // 2
    return resized.crop((ox, oy, ox + target_w, oy + target_h))


def _draw_centered_text(draw, cx, y, text, font_obj, fill):
    bbox = draw.textbbox((0, 0), text, font=font_obj)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    draw.text((cx - tw / 2 - bbox[0], y - bbox[1]), text, fill=fill, font=font_obj)
    return th


def compute_lock_layout(width, height):
    """Circle-free responsive frosted-glass layout matching C++20 LockLayout.hpp."""
    w = max(640, int(width))
    h = max(480, int(height))
    cx, cy = w // 2, h // 2
    compact = h < 700
    card_w = min(408, max(316, int(w * 0.28))) if not compact else min(344, w - 64)
    card_h = 256 if not compact else 212
    card_y0 = max(168 if not compact else 142, cy - card_h // 2 + (36 if not compact else 28))
    card_y1 = min(h - 46, card_y0 + card_h)
    clock_size = 78 if h >= 900 else (58 if h >= 700 else 44)
    date_size = 18 if h >= 900 else (15 if h >= 700 else 12)
    clock_gap = 138 if h >= 900 else (108 if h >= 700 else 86)
    clock_y = max(36 if not compact else 32, card_y0 - clock_gap)
    date_y = clock_y + clock_size + (12 if not compact else 8)
    badge_sz = 56 if not compact else 44
    badge_y0 = card_y0 + (32 if not compact else 24)
    name_y = badge_y0 + badge_sz + (16 if not compact else 12)
    handle_y = name_y + (24 if not compact else 19)
    prompt_h = 40 if not compact else 34
    prompt_y0 = handle_y + (34 if not compact else 28)
    prompt_y1 = prompt_y0 + prompt_h
    return {
        "w": w,
        "h": h,
        "cx": cx,
        "cy": cy,
        "compact": compact,
        "card_x0": cx - card_w // 2,
        "card_x1": cx + card_w // 2,
        "card_y0": card_y0,
        "card_y1": card_y1,
        "card_r": 22 if not compact else 18,
        "clock_size": clock_size,
        "date_size": date_size,
        "clock_y": clock_y,
        "date_y": date_y,
        "badge_sz": badge_sz,
        "badge_y0": badge_y0,
        "badge_r": 14 if not compact else 12,
        "name_y": name_y,
        "handle_y": handle_y,
        "prompt_x0": cx - card_w // 2 + (32 if not compact else 24),
        "prompt_x1": cx + card_w // 2 - (32 if not compact else 24),
        "prompt_y0": prompt_y0,
        "prompt_y1": prompt_y1,
        "hint_y": prompt_y0 + (prompt_h // 2) - (7 if not compact else 6),
        "sec_y": card_y1 - (26 if not compact else 20),
    }


def render_lock_backdrop(
    width=1920,
    height=1080,
    wallpaper_path=None,
    user_name=None,
    username=None,
    account_count=None,
    time_str=None,
    date_str=None,
    status=None,
    accent_color=None,
    blur_pct=None,
    privacy_note=True,
):
    """Renders a clean, circle-free Giri OS frosted-glass lock backdrop as an RGB PIL Image."""
    layout = compute_lock_layout(width, height)
    w, h = layout["w"], layout["h"]
    cx = layout["cx"]
    compact = layout["compact"]

    cfg_accent, cfg_blur = _resolve_accent_and_blur()
    accent_hex = accent_color or cfg_accent
    eff_blur = cfg_blur if blur_pct is None else max(0, min(100, int(blur_pct)))

    wp = wallpaper_path if (wallpaper_path and os.path.isfile(wallpaper_path)) else _resolve_wallpaper()
    if wp:
        try:
            base = _cover_resize(Image.open(wp).convert("RGBA"), w, h)
        except Exception:
            base = Image.new("RGBA", (w, h), _hex_rgba(PALETTE["midnight_canvas"], 255))
    else:
        base = Image.new("RGBA", (w, h), _hex_rgba(PALETTE["midnight_canvas"], 255))

    blur_r = int(round((22 if w >= 1280 else 14) * (eff_blur / 60.0))) if eff_blur > 0 else 0
    blurred = base.filter(ImageFilter.GaussianBlur(radius=blur_r)) if blur_r > 0 else base
    # Calm midnight-navy atmospheric veil (zero circular blobs/halos)
    composed = Image.alpha_composite(blurred, Image.new("RGBA", (w, h), _hex_rgba(PALETTE["midnight_canvas"], 118)))

    # 2x supersampled architectural frosted glass card — strictly rounded-rectangle geometry (ZERO circles)
    x0, y0, x1, y1 = layout["card_x0"], layout["card_y0"], layout["card_x1"], layout["card_y1"]
    cr = layout["card_r"]
    scale = 2
    cw, ch = x1 - x0, y1 - y0
    pad = 10

    shadow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    sd.rounded_rectangle([x0 - 2, y0 + 12, x1 + 2, y1 + 16], radius=cr + 4, fill=(0, 0, 0, 120))
    shadow = shadow.filter(ImageFilter.GaussianBlur(radius=22))
    composed = Image.alpha_composite(composed, shadow)

    card_hi = Image.new("RGBA", ((cw + pad * 2) * scale, (ch + pad * 2) * scale), (0, 0, 0, 0))
    gd = ImageDraw.Draw(card_hi)
    ox, oy = pad * scale, pad * scale
    gd.rounded_rectangle(
        [ox, oy, ox + cw * scale - 1, oy + ch * scale - 1],
        radius=cr * scale,
        fill=_hex_rgba(PALETTE["panel_bg"], 192),
        outline=_hex_rgba(PALETTE["panel_border"], 225),
        width=scale,
    )
    # Subtle top specular edge sheen
    gd.line(
        [ox + cr * scale, oy + scale, ox + (cw - cr) * scale, oy + scale],
        fill=_hex_rgba(accent_hex, 130),
        width=scale,
    )

    # Rounded-square user identity badge (replaces circular avatar ring completely)
    bsz = layout["badge_sz"] * scale
    br = layout["badge_r"] * scale
    rcx = (cx - x0 + pad) * scale
    bx0 = rcx - bsz // 2
    by0 = (layout["badge_y0"] - y0 + pad) * scale
    gd.rounded_rectangle(
        [bx0, by0, bx0 + bsz, by0 + bsz],
        radius=br,
        fill=_hex_rgba("#12274a", 242),
        outline=_hex_rgba(accent_hex, 185),
        width=3,
    )

    # Integrated rectangular password prompt field
    px0 = (layout["prompt_x0"] - x0 + pad) * scale
    px1 = (layout["prompt_x1"] - x0 + pad) * scale
    py0 = (layout["prompt_y0"] - y0 + pad) * scale
    py1 = (layout["prompt_y1"] - y0 + pad) * scale
    gd.rounded_rectangle(
        [px0, py0, px1, py1],
        radius=12 * scale,
        fill=_hex_rgba("#0d1629", 224),
        outline=_hex_rgba("#27406e", 220),
        width=scale,
    )
    # Subtle bottom accent line inside prompt field
    gd.line(
        [px0 + 18 * scale, py1 - scale, px1 - 18 * scale, py1 - scale],
        fill=_hex_rgba(accent_hex, 140),
        width=scale,
    )

    card_aa = card_hi.resize((cw + pad * 2, ch + pad * 2), Image.Resampling.LANCZOS)
    composed.alpha_composite(card_aa, (x0 - pad, y0 - pad))

    # Crisp typography & official Giri OS mark
    draw = ImageDraw.Draw(composed)
    pad_x = 28 if not compact else 18
    top_y = 22 if not compact else 14
    logo_path = _resolve_logo()
    brand_x = pad_x
    if logo_path:
        try:
            lg = Image.open(logo_path).convert("RGBA")
            l_sz = 20 if not compact else 16
            lg = lg.resize((l_sz, l_sz), Image.Resampling.LANCZOS)
            composed.alpha_composite(lg, (pad_x, top_y))
            brand_x = pad_x + l_sz + 8
        except Exception:
            pass
    f_brand = _load_font(13 if not compact else 11, bold=True)
    draw.text((brand_x, top_y + 1), "Giri OS", fill=_hex_rgba(PALETTE["text_primary"], 235), font=f_brand)

    st = status if status is not None else {"net_label": None, "battery_label": None}
    parts = [p for p in (st.get("net_label"), st.get("battery_label")) if p]
    if parts:
        f_st = _load_font(12 if not compact else 10, bold=False)
        st_txt = "  •  ".join(parts)
        bb = draw.textbbox((0, 0), st_txt, font=f_st)
        draw.text((w - pad_x - (bb[2] - bb[0]), top_y + 2), st_txt, fill=_hex_rgba(PALETTE["text_secondary"], 225), font=f_st)

    now_t = time_str if time_str is not None else time.strftime("%H:%M")
    now_d = date_str if date_str is not None else time.strftime("%A, %B %d")
    f_clock = _load_font(layout["clock_size"], bold=True)
    f_date = _load_font(layout["date_size"], bold=False)
    _draw_centered_text(draw, cx, layout["clock_y"], now_t, f_clock, _hex_rgba(PALETTE["text_primary"], 248))
    _draw_centered_text(draw, cx, layout["date_y"], now_d, f_date, _hex_rgba(PALETTE["text_secondary"], 230))

    real_disp, real_uname, real_count = _get_identity()
    disp = (user_name if user_name is not None else real_disp).strip() or "User"
    handle = (username if username is not None else real_uname).strip() or "user"
    acount = real_count if account_count is None else max(1, int(account_count))

    b_sz_1x = layout["badge_sz"]
    b_cy = layout["badge_y0"] + b_sz_1x // 2
    f_init = _load_font(int(b_sz_1x * 0.44), bold=True)
    ib = draw.textbbox((0, 0), disp[:1].upper(), font=f_init)
    draw.text(
        (cx - (ib[2] - ib[0]) / 2 - ib[0], b_cy - (ib[3] - ib[1]) / 2 - ib[1] - 1),
        disp[:1].upper(),
        fill=_hex_rgba(PALETTE["text_primary"], 248),
        font=f_init,
    )
    f_name = _load_font(17 if not compact else 14, bold=True)
    f_handle = _load_font(10 if not compact else 9, bold=False)
    _draw_centered_text(draw, cx, layout["name_y"], disp[:28], f_name, _hex_rgba(PALETTE["text_primary"], 248))
    _draw_centered_text(draw, cx, layout["handle_y"], f"@{handle}", f_handle, _hex_rgba(PALETTE["text_muted"], 220))

    f_hint = _load_font(11 if not compact else 10, bold=False)
    f_sec = _load_font(10 if not compact else 9, bold=False)
    _draw_centered_text(
        draw,
        cx,
        layout["hint_y"],
        "Type password and press Enter",
        f_hint,
        _hex_rgba(PALETTE["text_secondary"], 235),
    )
    sec_txt = "Protected by PAM  •  i3lock"
    if acount > 1:
        sec_txt += "  •  Switch user after unlock"
    _draw_centered_text(draw, cx, layout["sec_y"], sec_txt, f_sec, _hex_rgba(PALETTE["text_muted"], 205))

    if privacy_note:
        note = "Notifications paused while locked"
        f_note = _load_font(11 if not compact else 9, bold=False)
        nb = draw.textbbox((0, 0), note, font=f_note)
        draw.text(
            (cx - (nb[2] - nb[0]) / 2, h - (32 if not compact else 24)),
            note,
            fill=_hex_rgba(PALETTE["text_muted"], 185),
            font=f_note,
        )

    return composed.convert("RGB")


def _write_secure_png(img, out_path=None):
    if out_path:
        parent = os.path.dirname(os.path.abspath(out_path))
        os.makedirs(parent, exist_ok=True)
        flags = os.O_WRONLY | os.O_CREAT | os.O_TRUNC
        if hasattr(os, "O_NOFOLLOW"):
            flags |= os.O_NOFOLLOW
        fd = os.open(out_path, flags, 0o600)
        with os.fdopen(fd, "wb") as f:
            img.save(f, format="PNG")
        return out_path

    runtime_dir = os.environ.get("XDG_RUNTIME_DIR", "").strip()
    target_dir = runtime_dir if (runtime_dir and os.path.isdir(runtime_dir)) else tempfile.gettempdir()
    fd, path = tempfile.mkstemp(prefix="giri-lock-bg-", suffix=".png", dir=target_dir)
    os.chmod(path, 0o600)
    with os.fdopen(fd, "wb") as f:
        img.save(f, format="PNG")
    return path


def main(argv=None):
    parser = argparse.ArgumentParser(description="Giri OS circle-free lock-screen backdrop renderer.")
    parser.add_argument("--output", "-o", default="", help="Output PNG path (mode 0600, O_NOFOLLOW).")
    parser.add_argument("--width", type=int, default=0, help="Override target width.")
    parser.add_argument("--height", type=int, default=0, help="Override target height.")
    parser.add_argument("--user", default=None, help="Override display name (preview/testing).")
    parser.add_argument("--handle", default=None, help="Override @username handle (preview/testing).")
    parser.add_argument("--account-count", type=int, default=None, help="Override account count (preview/testing).")
    parser.add_argument("--accent", default=None, help="Override accent hex color (preview/testing).")
    parser.add_argument("--time", dest="time_str", default=None, help="Override clock string (preview/testing).")
    parser.add_argument("--date", dest="date_str", default=None, help="Override date string (preview/testing).")
    parser.add_argument("--no-status", action="store_true", help="Skip live network/battery probes.")
    parser.add_argument("--verify", action="store_true", help="Verify renderer imports & circle-free layout.")
    args = parser.parse_args(argv)

    if args.verify:
        for w, h in ((1920, 1080), (1600, 900), (1366, 768), (1280, 720), (1024, 768), (800, 600)):
            lay = compute_lock_layout(w, h)
            assert lay["card_y0"] > lay["date_y"] + lay["date_size"]
            assert lay["prompt_y0"] > lay["handle_y"] + 16
            assert lay["prompt_y1"] < lay["sec_y"]
            assert lay["sec_y"] + 12 < lay["card_y1"]
        print("GIRI_LOCK_UI_OK")
        return 0

    w, h = (args.width, args.height) if (args.width >= 640 and args.height >= 480) else _detect_screen_size()
    status = _gather_honest_status(skip_status=args.no_status)
    img = render_lock_backdrop(
        width=w,
        height=h,
        user_name=args.user,
        username=args.handle,
        account_count=args.account_count,
        time_str=args.time_str,
        date_str=args.date_str,
        status=status,
        accent_color=args.accent,
    )
    out_path = _write_secure_png(img, args.output or None)
    print(out_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
