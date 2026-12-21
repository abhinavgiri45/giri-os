#!/usr/bin/env python3
"""
Giri Space — Shared Visual Design Tokens & Anti-Aliased Glass UI Primitives
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Single source of truth for Giri Space shell colors, spacing, radii, typography,
icon sizes, transition durations, and crisp 2x-supersampled Pillow/Canvas widgets
harmonized with native GiriGlassKit (GlassTokens.hpp).

Zero external dependencies beyond tkinter and Pillow.
"""

import sys
import tkinter as tk
import tkinter.font as tkfont
from PIL import Image, ImageDraw, ImageTk

# =============================================================================
# Design Tokens (aligned with native/cpp/giri-glass/include/giriglass/GlassTokens.hpp)
# =============================================================================
PALETTE = {
    "midnight_canvas": "#050811",
    "topbar_bg": "#080d1a",
    "topbar_border": "#192642",
    "dock_bg": "#0b1326",
    "dock_border": "#21365e",
    "dock_specular": "#35558f",
    "panel_bg": "#0a1122",
    "panel_border": "#22365c",
    "panel_specular": "#3a5c99",
    "card_bg": "#101a30",
    "card_hover": "#162442",
    "card_active": "#19305c",
    "card_border": "#1e2f52",
    "card_active_border": "#00d2ff",
    "pill_bg": "#111b33",
    "pill_hover": "#19294d",
    "pill_active": "#1a3363",
    "input_bg": "#0d1629",
    "input_border": "#21345a",
    "input_focus": "#00d2ff",
    "accent_blue": "#2563eb",
    "accent_blue_hover": "#3b82f6",
    "accent_cyan": "#00d2ff",
    "accent_soft_cyan": "#38bdf8",
    "text_primary": "#f1f5f9",
    "text_secondary": "#94a3b8",
    "text_muted": "#64748b",
    "divider": "#1a2947",
    "success": "#22c55e",
    "warning": "#f59e0b",
    "danger": "#f87171",
    "danger_bg": "#241320",
    "danger_hover": "#36182c",
    "light_surface": "#e2e8f0",
    "light_text": "#0f172a",
    "track_off": "#192642",
    "thumb_off": "#94a3b8",
}

SPACING = {
    "xs": 4,
    "sm": 8,
    "md": 12,
    "lg": 16,
    "xl": 20,
}

RADII = {
    "panel": 18,
    "launcher": 22,
    "capsule": 32,
    "card": 12,
    "control": 10,
    "input": 14,
    "chip": 10,
    "pill": 999,
}

ICON_SIZES = {
    "topbar_logo": 18,
    "topbar_action": 15,
    "dock": 26,
    "dock_hover": 30,
    "launcher_row": 20,
    "qs_icon": 16,
}

METRICS = {
    "topbar_h": 40,
    "dock_w": 508,
    "dock_h": 64,
    "dock_bottom_margin": 14,
    "launcher_w": 640,
    "launcher_h": 460,
    "qs_w": 364,
    "qs_h": 532,
}

MOTION = {
    "transition_ms": 140,
    "reduced_ms": 0,
}


def resolve_runtime_theme(appearance=None):
    """Returns cohesive glass/balanced/solid surface tokens derived from validated appearance prefs.

    Preserves honest contrast and Intel HD 2000 low-power fallback ('balanced'/'solid').
    """
    cfg = appearance if isinstance(appearance, dict) else {}
    mode = str(cfg.get("theme_mode", "dark")).lower()
    if mode == "auto":
        import time as _t
        hour = _t.localtime().tm_hour
        mode = "light" if 7 <= hour < 19 else "dark"
    style = str(cfg.get("surface_style", "glass")).lower()
    corner = str(cfg.get("corner_radius", "rounded")).lower()
    accent = str(cfg.get("accent_color", PALETTE["accent_cyan"])).strip()
    if len(accent) != 7 or not accent.startswith("#"):
        accent = PALETTE["accent_cyan"]
    trans = max(0, min(100, int(cfg.get("transparency_intensity", 72))))
    blur = max(0, min(100, int(cfg.get("blur_intensity", 55))))
    if style == "solid":
        trans, blur = 0, 0
    elif style == "balanced":
        blur = min(blur, 25)
        trans = min(trans, 40)

    r_scale = {"sharp": 0.45, "rounded": 1.0, "pill": 1.3}.get(corner, 1.0)
    if mode == "light":
        bg = "#eef2f7"
        panel = "#f8fafc"
        card = "#e2e8f0"
        border = "#cbd5e1"
        text_p = "#0f172a"
        text_s = "#475569"
    else:
        bg = PALETTE["midnight_canvas"]
        panel = PALETTE["panel_bg"]
        card = PALETTE["card_bg"]
        border = PALETTE["panel_border"]
        text_p = PALETTE["text_primary"]
        text_s = PALETTE["text_secondary"]

    return {
        "mode": mode,
        "surface_style": style,
        "accent": accent,
        "transparency_intensity": trans,
        "blur_intensity": blur,
        "dock_opacity": round(max(0.76, min(1.0, 1.0 - (trans * 0.0022))), 2),
        "panel_opacity": round(max(0.80, min(1.0, 1.0 - (trans * 0.0018))), 2),
        "radius_panel": max(6, int(round(RADII["panel"] * r_scale))),
        "radius_launcher": max(6, int(round(RADII["launcher"] * r_scale))),
        "radius_card": max(4, int(round(RADII["card"] * r_scale))),
        "radius_control": max(4, int(round(RADII["control"] * r_scale))),
        "bg": bg,
        "panel": panel,
        "card": card,
        "border": border,
        "text_primary": text_p,
        "text_secondary": text_s,
        "reduced_motion": bool(cfg.get("reduced_motion", False)),
    }


def pick_font_family():
    """Returns best installed clean sans-serif family for current platform."""
    if sys.platform.startswith("win"):
        return "Segoe UI"
    return "Inter"


FONT_FAMILY = pick_font_family()


def font(size, weight="normal"):
    return (FONT_FAMILY, size, weight)


def _hex_to_rgba(hex_color, alpha=255):
    h = hex_color.lstrip("#")
    if len(h) != 6:
        return (10, 16, 32, alpha)
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


# =============================================================================
# 2x Supersampled Anti-Aliased Surface Renderer (Pillow RGBA)
# =============================================================================
def render_rounded_rect(
    width,
    height,
    radius,
    fill_hex,
    border_hex=None,
    border_width=1,
    specular_hex=None,
    bg_hex=None,
    alpha=255,
    scale=2,
    edge_pad=0,
):
    """Renders a crisp anti-aliased rounded rectangle as an ImageTk.PhotoImage."""
    w = max(2, int(width))
    h = max(2, int(height))
    sw, sh = w * scale, h * scale
    ep = max(0, int(edge_pad) * scale)
    bw = max(0, int(border_width) * scale)
    r = max(0, min(int(radius) * scale, min(sw - 2 * ep, sh - 2 * ep) // 2 - 1))

    base_col = _hex_to_rgba(bg_hex, 255) if bg_hex else (0, 0, 0, 0)
    im = Image.new("RGBA", (sw, sh), base_col)
    draw = ImageDraw.Draw(im)

    fill_rgba = _hex_to_rgba(fill_hex, alpha)
    outline_rgba = _hex_to_rgba(border_hex, 255) if (border_hex and bw > 0) else None
    inset = ep + max(0, bw // 2)
    draw.rounded_rectangle(
        [inset, inset, sw - 1 - inset, sh - 1 - inset],
        radius=r,
        fill=fill_rgba,
        outline=outline_rgba,
        width=bw,
    )

    # Subtle top specular inner sheen matching GiriGlassKit surfaces
    if specular_hex and w >= 40 and h >= 20:
        spec_rgba = _hex_to_rgba(specular_hex, 130)
        pad_x = max(r + bw + 4, 14 * scale)
        y_line = inset + max(bw, scale)
        if sw - pad_x > pad_x:
            draw.line([pad_x, y_line, sw - pad_x, y_line], fill=spec_rgba, width=max(1, scale // 2))

    out = im.resize((w, h), Image.Resampling.LANCZOS)
    return ImageTk.PhotoImage(out)


def render_search_icon(size=16, color_hex=None):
    """Draws a crisp anti-aliased magnifying glass icon."""
    col = _hex_to_rgba(color_hex or PALETTE["text_secondary"], 255)
    s = size * 4
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    w = max(2, s // 10)
    d.ellipse([s * 0.14, s * 0.14, s * 0.68, s * 0.68], outline=col, width=w)
    d.line([s * 0.60, s * 0.60, s * 0.88, s * 0.88], fill=col, width=w)
    return ImageTk.PhotoImage(im.resize((size, size), Image.Resampling.LANCZOS))


def render_category_dot_icon(category, size=20):
    """Draws a clean rounded badge icon for a Launcher XDG application entry."""
    color_map = {
        "System": ("#153052", "#38bdf8"),
        "Dev": ("#17324f", "#00d2ff"),
        "Media": ("#192b59", "#60a5fa"),
        "Settings": ("#1e293b", "#cbd5e1"),
        "Office": ("#133042", "#2dd4bf"),
        "Other": ("#162238", "#94a3b8"),
    }
    bg_hex, fg_hex = color_map.get(category, color_map["Other"])
    s = size * 4
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([2, 2, s - 3, s - 3], radius=s // 4, fill=_hex_to_rgba(bg_hex, 255), outline=_hex_to_rgba(fg_hex, 120), width=3)
    cx, cy = s // 2, s // 2
    r = s // 6
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=_hex_to_rgba(fg_hex, 240))
    return ImageTk.PhotoImage(im.resize((size, size), Image.Resampling.LANCZOS))


def render_app_monogram_icon(app_name, category="Other", size=34):
    """Renders a sleek rounded squircle monogram badge for XDG apps without bundled PNG icons."""
    from PIL import ImageFont

    color_map = {
        "System": ("#122e54", "#38bdf8", "#00d2ff"),
        "Dev": ("#102c4f", "#00d2ff", "#2563eb"),
        "Media": ("#192b59", "#60a5fa", "#38bdf8"),
        "Settings": ("#1c273b", "#cbd5e1", "#64748b"),
        "Office": ("#123142", "#2dd4bf", "#38bdf8"),
        "Other": ("#172540", "#94a3b8", "#38bdf8"),
    }
    bg_hex, fg_hex, rim_hex = color_map.get(category, color_map["Other"])
    s = size * 4
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle(
        [4, 4, s - 5, s - 5],
        radius=s // 4,
        fill=_hex_to_rgba(bg_hex, 255),
        outline=_hex_to_rgba(rim_hex, 150),
        width=4,
    )
    # Subtle inner specular arc along top edge
    d.line([s // 4, 10, s - s // 4, 10], fill=_hex_to_rgba("#ffffff", 55), width=3)

    letter = (str(app_name or "A").strip()[:1] or "A").upper()
    font_obj = None
    for candidate in (
        "C:/Windows/Fonts/segoeuib.ttf",
        "/usr/share/fonts/truetype/inter/Inter-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    ):
        try:
            font_obj = ImageFont.truetype(candidate, int(s * 0.46))
            break
        except Exception:
            continue
    if font_obj is None:
        font_obj = ImageFont.load_default()
    bbox = d.textbbox((0, 0), letter, font=font_obj)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    d.text(((s - tw) / 2 - bbox[0], (s - th) / 2 - bbox[1] - s * 0.02), letter, fill=_hex_to_rgba(fg_hex, 255), font=font_obj)
    return ImageTk.PhotoImage(im.resize((size, size), Image.Resampling.LANCZOS))


def build_xbm_rounded_mask(width, height, radius):
    """Generates LSB-first 1-bit XBM mask bytes for X11 XShapeCombineMask rounded windows."""
    w = max(2, int(width))
    h = max(2, int(height))
    r = max(0, min(int(radius), min(w, h) // 2))
    im = Image.new("1", (w, h), 0)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=r, fill=1)
    row_bytes = (w + 7) // 8
    px = im.load()
    out = bytearray(row_bytes * h)
    for y in range(h):
        base = y * row_bytes
        for x in range(w):
            if px[x, y]:
                out[base + (x >> 3)] |= 1 << (x & 7)
    return bytes(out), w, h


# =============================================================================
# Lucide-Style Anti-Aliased Topbar System Indicator Icons (4x Supersampled)
# =============================================================================
def _new_icon_canvas(size):
    s = max(16, int(size) * 4)
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im), s


def _finish_icon(im, size):
    return ImageTk.PhotoImage(im.resize((int(size), int(size)), Image.Resampling.LANCZOS))


def render_bell_icon(size=16, color_hex=None, unread_count=0, paused=False):
    """Draws a crisp Lucide-style bell icon with optional genuine unread indicator or pause slash."""
    im, d, s = _new_icon_canvas(size)
    col = _hex_to_rgba(color_hex or PALETTE["text_secondary"], 255)
    lw = max(3, int(s * 0.085))
    # Bell dome & body
    d.arc([s * 0.24, s * 0.14, s * 0.76, s * 0.66], start=180, end=360, fill=col, width=lw)
    d.line([s * 0.24, s * 0.40, s * 0.20, s * 0.68], fill=col, width=lw)
    d.line([s * 0.76, s * 0.40, s * 0.80, s * 0.68], fill=col, width=lw)
    d.line([s * 0.14, s * 0.68, s * 0.86, s * 0.68], fill=col, width=lw)
    # Clapper arc
    d.arc([s * 0.40, s * 0.69, s * 0.60, s * 0.86], start=0, end=180, fill=col, width=lw)
    # Top stem
    d.ellipse([s * 0.46, s * 0.09, s * 0.54, s * 0.17], fill=col)

    if paused:
        slash_col = _hex_to_rgba(PALETTE["warning"], 255)
        d.line([s * 0.16, s * 0.16, s * 0.84, s * 0.84], fill=slash_col, width=lw)
    elif int(unread_count or 0) > 0:
        dot_col = _hex_to_rgba(PALETTE["accent_cyan"], 255)
        ring_col = _hex_to_rgba(PALETTE["topbar_bg"], 255)
        d.ellipse([s * 0.62, s * 0.08, s * 0.94, s * 0.40], fill=ring_col)
        d.ellipse([s * 0.67, s * 0.13, s * 0.89, s * 0.35], fill=dot_col)
    return _finish_icon(im, size)


def render_network_icon(size=16, state="wifi", color_hex=None):
    """Draws a crisp Lucide-style network icon (wifi, ethernet, cellular, disconnected, unavailable)."""
    im, d, s = _new_icon_canvas(size)
    if color_hex is None:
        if state in ("wifi", "ethernet", "cellular"):
            color_hex = PALETTE["accent_cyan"]
        elif state == "disconnected":
            color_hex = PALETTE["text_secondary"]
        else:
            color_hex = PALETTE["text_muted"]
    col = _hex_to_rgba(color_hex, 255)
    lw = max(3, int(s * 0.085))

    if state == "ethernet":
        # Clean RJ45 / wired port frame
        d.rounded_rectangle([s * 0.16, s * 0.22, s * 0.84, s * 0.72], radius=int(s * 0.10), outline=col, width=lw)
        d.line([s * 0.34, s * 0.72, s * 0.34, s * 0.86], fill=col, width=lw)
        d.line([s * 0.66, s * 0.72, s * 0.66, s * 0.86], fill=col, width=lw)
        d.line([s * 0.22, s * 0.86, s * 0.78, s * 0.86], fill=col, width=lw)
        # Contact pins
        for px in (0.33, 0.44, 0.56, 0.67):
            d.line([s * px, s * 0.36, s * px, s * 0.50], fill=col, width=max(2, lw - 1))
    elif state == "cellular":
        # 4 ascending rounded signal bars
        bars = [(0.16, 0.62), (0.36, 0.48), (0.56, 0.34), (0.76, 0.20)]
        bw = s * 0.11
        for bx, top_y in bars:
            d.rounded_rectangle([s * bx, s * top_y, s * bx + bw, s * 0.84], radius=int(bw * 0.35), fill=col)
    else:
        # Wi-Fi arcs (shared by wifi, disconnected, unavailable)
        d.arc([s * 0.08, s * 0.22, s * 0.92, s * 1.06], start=220, end=320, fill=col, width=lw)
        d.arc([s * 0.22, s * 0.38, s * 0.78, s * 0.94], start=220, end=320, fill=col, width=lw)
        d.arc([s * 0.36, s * 0.54, s * 0.64, s * 0.82], start=215, end=325, fill=col, width=lw)
        d.ellipse([s * 0.44, s * 0.72, s * 0.56, s * 0.84], fill=col)
        if state in ("disconnected", "unavailable"):
            slash_col = _hex_to_rgba(PALETTE["text_muted"] if state == "unavailable" else PALETTE["danger"], 255)
            d.line([s * 0.16, s * 0.18, s * 0.84, s * 0.86], fill=slash_col, width=lw)
    return _finish_icon(im, size)


def render_volume_icon(size=16, state="up", color_hex=None):
    """Draws a crisp Lucide-style speaker icon (up, low, muted, unavailable)."""
    im, d, s = _new_icon_canvas(size)
    if color_hex is None:
        if state in ("up", "low"):
            color_hex = PALETTE["text_primary"]
        elif state == "muted":
            color_hex = PALETTE["warning"]
        else:
            color_hex = PALETTE["text_muted"]
    col = _hex_to_rgba(color_hex, 255)
    lw = max(3, int(s * 0.085))

    # Speaker cone silhouette
    poly = [
        (s * 0.14, s * 0.38),
        (s * 0.30, s * 0.38),
        (s * 0.48, s * 0.22),
        (s * 0.48, s * 0.78),
        (s * 0.30, s * 0.62),
        (s * 0.14, s * 0.62),
    ]
    d.polygon(poly, outline=col, fill=_hex_to_rgba(color_hex, 55))
    d.line(poly + [poly[0]], fill=col, width=max(2, lw - 1))

    if state == "up":
        d.arc([s * 0.46, s * 0.32, s * 0.72, s * 0.68], start=300, end=60, fill=col, width=lw)
        d.arc([s * 0.54, s * 0.18, s * 0.90, s * 0.82], start=305, end=55, fill=col, width=lw)
    elif state == "low":
        d.arc([s * 0.46, s * 0.32, s * 0.72, s * 0.68], start=300, end=60, fill=col, width=lw)
    else:
        # Muted / unavailable X mark
        xcol = _hex_to_rgba(PALETTE["warning"] if state == "muted" else PALETTE["text_muted"], 255)
        d.line([s * 0.60, s * 0.36, s * 0.86, s * 0.64], fill=xcol, width=lw)
        d.line([s * 0.86, s * 0.36, s * 0.60, s * 0.64], fill=xcol, width=lw)
    return _finish_icon(im, size)


class Tooltip:
    """Lightweight accessible hover tooltip respecting Reduced Motion."""

    def __init__(self, widget, text="", reduced_motion=False):
        self._widget = widget
        self._text = text
        self._reduced_motion = bool(reduced_motion)
        self._tip_win = None
        widget.bind("<Enter>", self._show, add="+")
        widget.bind("<Leave>", self._hide, add="+")
        widget.bind("<ButtonPress>", self._hide, add="+")

    def set_text(self, text):
        self._text = str(text or "")

    def _show(self, _e=None):
        if not self._text or self._tip_win is not None:
            return
        try:
            x = self._widget.winfo_rootx() + self._widget.winfo_width() // 2
            y = self._widget.winfo_rooty() + self._widget.winfo_height() + 6
            tw = tk.Toplevel(self._widget)
            tw.overrideredirect(True)
            tw.configure(bg=PALETTE["panel_border"])
            lbl = tk.Label(
                tw,
                text=self._text,
                font=font(8),
                bg=PALETTE["panel_bg"],
                fg=PALETTE["text_primary"],
                padx=8,
                pady=4,
            )
            lbl.pack(padx=1, pady=1)
            tw.update_idletasks()
            w = tw.winfo_reqwidth()
            sw = tw.winfo_screenwidth()
            tx = max(4, min(sw - w - 4, x - w // 2))
            tw.geometry(f"+{tx}+{y}")
            self._tip_win = tw
        except tk.TclError:
            self._tip_win = None

    def _hide(self, _e=None):
        tw = self._tip_win
        self._tip_win = None
        if tw is not None:
            try:
                if tw.winfo_exists():
                    tw.destroy()
            except Exception:
                pass


# =============================================================================
# Reusable Canvas Widgets (Zero Ugly Default Tk Borders)
# =============================================================================
class PillButton(tk.Canvas):
    """Crisp anti-aliased rounded pill button with hover, active & disabled states."""

    def __init__(
        self,
        parent,
        text="",
        command=None,
        width=84,
        height=28,
        radius=9,
        bg_parent=None,
        fill=None,
        hover_fill=None,
        active_fill=None,
        fg=None,
        active_fg=None,
        border=None,
        active_border=None,
        specular=None,
        font_spec=None,
        image=None,
        compound="left",
        padx=10,
        active=False,
        enabled=True,
        reduced_motion=False,
        interactive=True,
    ):
        self._bg_parent = bg_parent or parent.cget("bg")
        super().__init__(
            parent,
            width=width,
            height=height,
            bg=self._bg_parent,
            highlightthickness=0,
            bd=0,
            cursor=("hand2" if (enabled and interactive) else "arrow"),
        )
        self._width = int(width)
        self._height = int(height)
        self._radius = radius
        self._text = text
        self._command = command
        self._fill = fill or PALETTE["pill_bg"]
        self._hover_fill = hover_fill or PALETTE["pill_hover"]
        self._active_fill = active_fill or PALETTE["pill_active"]
        self._fg = fg or PALETTE["text_secondary"]
        self._active_fg = active_fg or PALETTE["accent_cyan"]
        self._border = border
        self._active_border = active_border
        self._specular = specular
        self._font = font_spec or font(8, "normal")
        self._image = image
        self._compound = compound
        self._padx = padx
        self._active = active
        self._enabled = enabled
        self._interactive = interactive
        self._hovered = False
        self._reduced_motion = reduced_motion
        self._img_ref = None

        if self._interactive:
            self.bind("<Enter>", self._on_enter)
            self.bind("<Leave>", self._on_leave)
            self.bind("<ButtonRelease-1>", self._on_click)
        self._redraw()

    def set_state(self, text=None, active=None, enabled=None, fill=None, active_fill=None, fg=None, active_fg=None, border=None, active_border=None, font_spec=None, image=None, width=None):
        if text is not None:
            self._text = text
        if width is not None:
            self._width = int(width)
            self.configure(width=self._width)
        if active is not None:
            self._active = bool(active)
        if enabled is not None:
            self._enabled = bool(enabled)
            self.configure(cursor="hand2" if (self._enabled and self._interactive) else "arrow")
        if fill is not None:
            self._fill = fill
        if active_fill is not None:
            self._active_fill = active_fill
        if fg is not None:
            self._fg = fg
        if active_fg is not None:
            self._active_fg = active_fg
        if border is not None:
            self._border = border
        if active_border is not None:
            self._active_border = active_border
        if font_spec is not None:
            self._font = font_spec
        if image is not None:
            self._image = image
        self._redraw()

    def _on_enter(self, _e=None):
        if not self._enabled or self._reduced_motion:
            return
        self._hovered = True
        self._redraw()

    def _on_leave(self, _e=None):
        if not self._hovered:
            return
        self._hovered = False
        self._redraw()

    def _on_click(self, _e=None):
        if self._enabled and callable(self._command):
            self._command()

    def _redraw(self):
        self.delete("all")
        if not self._enabled:
            cur_fill = PALETTE["input_bg"]
            cur_fg = PALETTE["text_muted"]
            cur_border = PALETTE["divider"]
        elif self._active:
            cur_fill = self._active_fill
            cur_fg = self._active_fg
            cur_border = self._active_border if self._active_border is not None else self._border
        elif self._hovered:
            cur_fill = self._hover_fill
            cur_fg = PALETTE["text_primary"]
            cur_border = self._border
        else:
            cur_fill = self._fill
            cur_fg = self._fg
            cur_border = self._border

        self._img_ref = render_rounded_rect(
            self._width,
            self._height,
            self._radius,
            fill_hex=cur_fill,
            border_hex=cur_border,
            border_width=1 if cur_border else 0,
            specular_hex=self._specular if (self._enabled and (self._active or self._hovered)) else None,
            bg_hex=self._bg_parent,
        )
        self.create_image(0, 0, image=self._img_ref, anchor="nw")

        cy = self._height // 2
        if self._image and self._text:
            try:
                iw = self._image.width()
            except Exception:
                iw = 16
            gap = 6
            try:
                tw = tkfont.Font(font=self._font).measure(self._text)
            except Exception:
                tw = len(self._text) * 6
            total_w = iw + gap + tw
            start_x = max(self._padx, (self._width - total_w) // 2)
            self.create_image(start_x + iw // 2, cy, image=self._image, anchor="center")
            self.create_text(start_x + iw + gap, cy, text=self._text, font=self._font, fill=cur_fg, anchor="w")
        elif self._image:
            self.create_image(self._width // 2, cy, image=self._image, anchor="center")
        elif self._text:
            self.create_text(self._width // 2, cy, text=self._text, font=self._font, fill=cur_fg, anchor="center")


class ToggleCard(tk.Canvas):
    """Sleek rounded Quick Settings toggle card with a real pill switch indicator."""

    def __init__(
        self,
        parent,
        title,
        subtitle="Unavailable",
        command=None,
        width=158,
        height=64,
        bg_parent=None,
        on=False,
        available=False,
        reduced_motion=False,
    ):
        self._bg_parent = bg_parent or parent.cget("bg")
        super().__init__(
            parent,
            width=width,
            height=height,
            bg=self._bg_parent,
            highlightthickness=0,
            bd=0,
            cursor="hand2" if available else "arrow",
        )
        self._width = int(width)
        self._height = int(height)
        self._title = title
        self._subtitle = subtitle
        self._command = command
        self._on = bool(on)
        self._available = bool(available)
        self._hovered = False
        self._reduced_motion = reduced_motion
        self._bg_ref = None
        self._sw_ref = None

        self.bind("<Enter>", self._on_enter)
        self.bind("<Leave>", self._on_leave)
        self.bind("<ButtonRelease-1>", self._on_click)
        self._redraw()

    def set_state(self, subtitle=None, on=None, available=None):
        if subtitle is not None:
            self._subtitle = subtitle
        if on is not None:
            self._on = bool(on)
        if available is not None:
            self._available = bool(available)
            self.configure(cursor="hand2" if self._available else "arrow")
        self._redraw()

    def _on_enter(self, _e=None):
        if not self._available or self._reduced_motion:
            return
        self._hovered = True
        self._redraw()

    def _on_leave(self, _e=None):
        if self._hovered:
            self._hovered = False
            self._redraw()

    def _on_click(self, _e=None):
        if self._available and callable(self._command):
            self._command()

    def _redraw(self):
        self.delete("all")
        if not self._available:
            fill = PALETTE["input_bg"]
            border = PALETTE["divider"]
            title_fg = PALETTE["text_muted"]
            sub_fg = PALETTE["text_muted"]
            spec = None
        elif self._on:
            fill = PALETTE["card_active"]
            border = PALETTE["accent_blue"]
            title_fg = PALETTE["text_primary"]
            sub_fg = PALETTE["accent_soft_cyan"]
            spec = PALETTE["panel_specular"]
        elif self._hovered:
            fill = PALETTE["card_hover"]
            border = PALETTE["card_border"]
            title_fg = PALETTE["text_primary"]
            sub_fg = PALETTE["text_secondary"]
            spec = PALETTE["panel_specular"]
        else:
            fill = PALETTE["card_bg"]
            border = PALETTE["card_border"]
            title_fg = PALETTE["text_primary"]
            sub_fg = PALETTE["text_secondary"]
            spec = None

        self._bg_ref = render_rounded_rect(
            self._width, self._height, RADII["card"], fill_hex=fill, border_hex=border, border_width=1, specular_hex=spec, bg_hex=self._bg_parent
        )
        self.create_image(0, 0, image=self._bg_ref, anchor="nw")

        # Mini pill switch top-right
        sw_w, sw_h = 28, 15
        sx = self._width - sw_w - 11
        sy = 12
        track_col = PALETTE["accent_blue"] if (self._available and self._on) else PALETTE["track_off"]
        self._sw_ref = render_rounded_rect(sw_w, sw_h, sw_h // 2, fill_hex=track_col, bg_hex=fill)
        self.create_image(sx, sy, image=self._sw_ref, anchor="nw")
        thumb_col = "#ffffff" if (self._available and self._on) else (PALETTE["thumb_off"] if self._available else "#3b4c6b")
        tx = (sx + sw_w - 12) if (self._available and self._on) else (sx + 3)
        self.create_oval(tx, sy + 3, tx + 9, sy + 12, fill=thumb_col, outline="")

        self.create_text(12, 20, text=self._title, font=font(9, "bold"), fill=title_fg, anchor="w")
        self.create_text(12, 40, text=self._subtitle, font=font(8, "normal"), fill=sub_fg, anchor="w")


class PillSlider(tk.Canvas):
    """Sleek rounded GiriGlassKit slider replacing chunky raw Tk Scale widgets."""

    def __init__(
        self,
        parent,
        width=310,
        height=24,
        min_val=0,
        max_val=100,
        value=0,
        available=False,
        command=None,
        bg_parent=None,
    ):
        self._bg_parent = bg_parent or parent.cget("bg")
        super().__init__(
            parent,
            width=width,
            height=height,
            bg=self._bg_parent,
            highlightthickness=0,
            bd=0,
            cursor="hand2" if available else "arrow",
        )
        self._width = int(width)
        self._height = int(height)
        self._min = float(min_val)
        self._max = float(max_val)
        self._val = float(value)
        self._available = bool(available)
        self._command = command
        self._track_ref = None
        self._fill_ref = None

        self.bind("<Button-1>", self._on_pointer)
        self.bind("<B1-Motion>", self._on_pointer)
        self._redraw()

    def set_state(self, value=None, available=None):
        if value is not None:
            self._val = max(self._min, min(self._max, float(value)))
        if available is not None:
            self._available = bool(available)
            self.configure(cursor="hand2" if self._available else "arrow")
        self._redraw()

    def _on_pointer(self, event):
        if not self._available:
            return
        pad = 9
        span = max(1.0, float(self._width - 2 * pad))
        frac = max(0.0, min(1.0, (event.x - pad) / span))
        self._val = self._min + frac * (self._max - self._min)
        self._redraw()
        if callable(self._command):
            self._command(int(round(self._val)))

    def _redraw(self):
        self.delete("all")
        pad = 9
        track_h = 6
        ty = (self._height - track_h) // 2
        tw = self._width - 2 * pad

        self._track_ref = render_rounded_rect(tw, track_h, track_h // 2, fill_hex=PALETTE["track_off"], bg_hex=self._bg_parent)
        self.create_image(pad, ty, image=self._track_ref, anchor="nw")

        if self._available:
            frac = (self._val - self._min) / max(1.0, (self._max - self._min))
            fill_w = max(8, int(round(tw * frac)))
            self._fill_ref = render_rounded_rect(fill_w, track_h, track_h // 2, fill_hex=PALETTE["accent_blue"], bg_hex=PALETTE["track_off"])
            self.create_image(pad, ty, image=self._fill_ref, anchor="nw")
            cx = pad + int(round(tw * frac))
            cy = self._height // 2
            self.create_oval(cx - 7, cy - 7, cx + 7, cy + 7, fill=PALETTE["accent_cyan"], outline="#f8fafc", width=2)
        else:
            cx = pad + 4
            cy = self._height // 2
            self.create_oval(cx - 5, cy - 5, cx + 5, cy + 5, fill="#334155", outline="#475569", width=1)
