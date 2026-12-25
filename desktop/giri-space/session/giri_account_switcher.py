#!/usr/bin/env python3
"""
Giri Space — Sliding Multi-User Lock Cover & Account Switcher
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Provides an original, fluid Windows 11-inspired sliding transition from a
serene Lock Cover (hero clock/date) into a real Linux multi-user Account
Selection carousel backed strictly by `giri_accounts.py`.

SECURITY BOUNDARY:
- NEVER checks, accepts, stores, or logs passwords in Python/Tkinter.
- Current user "Lock & Unlock" invokes fail-closed `giri-lock` (`i3lock` PAM).
- Switching to another user locks the current session FIRST, then invokes
  `loginctl activate` (existing session) or `dm-tool switch-to-user` (LightDM PAM).
- Off Linux, displays honest unavailable state (never invents fake accounts).
"""

import argparse
import os
import shutil
import subprocess
import sys
import time
import tkinter as tk
from PIL import Image, ImageDraw, ImageFilter, ImageTk

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "../../../"))
SHELL_DIR = os.path.join(ROOT_DIR, "desktop", "giri-space", "shell")
for d in (SHELL_DIR, "/usr/share/giri-space/shell"):
    if os.path.isdir(d) and d not in sys.path:
        sys.path.insert(0, d)

import giri_accounts
import giri_prefs
import giri_ui_tokens as ui

try:
    import system_status as sys_status
except Exception:
    sys_status = None


def ease_out_cubic(t):
    t = max(0.0, min(1.0, float(t)))
    return 1.0 - (1.0 - t) ** 3


def compute_slide_offset(frame_idx, total_frames, start_val, end_val, reduced_motion=False):
    """Computes smooth eased transition offset (snaps immediately when reduced_motion=True)."""
    if reduced_motion or total_frames <= 1 or frame_idx >= total_frames:
        return float(end_val)
    p = ease_out_cubic(frame_idx / float(total_frames))
    return float(start_val) + (float(end_val) - float(start_val)) * p


class GiriAccountSwitcher(tk.Tk):
    """Full-screen sliding Lock Cover + Multi-User Account Selector."""

    def __init__(self, non_interactive=False, accounts_override=None, reduced_motion=None):
        super().__init__()
        self.non_interactive = non_interactive
        self.prefs = giri_prefs.PersonalizationManager()
        self.theme = ui.resolve_runtime_theme(self.prefs.appearance)
        if reduced_motion is not None:
            self.theme["reduced_motion"] = bool(reduced_motion)
        self.accent = self.theme["accent"]

        self.accounts_info = (
            accounts_override
            if accounts_override is not None
            else giri_accounts.discover_accounts()
        )
        self.accounts = list(self.accounts_info.get("accounts", []))
        self.selected_idx = 0
        self.view_mode = "cover"   # "cover" | "accounts"
        self._slide_after_id = None
        self._clock_after_id = None
        self._anim_gen = 0
        self._bg_ref = None
        self._avatar_refs = {}

        sw = max(800, int(self.winfo_screenwidth() or 1280))
        sh = max(600, int(self.winfo_screenheight() or 720))
        if self.non_interactive:
            sw, sh = 1280, 720
        self._sw, self._sh = sw, sh

        self.title("Giri Space — Account Switcher")
        self.geometry(f"{sw}x{sh}+0+0")
        self.configure(bg=ui.PALETTE["midnight_canvas"])
        self.protocol("WM_DELETE_WINDOW", self.destroy)
        if not self.non_interactive:
            try:
                self.attributes("-fullscreen", True)
            except tk.TclError:
                pass
        else:
            self.withdraw()

        self._build_backdrop()
        self._build_views()
        self._bind_keys()
        if not self.non_interactive:
            self._tick_clock()

    def _resolve_wallpaper(self):
        for p in (
            "/usr/share/backgrounds/giri-os/wallpaper_001.png",
            os.path.join(ROOT_DIR, "branding", "wallpapers", "wallpaper_001.png"),
        ):
            if os.path.isfile(p):
                return p
        return None

    def _build_backdrop(self):
        self.bg_canvas = tk.Canvas(self, width=self._sw, height=self._sh, bg=ui.PALETTE["midnight_canvas"], bd=0, highlightthickness=0)
        self.bg_canvas.place(x=0, y=0, relwidth=1.0, relheight=1.0)
        self._bg_pil = None

        wp = self._resolve_wallpaper()
        if wp:
            try:
                im = Image.open(wp).convert("RGBA")
                iw, ih = im.size
                scale = max(self._sw / iw, self._sh / ih)
                im = im.resize((int(iw * scale), int(ih * scale)), Image.Resampling.BILINEAR)
                ox, oy = (im.width - self._sw) // 2, (im.height - self._sh) // 2
                im = im.crop((ox, oy, ox + self._sw, oy + self._sh))
                im = im.filter(ImageFilter.GaussianBlur(radius=18 if self.theme["blur_intensity"] > 0 else 0))
                vig = Image.new("RGBA", (self._sw, self._sh), (5, 8, 17, 132))
                im = Image.alpha_composite(im, vig)
                self._bg_pil = im.convert("RGB")
                self._bg_ref = ImageTk.PhotoImage(self._bg_pil)
                self.bg_canvas.create_image(0, 0, image=self._bg_ref, anchor="nw")
            except Exception:
                pass

    def _sample_hex(self, x, y, fallback="#080d1a"):
        if self._bg_pil is None:
            return fallback
        cx = max(0, min(self._bg_pil.width - 1, int(x)))
        cy = max(0, min(self._bg_pil.height - 1, int(y)))
        r, g, b = self._bg_pil.getpixel((cx, cy))
        return f"#{r:02x}{g:02x}{b:02x}"

    def _build_avatar_photo(self, display_name, avatar_path=None, size=64, selected=False):
        key = (display_name, avatar_path, size, selected, self.accent)
        if key in self._avatar_refs:
            return self._avatar_refs[key]
        s = size * 2
        im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        rim = self.accent if selected else ui.PALETTE["panel_border"]
        d.rounded_rectangle([2, 2, s - 3, s - 3], radius=int(s * 0.24), fill=(20, 43, 82, 240), outline=rim, width=4)
        if avatar_path and os.path.isfile(avatar_path):
            try:
                av = Image.open(avatar_path).convert("RGBA").resize((s - 10, s - 10), Image.Resampling.LANCZOS)
                mask = Image.new("L", (s - 10, s - 10), 0)
                ImageDraw.Draw(mask).rounded_rectangle([0, 0, s - 11, s - 11], radius=int(s * 0.20), fill=255)
                im.paste(av, (5, 5), mask)
            except Exception:
                pass
        else:
            from PIL import ImageFont
            f = None
            for cand in ("C:/Windows/Fonts/segoeuib.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"):
                if os.path.isfile(cand):
                    try:
                        f = ImageFont.truetype(cand, int(s * 0.42))
                        break
                    except Exception:
                        pass
            if f is None:
                f = ImageFont.load_default()
            ch = (str(display_name or "U")[:1] or "U").upper()
            bb = d.textbbox((0, 0), ch, font=f)
            d.text(((s - (bb[2] - bb[0])) / 2 - bb[0], (s - (bb[3] - bb[1])) / 2 - bb[1] - 2), ch, fill=(241, 245, 249, 250), font=f)
        photo = ImageTk.PhotoImage(im.resize((size, size), Image.Resampling.LANCZOS))
        self._avatar_refs[key] = photo
        return photo

    def _build_views(self):
        rm = self.theme["reduced_motion"]
        # Seamless top brand + honest status text drawn directly over blurred wallpaper (no opaque bar)
        self.bg_canvas.create_text(28, 30, text="Giri OS", font=ui.font(11, "bold"), fill=ui.PALETTE["text_primary"], anchor="w")
        st_txt = self._honest_status_text()
        if st_txt:
            self.bg_canvas.create_text(self._sw - 28, 30, text=st_txt, font=ui.font(9), fill=ui.PALETTE["text_secondary"], anchor="e")

        # View 0: Seamless Lock Cover items drawn directly on bg_canvas (zero opaque band)
        cx = self._sw // 2
        self._cover_base_y = int(self._sh * 0.30)
        self._cover_clock_id = self.bg_canvas.create_text(cx, self._cover_base_y, text=time.strftime("%H:%M"), font=ui.font(68, "bold"), fill=ui.PALETTE["text_primary"], anchor="center")
        self._cover_date_id = self.bg_canvas.create_text(cx, self._cover_base_y + 66, text=time.strftime("%A, %B %d"), font=ui.font(16), fill=ui.PALETTE["text_secondary"], anchor="center")
        self._cover_hint_id = self.bg_canvas.create_text(cx, self._cover_base_y + 168, text="Press Enter to continue  •  Esc to cancel", font=ui.font(8), fill=ui.PALETTE["text_muted"], anchor="center")
        btn_bg_match = self._sample_hex(cx, self._cover_base_y + 124, ui.PALETTE["midnight_canvas"])
        self._cover_btn = ui.PillButton(
            self,
            text="Unlock or Switch Account",
            command=self.show_accounts_view,
            width=252,
            height=40,
            radius=20,
            bg_parent=btn_bg_match,
            fill=ui.PALETTE["pill_active"],
            hover_fill=ui.PALETTE["card_hover"],
            border=self.accent,
            fg=ui.PALETTE["text_primary"],
            font_spec=ui.font(10, "bold"),
            reduced_motion=rm,
        )
        self._cover_btn_win = self.bg_canvas.create_window(cx, self._cover_base_y + 124, window=self._cover_btn, anchor="center")

        # View 1: Sliding Account Selection Panel (composited over exact cropped wallpaper for zero corner artifacts)
        panel_w = min(680, self._sw - 64)
        panel_h = min(400, self._sh - 130)
        self._panel_w, self._panel_h = panel_w, panel_h
        self._panel_target_x = (self._sw - panel_w) // 2
        self._panel_target_y = max(72, (self._sh - panel_h) // 2)

        self.acct_canvas = tk.Canvas(self, width=panel_w, height=panel_h, bg=ui.PALETTE["midnight_canvas"], bd=0, highlightthickness=0)
        if self._bg_pil is not None:
            patch = self._bg_pil.crop((self._panel_target_x, self._panel_target_y, self._panel_target_x + panel_w, self._panel_target_y + panel_h)).convert("RGBA")
            ov = Image.new("RGBA", (panel_w * 2, panel_h * 2), (0, 0, 0, 0))
            od = ImageDraw.Draw(ov)
            r2 = self.theme["radius_panel"] * 2
            od.rounded_rectangle([1, 1, panel_w * 2 - 2, panel_h * 2 - 2], radius=r2, fill=(10, 17, 34, 212), outline=ui.PALETTE["panel_border"], width=2)
            od.line([r2, 2, panel_w * 2 - r2, 2], fill=(147, 197, 253, 120), width=2)
            comp = Image.alpha_composite(patch, ov.resize((panel_w, panel_h), Image.Resampling.LANCZOS)).convert("RGB")
            self._panel_bg_ref = ImageTk.PhotoImage(comp)
        else:
            self._panel_bg_ref = ui.render_rounded_rect(
                panel_w, panel_h, self.theme["radius_panel"],
                fill_hex=ui.PALETTE["panel_bg"],
                border_hex=ui.PALETTE["panel_border"],
                border_width=1,
                specular_hex=ui.PALETTE["panel_specular"],
                bg_hex=ui.PALETTE["midnight_canvas"],
            )
        self.acct_canvas.create_image(0, 0, image=self._panel_bg_ref, anchor="nw")
        self.acct_inner = tk.Frame(self.acct_canvas, bg=ui.PALETTE["panel_bg"], bd=0, highlightthickness=0)
        self.acct_canvas.create_window(28, 24, window=self.acct_inner, width=panel_w - 56, height=panel_h - 48, anchor="nw")

        tk.Label(self.acct_inner, text="Select Account", font=ui.font(16, "bold"), fg=ui.PALETTE["text_primary"], bg=ui.PALETTE["panel_bg"]).pack(anchor="w")
        tk.Label(
            self.acct_inner,
            text="Switching locks your current session first. Authentication is always handled by PAM / LightDM.",
            font=ui.font(8),
            fg=ui.PALETTE["text_secondary"],
            bg=ui.PALETTE["panel_bg"],
        ).pack(anchor="w", pady=(2, 16))

        self.carousel_frame = tk.Frame(self.acct_inner, bg=ui.PALETTE["panel_bg"], bd=0, highlightthickness=0)
        self.carousel_frame.pack(fill="x", pady=(4, 16))

        self.lbl_status = tk.Label(self.acct_inner, text="", font=ui.font(9), fg=ui.PALETTE["text_secondary"], bg=ui.PALETTE["panel_bg"])
        self.lbl_status.pack(pady=(0, 12))

        self.btn_row = tk.Frame(self.acct_inner, bg=ui.PALETTE["panel_bg"], bd=0, highlightthickness=0)
        self.btn_row.pack(side="bottom", fill="x")

        ui.PillButton(
            self.btn_row, text="← Back", command=self.show_cover_view,
            width=96, height=34, radius=10, bg_parent=ui.PALETTE["panel_bg"],
            fill=ui.PALETTE["card_bg"], hover_fill=ui.PALETTE["card_hover"],
            border=ui.PALETTE["card_border"], fg=ui.PALETTE["text_secondary"],
            font_spec=ui.font(9), reduced_motion=rm,
        ).pack(side="left")

        self.btn_primary = ui.PillButton(
            self.btn_row, text="Lock Session (PAM)", command=self.activate_selected_account,
            width=220, height=34, radius=10, bg_parent=ui.PALETTE["panel_bg"],
            fill=ui.PALETTE["pill_active"], hover_fill=ui.PALETTE["card_hover"],
            border=self.accent, fg=ui.PALETTE["text_primary"],
            font_spec=ui.font(9, "bold"), reduced_motion=rm,
        )
        self.btn_primary.pack(side="right")

        self._render_accounts()
        self.acct_canvas.place(x=self._sw + 40, y=self._panel_target_y, width=panel_w, height=panel_h)

    def _honest_status_text(self):
        if sys_status is None:
            return ""
        parts = []
        try:
            net = sys_status.get_network_status()
            if net.get("available"):
                if net.get("connected"):
                    kind = str(net.get("kind", "")).capitalize()
                    parts.append(f"{kind}: {net.get('name', 'Connected')}")
                else:
                    parts.append("Offline")
        except Exception:
            pass
        try:
            bat = sys_status.get_battery_status()
            if bat.get("available") and bat.get("percent") is not None:
                parts.append(f"Battery {bat['percent']}%")
        except Exception:
            pass
        return "  •  ".join(parts)

    def _render_accounts(self):
        for w in self.carousel_frame.winfo_children():
            w.destroy()
        rm = self.theme["reduced_motion"]
        if not self.accounts:
            reason = self.accounts_info.get("reason") or "No eligible local Linux user accounts discovered."
            tk.Label(
                self.carousel_frame,
                text=reason,
                font=ui.font(10),
                fg=ui.PALETTE["text_secondary"],
                bg=ui.PALETTE["panel_bg"],
                wraplength=self._panel_w - 120,
                justify="center",
            ).pack(pady=40)
            self.btn_primary.set_state(text="Close", active=False)
            self.lbl_status.config(text="Account switching unavailable in this environment.")
            return

        for idx, acct in enumerate(self.accounts[:4]):
            sel = idx == self.selected_idx
            card_w = min(148, max(120, (self._panel_w - 92) // max(1, min(len(self.accounts), 4))))
            card_h = 158
            c = tk.Canvas(self.carousel_frame, width=card_w, height=card_h, bg=ui.PALETTE["panel_bg"], bd=0, highlightthickness=0, cursor="hand2")
            c.pack(side="left", padx=6, expand=True)
            bg_ref = ui.render_rounded_rect(
                card_w, card_h, self.theme["radius_card"],
                fill_hex=ui.PALETTE["card_active"] if sel else ui.PALETTE["card_bg"],
                border_hex=self.accent if sel else ui.PALETTE["card_border"],
                border_width=1,
                bg_hex=ui.PALETTE["panel_bg"],
            )
            c._bg_ref = bg_ref
            c.create_image(0, 0, image=bg_ref, anchor="nw")
            av = self._build_avatar_photo(acct.get("display_name", "U"), acct.get("avatar_path"), size=58, selected=sel)
            c._av_ref = av
            c.create_image(card_w // 2, 48, image=av, anchor="center")
            c.create_text(card_w // 2, 98, text=str(acct.get("display_name", acct.get("username", "User")))[:16], font=ui.font(10, "bold"), fill=ui.PALETTE["text_primary"])
            c.create_text(card_w // 2, 118, text=f"@{acct.get('username', '')[:16]}", font=ui.font(8), fill=ui.PALETTE["text_muted"])
            if acct.get("locked") is True:
                badge, bcol = "Locked", ui.PALETTE["danger"]
            elif acct.get("is_current"):
                badge, bcol = "Current session", self.accent
            elif acct.get("session_count", 0) > 0:
                badge, bcol = f"{acct['session_count']} active", ui.PALETTE["success"]
            else:
                badge, bcol = "Sign in", ui.PALETTE["text_secondary"]
            c.create_text(card_w // 2, 138, text=badge, font=ui.font(7, "bold"), fill=bcol)
            c.bind("<ButtonRelease-1>", lambda _e, i=idx: self.select_account(i))

        self._update_primary_button()

    def _update_primary_button(self):
        if not self.accounts:
            return
        acct = self.accounts[self.selected_idx]
        if acct.get("locked") is True:
            self.btn_primary.set_state(text="Account Locked", active=False)
            self.lbl_status.config(text=f"@{acct['username']} is locked or disabled by system policy.")
        elif acct.get("is_current"):
            self.btn_primary.set_state(text="Lock & Authenticate (PAM)", active=True)
            self.lbl_status.config(text="Uses stock Debian 12 i3lock + PAM authentication.")
        else:
            self.btn_primary.set_state(text=f"Switch to @{acct['username']}", active=True)
            self.lbl_status.config(text="Locks current session first, then opens PAM sign-in.")

    def select_account(self, index):
        if not self.accounts:
            return
        self.selected_idx = max(0, min(len(self.accounts) - 1, int(index)))
        self._render_accounts()

    def _cancel_slide(self):
        if self._slide_after_id is not None:
            try:
                self.after_cancel(self._slide_after_id)
            except Exception:
                pass
            self._slide_after_id = None

    def _animate_slide(self, showing_accounts):
        self._cancel_slide()
        self._anim_gen += 1
        gen = self._anim_gen
        rm = self.theme["reduced_motion"] or self.non_interactive
        cx = self._sw // 2
        cover_y0 = self._cover_base_y
        cover_target = -240 if showing_accounts else cover_y0
        cover_start = cover_y0 if showing_accounts else -240
        panel_target = self._panel_target_x if showing_accounts else (self._sw + 40)
        panel_start = (self._sw + 40) if showing_accounts else self._panel_target_x
        total_steps = 1 if rm else 12

        def _step(i):
            if gen != self._anim_gen or not self.winfo_exists():
                return
            cy = int(round(compute_slide_offset(i, total_steps, cover_start, cover_target, reduced_motion=rm)))
            px = int(round(compute_slide_offset(i, total_steps, panel_start, panel_target, reduced_motion=rm)))
            self.bg_canvas.coords(self._cover_clock_id, cx, cy)
            self.bg_canvas.coords(self._cover_date_id, cx, cy + 66)
            self.bg_canvas.coords(self._cover_btn_win, cx, cy + 124)
            self.bg_canvas.coords(self._cover_hint_id, cx, cy + 168)
            self.acct_canvas.place_configure(x=px)
            if i < total_steps:
                self._slide_after_id = self.after(16, lambda: _step(i + 1))
            else:
                self._slide_after_id = None

        _step(1 if rm else 0)

    def show_accounts_view(self):
        self.view_mode = "accounts"
        self._animate_slide(showing_accounts=True)

    def show_cover_view(self):
        self.view_mode = "cover"
        self._animate_slide(showing_accounts=False)

    def _invoke_giri_lock(self):
        for cand in (
            shutil.which("giri-lock"),
            os.path.join(SCRIPT_DIR, "giri-lock"),
            "/usr/share/giri-space/session/giri-lock",
        ):
            if cand and os.path.isfile(cand) and os.access(cand, os.X_OK):
                proc = subprocess.Popen([cand], shell=False)
                # Fail closed if giri-lock exits immediately with an error
                for _ in range(7):
                    rc = proc.poll()
                    if rc is not None:
                        if rc == 0:
                            return True
                        raise RuntimeError(f"giri-lock exited with status {rc}")
                    time.sleep(0.05)
                return True
        raise FileNotFoundError("giri-lock not installed")

    def activate_selected_account(self):
        if not self.accounts:
            self.destroy()
            return
        acct = self.accounts[self.selected_idx]
        if acct.get("locked") is True:
            self.lbl_status.config(text=f"Cannot switch: @{acct['username']} is locked.")
            return
        if acct.get("is_current"):
            try:
                self._invoke_giri_lock()
                self.destroy()
            except Exception as exc:
                self.lbl_status.config(text=f"Lock unavailable: {exc}")
            return
        ok, msg = giri_accounts.switch_to_account(
            acct["username"],
            lock_current_fn=self._invoke_giri_lock,
            accounts_snapshot=self.accounts_info,
        )
        self.lbl_status.config(text=msg)
        if ok:
            self.destroy()

    def _bind_keys(self):
        self.bind("<Escape>", lambda _e: self.destroy())
        self.bind("<Return>", lambda _e: self.show_accounts_view() if self.view_mode == "cover" else self.activate_selected_account())
        self.bind("<Left>", lambda _e: self.select_account(self.selected_idx - 1) if self.view_mode == "accounts" else None)
        self.bind("<Right>", lambda _e: self.select_account(self.selected_idx + 1) if self.view_mode == "accounts" else None)

    def _tick_clock(self):
        if not self.winfo_exists():
            return
        fmt = "%I:%M" if self.prefs.desktop.get("clock_format") == "12h" else "%H:%M"
        self.bg_canvas.itemconfigure(self._cover_clock_id, text=time.strftime(fmt))
        self.bg_canvas.itemconfigure(self._cover_date_id, text=time.strftime("%A, %B %d"))
        self._clock_after_id = self.after(1000, self._tick_clock)

    def destroy(self):
        self._cancel_slide()
        if self._clock_after_id is not None:
            try:
                self.after_cancel(self._clock_after_id)
            except Exception:
                pass
            self._clock_after_id = None
        super().destroy()


def main(argv=None):
    parser = argparse.ArgumentParser(description="Giri OS Sliding Multi-User Account Switcher")
    parser.add_argument("--verify", action="store_true", help="Verify imports, easing, and headless init.")
    args = parser.parse_args(argv)
    if args.verify:
        assert abs(compute_slide_offset(0, 10, 0, 100) - 0.0) < 1e-6
        assert abs(compute_slide_offset(10, 10, 0, 100) - 100.0) < 1e-6
        assert abs(compute_slide_offset(3, 10, 0, 100, reduced_motion=True) - 100.0) < 1e-6
        app = GiriAccountSwitcher(non_interactive=True)
        app.show_accounts_view()
        app.show_cover_view()
        app.destroy()
        print("GIRI_ACCOUNT_SWITCHER_OK")
        return 0
    app = GiriAccountSwitcher()
    app.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
