#!/usr/bin/env python3
"""
Giri OS — M1.2-II Desktop Completion & Secure Session Regression Tests
"""

import importlib.util
import os
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SHELL_DIR = os.path.join(ROOT_DIR, "desktop", "giri-space", "shell")
LAUNCHER_DIR = os.path.join(ROOT_DIR, "desktop", "giri-space", "launcher")
SESSION_DIR = os.path.join(ROOT_DIR, "desktop", "giri-space", "session")
CC_DIR = os.path.join(ROOT_DIR, "desktop", "giri-space", "control-center")

for d in (ROOT_DIR, SHELL_DIR, LAUNCHER_DIR):
    if d not in sys.path:
        sys.path.insert(0, d)


def _load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


sys_status = _load_module("m1_2_ii_system_status", os.path.join(SHELL_DIR, "system_status.py"))
x11_windows = _load_module("m1_2_ii_x11_windows", os.path.join(SHELL_DIR, "x11_windows.py"))
quick_search = _load_module("m1_2_ii_quick_search", os.path.join(LAUNCHER_DIR, "quick_search.py"))


class TestM12IIDesktopCompletion(unittest.TestCase):
    def _read(self, rel_path):
        with open(os.path.join(ROOT_DIR, rel_path), "r", encoding="utf-8") as f:
            return f.read()

    def test_01_safe_exec_argv_parsing(self):
        self.assertEqual(sys_status.parse_exec_argv("/usr/bin/thunar %U"), ["/usr/bin/thunar"])
        self.assertEqual(sys_status.parse_exec_argv("kitty --title 'My Term' %f"), ["kitty", "--title", "My Term"])
        # Reject raw shell operator tokens
        self.assertEqual(sys_status.parse_exec_argv("kitty ; rm -rf /"), [])
        self.assertEqual(sys_status.parse_exec_argv("foo && bar"), [])
        self.assertEqual(sys_status.parse_exec_argv("foo | bar"), [])
        self.assertEqual(sys_status.parse_exec_argv(""), [])

    def test_02_xdg_desktop_discovery_filters_and_dedups(self):
        with tempfile.TemporaryDirectory() as tmp:
            valid = os.path.join(tmp, "a_valid.desktop")
            dup = os.path.join(tmp, "b_dup.desktop")
            hidden = os.path.join(tmp, "c_hidden.desktop")
            nodisplay = os.path.join(tmp, "d_nodisp.desktop")
            missing = os.path.join(tmp, "e_missing.desktop")

            exe = sys.executable.replace("\\", "/")
            with open(valid, "w", encoding="utf-8") as f:
                f.write(f"[Desktop Entry]\nType=Application\nName=TestApp\nExec={exe} %u\nCategories=Development;\nComment=Demo\n")
            with open(dup, "w", encoding="utf-8") as f:
                f.write(f"[Desktop Entry]\nType=Application\nName=TestApp\nExec={exe}\n")
            with open(hidden, "w", encoding="utf-8") as f:
                f.write(f"[Desktop Entry]\nType=Application\nName=HiddenApp\nExec={exe}\nHidden=true\n")
            with open(nodisplay, "w", encoding="utf-8") as f:
                f.write(f"[Desktop Entry]\nType=Application\nName=NoDispApp\nExec={exe}\nNoDisplay=true\n")
            with open(missing, "w", encoding="utf-8") as f:
                f.write("[Desktop Entry]\nType=Application\nName=GhostApp\nExec=definitely-nonexistent-binary-giri-xyz\n")

            found = sys_status.discover_applications(search_dirs=[tmp], check_executable=True)
            names = [a["name"] for a in found]
            self.assertEqual(names, ["TestApp"])
            self.assertEqual(found[0]["category"], "Dev")
            self.assertEqual(found[0]["argv"], [exe])

    def test_03_system_status_honest_shapes(self):
        net = sys_status.get_network_status()
        self.assertIn("available", net)
        self.assertIn("connected", net)

        aud = sys_status.get_audio_status()
        self.assertIn("available", aud)
        self.assertIn("volume", aud)

        bt = sys_status.get_bluetooth_status()
        self.assertIn("available", bt)

        bri = sys_status.get_brightness_status()
        self.assertIn("available", bri)

        bat = sys_status.get_battery_status()
        self.assertIn("available", bat)

        dnd = sys_status.get_dnd_status()
        self.assertIn("available", dnd)

    def test_04_x11_window_tracker_safe_fallback(self):
        tracker = x11_windows.X11WindowTracker()
        if not tracker.available:
            res = tracker.list_windows()
            self.assertEqual(res, {"active_wid": 0, "current_desktop": 0, "windows": []})
            self.assertFalse(tracker.activate_window(0))
            self.assertFalse(tracker.close_window(0))

    def test_05_quick_search_no_eval_and_safe_math(self):
        src = self._read("desktop/giri-space/launcher/quick_search.py")
        self.assertNotIn("eval(", src)
        self.assertNotIn("shell=True", src)
        self.assertNotIn('"xflock4"', src)
        self.assertIn('"giri-lock"', src)

        self.assertEqual(quick_search.safe_calculate("2 + 3 * 4"), "= 14")
        self.assertEqual(quick_search.safe_calculate("sqrt(16)"), "= 4")
        self.assertEqual(quick_search.safe_calculate("2^8"), "= 256")
        self.assertEqual(quick_search.safe_calculate("-5 + abs(-3)"), "= -2")
        # Dangerous / invalid inputs must return None
        self.assertIsNone(quick_search.safe_calculate("__import__('os').system('echo pwn')"))
        self.assertIsNone(quick_search.safe_calculate("open('/etc/passwd').read()"))
        self.assertIsNone(quick_search.safe_calculate("10^99999"))
        self.assertIsNone(quick_search.safe_calculate("import os"))

    def test_06_giri_lock_fail_closed_contract(self):
        lock_path = os.path.join(SESSION_DIR, "giri-lock")
        self.assertTrue(os.path.isfile(lock_path))
        src = self._read("desktop/giri-space/session/giri-lock")
        self.assertIn("i3lock", src)
        self.assertIn("flock -n", src)
        self.assertIn("--verify", src)
        self.assertIn("--from-xss", src)
        self.assertIn("Session was NOT locked", src)
        self.assertNotIn("messagebox", src)

    def test_07_giri_space_no_hardcoded_fake_state(self):
        src = self._read("desktop/giri-space/shell/giri_space.py")
        self.assertNotIn('text="CPU: 5%"', src)
        self.assertNotIn('text="RAM: 410 MB"', src)
        self.assertNotIn('self.running_apps = {"Giri Files", "Giri Control"}', src)
        self.assertNotIn('messagebox.showinfo("Session Locked"', src)
        self.assertNotIn('terminate-user', src)
        self.assertIn('terminate-session', src)
        self.assertIn('_resolve_giri_lock', src)
        self.assertIn('refresh_running_windows', src)
        self.assertIn('refresh_telemetry', src)
        self.assertIn('refresh_quick_settings', src)
        self.assertIn('self.search_entry.bind("<Down>"', src)
        self.assertIn('self.search_entry.bind("<Up>"', src)
        self.assertIn('self.search_entry.bind("<Return>"', src)
        self.assertIn('self.btn_dnd', src)

    def test_08_control_center_user_config_and_honest_hw(self):
        src = self._read("desktop/giri-space/control-center/control_center.py")
        self.assertIn("~/.config/giri/desktop-prefs.json", src)
        self.assertNotIn('Intel Core i5-2400 @ 3.10GHz', src)
        self.assertIn('"model": "Unavailable"', src)

    def test_09_openbox_rc_and_menu_security(self):
        rc_path = os.path.join(ROOT_DIR, "system", "skel", ".config", "openbox", "rc.xml")
        self.assertTrue(os.path.isfile(rc_path))
        tree = ET.parse(rc_path)
        root = tree.getroot()
        ns = {"ob": "http://openbox.org/3.4/rc"}
        names = [el.text for el in root.findall(".//ob:desktops/ob:names/ob:name", ns)]
        self.assertEqual(names, ["Space 1", "Space 2", "Space 3", "Space 4"])

        menu_src = self._read("system/skel/.config/openbox/menu.xml")
        self.assertNotIn("sudo calamares", menu_src)
        self.assertIn("pkexec calamares", menu_src)
        self.assertIn("giri-lock", menu_src)

    def test_10_dunst_picom_session_and_packages(self):
        dunstrc = self._read("system/skel/.config/dunst/dunstrc")
        self.assertNotIn("height = (0, 220)", dunstrc)
        self.assertIn("height = 220", dunstrc)

        picom_mod = self._read("system/skel/.config/picom/picom-modern.conf")
        self.assertNotIn("\"window_type = 'dock'\"", picom_mod)
        self.assertIn("name = 'Giri Top Bar'", picom_mod)
        self.assertIn("Giri Floating Dock", picom_mod)

        session_src = self._read("desktop/giri-space/session/giri-session")
        self.assertIn("polkit-gnome-authentication-agent-1", session_src)
        self.assertIn("nm-applet", session_src)
        self.assertIn("xss-lock", session_src)
        self.assertIn("cleanup_session_daemons", session_src)

        pkg_list = self._read("build/live-build/config/package-lists/giri-desktop.list.chroot")
        self.assertIn("i3lock", pkg_list)
        self.assertIn("xss-lock", pkg_list)
        self.assertIn("brightnessctl", pkg_list)
        self.assertNotIn("firefox-esr", pkg_list)

    def test_11_polish_overlay_removed_and_icons_bundled(self):
        src = self._read("desktop/giri-space/shell/giri_space.py")
        self.assertNotIn("_draw_overlay_hints", src)
        self.assertNotIn("Giri OS 0.1 Genesis", src)
        self.assertNotIn("Wallpaper: ", src)
        self.assertIn("bd=0", src)
        self.assertIn("_load_shell_icon", src)

        icons_dir = os.path.join(SHELL_DIR, "icons")
        expected = [
            "giri-mark.png",
            "files.png",
            "terminal.png",
            "editor.png",
            "images.png",
            "monitor.png",
            "settings.png",
            "power.png",
        ]
        for fname in expected:
            fpath = os.path.join(icons_dir, fname)
            self.assertTrue(os.path.isfile(fpath), f"Missing bundled icon: {fname}")
            self.assertGreater(os.path.getsize(fpath), 200)

    def test_12_polish_openbox_overlays_and_backend_signaling(self):
        rc_src = self._read("system/skel/.config/openbox/rc.xml")
        self.assertIn('title="Giri Launcher"', rc_src)
        self.assertIn('title="Giri Quick Settings"', rc_src)

        sess_src = self._read("desktop/giri-space/session/giri-session")
        self.assertIn("_GIRI_COMPOSITOR_BACKEND", sess_src)
        self.assertIn("GIRI_SESSION_BACKEND=", sess_src)

        gtm_h = self._read("native/cpp/giri-glass/include/giriglass/GlassThemeManager.hpp")
        gtm_cpp = self._read("native/cpp/giri-glass/src/GlassThemeManager.cpp")
        demo_cpp = self._read("native/cpp/giri-glass/demo/main.cpp")
        self.assertIn("enum class CompositorBackend", gtm_h)
        self.assertIn("_GIRI_COMPOSITOR_BACKEND", gtm_cpp)
        self.assertIn("CompositorBackend::XRender", gtm_cpp)
        self.assertIn("GIRI_GLASS_COMPOSITOR_BACKEND=", demo_cpp)

        # Confirm official supplied wallpapers exist and are non-empty
        for wp in (f"wallpaper_{i:03d}.png" for i in range(1, 8)):
            wp_path = os.path.join(ROOT_DIR, "branding", "wallpapers", wp)
            self.assertTrue(os.path.isfile(wp_path))
            self.assertGreater(os.path.getsize(wp_path), 100000)

    def test_13_ui_tokens_and_redesigned_shell_primitives(self):
        tokens_path = os.path.join(SHELL_DIR, "giri_ui_tokens.py")
        self.assertTrue(os.path.isfile(tokens_path))
        tokens = _load_module("m1_2_ii_giri_ui_tokens", tokens_path)
        self.assertEqual(tokens.RADII["panel"], 18)
        self.assertEqual(tokens.RADII["launcher"], 22)
        self.assertEqual(tokens.RADII["capsule"], 32)
        self.assertEqual(tokens.METRICS["topbar_h"], 40)
        self.assertEqual(tokens.METRICS["dock_w"], 508)
        self.assertEqual(tokens.METRICS["dock_h"], 64)
        self.assertEqual(tokens.METRICS["launcher_w"], 640)
        self.assertEqual(tokens.METRICS["launcher_h"], 460)
        for cls_name in ("PillButton", "ToggleCard", "PillSlider"):
            self.assertTrue(hasattr(tokens, cls_name))

        shell_src = self._read("desktop/giri-space/shell/giri_space.py")
        self.assertIn("import giri_ui_tokens as ui", shell_src)
        self.assertNotIn("tk.Scale(", shell_src)
        self.assertIn("ui.ToggleCard(", shell_src)
        self.assertIn("ui.PillSlider(", shell_src)
        self.assertIn("ui.PillButton(", shell_src)
        self.assertIn('title="Session Actions"', self._read("system/skel/.config/openbox/rc.xml"))

        dunstrc = self._read("system/skel/.config/dunst/dunstrc")
        self.assertIn("offset = 18x50", dunstrc)
        self.assertIn("height = 220", dunstrc)

        themerc = self._read("system/skel/.themes/Giri-Elegance/openbox-3/themerc")
        self.assertIn("padding.width: 8", themerc)
        self.assertIn("window.active.title.bg.color: #080D1A", themerc)
        self.assertIn("window.active.border.color: #2563EB", themerc)
        self.assertIn("#00D2FF", themerc)

    def test_14_launcher_centering_xshape_mask_and_glass_honesty(self):
        tokens = _load_module("m1_2_ii_giri_ui_tokens_shape", os.path.join(SHELL_DIR, "giri_ui_tokens.py"))
        xbm, w, h = tokens.build_xbm_rounded_mask(120, 64, 32)
        self.assertEqual((w, h), (120, 64))
        self.assertEqual(len(xbm), ((120 + 7) // 8) * 64)
        # Corner pixel (0,0) must be masked OUT (0); center pixel must be IN (1)
        self.assertEqual(xbm[0] & 1, 0)
        mid_byte = xbm[32 * ((120 + 7) // 8) + (60 >> 3)]
        self.assertNotEqual(mid_byte & (1 << (60 & 7)), 0)

        shell_src = self._read("desktop/giri-space/shell/giri_space.py")
        self.assertIn("XShapeCombineMask", shell_src)
        self.assertIn("SetWindowRgn", shell_src)
        self.assertIn("get_compositor_state", shell_src)
        self.assertIn("tk_window_argb", shell_src)
        self.assertIn("_GIRI_GLASS_NO_BLUR", shell_src)
        self.assertIn("XMoveResizeWindow", shell_src)
        self.assertIn("render_app_monogram_icon", shell_src)
        self.assertNotIn("return lw, lh, 8, self.TOPBAR_HEIGHT + 4", shell_src)

        picom_mod = self._read("system/skel/.config/picom/picom-modern.conf")
        self.assertIn("name = 'Giri Floating Dock'", picom_mod)
        self.assertIn("name = 'Giri Launcher'", picom_mod)
        self.assertIn("name = 'Giri Quick Settings'", picom_mod)
        self.assertIn("name = 'Session Actions'", picom_mod)

    def test_15_overlay_coordinator_dock_sync_and_timers(self):
        gs = _load_module("m1_2_ii_giri_space_sync", os.path.join(SHELL_DIR, "giri_space.py"))
        events = []
        coord = gs.OverlayCoordinator()
        coord.subscribe(lambda prev, cur, gen: events.append((prev, cur, gen)))
        self.assertEqual(coord.state, "idle")
        self.assertEqual(coord.transition("launcher"), ("idle", "launcher", True))
        self.assertEqual(coord.transition("launcher"), ("launcher", "launcher", False))
        self.assertEqual(coord.transition("quick_settings"), ("launcher", "quick_settings", True))
        self.assertEqual(coord.transition("session"), ("quick_settings", "session", True))
        self.assertEqual(coord.transition("idle"), ("session", "idle", True))
        self.assertEqual([e[1] for e in events], ["launcher", "quick_settings", "session", "idle"])
        self.assertEqual([e[2] for e in events], [1, 2, 3, 4])

        app = gs.GiriSpaceDesktop(profile="modern", non_interactive=True)
        try:
            self.assertEqual(app.overlays.state, "idle")
            self.assertEqual(app._dock_overlay_state, "idle")
            self.assertEqual(app.dock_dots["Giri Launch"]._app_state, "closed")
            self.assertFalse(app.dock_dots["Giri Launch"]._overlay_active)

            # Launcher open -> Dock synchronizes overlay state without marking a fake running app
            app.toggle_launcher()
            self.assertEqual(app.overlays.state, "launcher")
            self.assertTrue(app.launcher_open)
            self.assertEqual(app._dock_overlay_state, "launcher")
            self.assertTrue(app.dock_dots["Giri Launch"]._overlay_active)
            self.assertEqual(app.dock_dots["Giri Launch"]._app_state, "closed")

            # Quick Settings open while Launcher open -> mutually exclusive; NO fake Settings app indicator
            app.toggle_quick_settings()
            self.assertEqual(app.overlays.state, "quick_settings")
            self.assertFalse(app.launcher_open)
            self.assertTrue(app.quick_settings_open)
            self.assertEqual(app._dock_overlay_state, "quick_settings")
            self.assertFalse(app.dock_dots["Giri Launch"]._overlay_active)
            self.assertEqual(app.dock_dots["Giri Control"]._app_state, "closed")
            self.assertFalse(app.dock_dots["Giri Control"]._overlay_active)

            # Session Control open -> closes Quick Settings, clears Dock hover, sets session state
            app.dock_dots["Terminal"]._hovered = True
            app.show_session_dialog()
            self.assertEqual(app.overlays.state, "session")
            self.assertFalse(app.quick_settings_open)
            self.assertTrue(app.session_open)
            self.assertEqual(app._dock_overlay_state, "session")
            self.assertFalse(app.dock_dots["Terminal"]._hovered)

            # Session Control close -> restores idle & Dock normal state
            app.close_session_dialog()
            self.assertEqual(app.overlays.state, "idle")
            self.assertEqual(app._dock_overlay_state, "idle")
            self.assertFalse(app.dock_dots["Giri Launch"]._overlay_active)
            self.assertEqual(app.dock_dots["Giri Control"]._app_state, "closed")

            # Rapid repeated toggles leave zero stale timers or conflicting states
            for _ in range(5):
                app.toggle_launcher()
                app.toggle_quick_settings()
                app.close_all_overlays()
            self.assertEqual(app.overlays.state, "idle")
            self.assertEqual(app.overlays.pending_timer_count(), 0)

            # Active window changes reflect accurately on Dock without breaking overlay sync
            app.running_windows = [{"wid": 123, "title": "Terminal", "wm_class": "xterm", "wm_instance": "xterm", "active": True, "minimized": False}]
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Terminal"]._app_state, "active")

            # Launching an app while Launcher is open closes Launcher & restores Dock
            app.toggle_launcher()
            self.assertTrue(app.launcher_open)
            from unittest import mock
            with mock.patch.object(gs.shutil, "which", return_value=None), mock.patch.object(gs.messagebox, "showwarning"):
                app.launch_app("NonexistentTool", candidates=["no-such-bin-giri-xyz"])
            self.assertFalse(app.launcher_open)
            self.assertEqual(app._dock_overlay_state, "idle")
            self.assertEqual(app.dock_dots["Terminal"]._app_state, "active")
        finally:
            app.destroy()

    def test_16_simplified_topbar_contract(self):
        gs = _load_module("m1_2_ii_giri_space_tb", os.path.join(SHELL_DIR, "giri_space.py"))
        app = gs.GiriSpaceDesktop(profile="modern", non_interactive=True)
        try:
            # All 5 unwanted Topbar elements must be completely absent
            self.assertFalse(hasattr(app, "space_btns"))
            self.assertFalse(hasattr(app, "spaces_frame"))
            self.assertFalse(hasattr(app, "_ws_holder"))
            self.assertFalse(hasattr(app, "lbl_tier"))

            # Required useful Topbar elements remain intact
            for attr in ("btn_logo", "lbl_clock", "lbl_cpu", "lbl_ram", "btn_net", "btn_audio", "btn_dnd", "btn_qs", "btn_power"):
                self.assertTrue(hasattr(app, attr), f"Missing required Topbar widget: {attr}")

            # Underlying workspace & profile switching still works independently of Topbar
            app.switch_space(3)
            self.assertEqual(app.active_space, 3)
            app.switch_profile("classic")
            self.assertEqual(app.profile, "classic")
            app.switch_profile("modern")
            self.assertEqual(app.profile, "modern")
        finally:
            app.destroy()

        src = self._read("desktop/giri-space/shell/giri_space.py")
        self.assertNotIn('("Core", 1)', src)
        self.assertNotIn('("Dev", 2)', src)
        self.assertNotIn('("Game", 3)', src)
        self.assertNotIn('("Media", 4)', src)
        self.assertNotIn("self.lbl_tier", src)

    def test_17_topbar_indicator_icons_and_honest_states(self):
        from unittest import mock

        gs = _load_module("m1_2_ii_giri_space_ind", os.path.join(SHELL_DIR, "giri_space.py"))

        # Verify Wi-Fi SSID containing "5G" NEVER fabricates cellular 5G generation
        def _fake_which_nm(cmd):
            return "/usr/bin/nmcli" if cmd == "nmcli" else None

        def _fake_run_wifi_5g(argv, timeout=0.6):
            if argv == ["nmcli", "radio", "wifi"]:
                return True, "enabled", ""
            if argv == ["nmcli", "-t", "-f", "TYPE,STATE,CONNECTION", "dev"]:
                return True, "wifi:connected:Home-5G\n", ""
            return False, "", ""

        with mock.patch.object(sys_status.shutil, "which", side_effect=_fake_which_nm), \
             mock.patch.object(sys_status, "_run_cmd", side_effect=_fake_run_wifi_5g):
            wifi_st = sys_status.get_network_status()
            self.assertEqual(wifi_st["kind"], "wifi")
            self.assertIsNone(wifi_st["generation"])

        # Verify ALSA amixer fallback parses real volume & mute
        with mock.patch.object(sys_status.shutil, "which", side_effect=lambda c: "/usr/bin/amixer" if c == "amixer" else None), \
             mock.patch.object(sys_status, "_run_cmd", return_value=(True, "Mono: Playback 32 [42%] [on]", "")):
            alsa_st = sys_status.get_audio_status()
            self.assertEqual(alsa_st, {"available": True, "backend": "amixer", "volume": 42, "muted": False})

        # Verify Dunst notification queue returns real waiting count as unread (never history)
        def _fake_dunst(argv, timeout=0.6):
            if argv == ["dunstctl", "is-paused"]:
                return True, "false", ""
            if argv == ["dunstctl", "count", "displayed"]:
                return True, "1", ""
            if argv == ["dunstctl", "count", "waiting"]:
                return True, "2", ""
            if argv == ["dunstctl", "count", "history"]:
                return True, "9", ""
            return False, "", ""

        with mock.patch.object(sys_status.shutil, "which", side_effect=lambda c: "/usr/bin/dunstctl" if c == "dunstctl" else None), \
             mock.patch.object(sys_status, "_run_cmd", side_effect=_fake_dunst):
            n_st = sys_status.get_notification_status()
            self.assertTrue(n_st["available"])
            self.assertEqual(n_st["unread"], 2)
            self.assertEqual(n_st["history"], 9)

        # Verify Topbar indicator widgets update accurately across every state
        app = gs.GiriSpaceDesktop(profile="modern", non_interactive=True)
        try:
            # Notifications: zero -> arrival -> dismissal -> DND paused
            app._update_notif_indicator({"available": True, "paused": False, "unread": 0})
            self.assertEqual(app._notif_indicator_state["unread"], 0)
            self.assertEqual(app.btn_dnd._text, "")
            self.assertFalse(app.btn_dnd._active)

            app._update_notif_indicator({"available": True, "paused": False, "unread": 3})
            self.assertEqual(app._notif_indicator_state["unread"], 3)
            self.assertEqual(app.btn_dnd._text, "3")
            self.assertTrue(app.btn_dnd._active)

            app._update_notif_indicator({"available": True, "paused": False, "unread": 0})
            self.assertEqual(app.btn_dnd._text, "")
            self.assertFalse(app.btn_dnd._active)

            app._update_notif_indicator({"available": True, "paused": True, "unread": 0})
            self.assertTrue(app._notif_indicator_state["paused"])
            self.assertEqual(app.btn_dnd._text, "")
            self.assertFalse(app.btn_dnd._active)

            # Network: Wi-Fi (no fake 5G), disconnected, Ethernet, Cellular (no gen vs real 5G)
            app._update_net_indicator({"available": True, "connected": True, "kind": "wifi", "name": "Office-5G", "generation": None})
            self.assertEqual(app._net_indicator_state["state"], "wifi")
            self.assertEqual(app.btn_net._text, "")
            self.assertEqual(app.btn_net._width, 30)

            app._update_net_indicator({"available": True, "connected": False, "kind": "disconnected", "name": "Disconnected", "generation": None})
            self.assertEqual(app._net_indicator_state["state"], "disconnected")
            self.assertEqual(app.btn_net._text, "")

            app._update_net_indicator({"available": True, "connected": True, "kind": "ethernet", "name": "Wired", "generation": None})
            self.assertEqual(app._net_indicator_state["state"], "ethernet")
            self.assertEqual(app.btn_net._text, "")

            app._update_net_indicator({"available": True, "connected": True, "kind": "cellular", "name": "LTE", "generation": None})
            self.assertEqual(app._net_indicator_state["state"], "cellular")
            self.assertEqual(app.btn_net._text, "")

            app._update_net_indicator({"available": True, "connected": True, "kind": "cellular", "name": "Carrier", "generation": "5G"})
            self.assertEqual(app._net_indicator_state["state"], "cellular")
            self.assertEqual(app.btn_net._text, "5G")
            self.assertEqual(app.btn_net._width, 54)

            # Volume: up, low, muted, zero, unavailable
            app._update_audio_indicator({"available": True, "backend": "wpctl", "volume": 75, "muted": False})
            self.assertEqual(app._audio_indicator_state["state"], "up")

            app._update_audio_indicator({"available": True, "backend": "wpctl", "volume": 25, "muted": False})
            self.assertEqual(app._audio_indicator_state["state"], "low")

            app._update_audio_indicator({"available": True, "backend": "wpctl", "volume": 60, "muted": True})
            self.assertEqual(app._audio_indicator_state["state"], "muted")

            app._update_audio_indicator({"available": True, "backend": "wpctl", "volume": 0, "muted": False})
            self.assertEqual(app._audio_indicator_state["state"], "muted")

            app._update_audio_indicator({"available": False, "backend": None, "volume": None, "muted": None})
            self.assertEqual(app._audio_indicator_state["state"], "unavailable")

            # Click behavior: audio toggles mute when available; opens Quick Settings when unavailable
            with mock.patch.object(gs.sys_status, "get_audio_status", return_value={"available": True, "backend": "wpctl", "volume": 50, "muted": False}), \
                 mock.patch.object(gs.sys_status, "toggle_audio_mute") as mock_mute, \
                 mock.patch.object(app, "refresh_telemetry") as mock_ref:
                app._topbar_audio_click()
                mock_mute.assert_called_once()
                mock_ref.assert_called_once()

            with mock.patch.object(gs.sys_status, "get_audio_status", return_value={"available": False, "backend": None, "volume": None, "muted": None}):
                app._topbar_audio_click()
                self.assertTrue(app.quick_settings_open)
                app.close_all_overlays()
        finally:
            app.destroy()

    def test_18_dock_app_lifecycle_and_overlay_separation(self):
        from unittest import mock

        gs = _load_module("m1_2_ii_giri_space_lifecycle", os.path.join(SHELL_DIR, "giri_space.py"))

        # Verify pure EWMH lifecycle classifier covers every combination
        cls_fn = gs.classify_dock_app_state
        self.assertEqual(cls_fn([]), "closed")
        self.assertEqual(cls_fn([{"wid": 1, "active": False, "minimized": False}]), "running")
        self.assertEqual(cls_fn([{"wid": 1, "active": True, "minimized": False}]), "active")
        self.assertEqual(cls_fn([{"wid": 1, "active": False, "minimized": True}]), "minimized")
        # Even if a WM left _NET_ACTIVE_WINDOW on a hidden window, minimized must win
        self.assertEqual(cls_fn([{"wid": 1, "active": True, "minimized": True}]), "minimized")
        self.assertEqual(
            cls_fn([{"wid": 1, "active": False, "minimized": True}, {"wid": 2, "active": True, "minimized": False}]),
            "active",
        )
        self.assertEqual(
            cls_fn([{"wid": 1, "active": False, "minimized": True}, {"wid": 2, "active": False, "minimized": False}]),
            "running",
        )

        # Verify X11WindowTracker exposes _NET_WM_STATE_HIDDEN parsing and minimize_window()
        xw_src = self._read("desktop/giri-space/shell/x11_windows.py")
        self.assertIn("_NET_WM_STATE_HIDDEN", xw_src)
        self.assertIn("WM_CHANGE_STATE", xw_src)
        tracker = x11_windows.X11WindowTracker()
        if not tracker.available:
            self.assertFalse(tracker.minimize_window(12345))

        app = gs.GiriSpaceDesktop(profile="modern", non_interactive=True)
        fake_tracker = mock.MagicMock()
        fake_tracker.available = True
        app._win_tracker = fake_tracker
        try:
            # 1. Closed application -> launches executable on click
            app.running_windows = []
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Giri Files"]._app_state, "closed")
            self.assertEqual(app.dock_dots["Giri Files"]._window_count, 0)
            with mock.patch.object(app, "launch_app") as mock_launch:
                app.dock_activate_or_launch("Giri Files", ["thunar"])
                mock_launch.assert_called_once_with("Giri Files", candidates=["thunar"])

            # 2. Running inactive application -> activates window on click
            app.running_windows = [
                {"wid": 101, "title": "Mousepad", "wm_class": "mousepad", "wm_instance": "mousepad", "active": False, "minimized": False},
            ]
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Text Editor"]._app_state, "running")
            self.assertEqual(app.dock_dots["Text Editor"]._window_count, 1)
            fake_tracker.reset_mock()
            app.dock_activate_or_launch("Text Editor", ["mousepad"])
            fake_tracker.activate_window.assert_called_once_with(101)

            # 3. Active single-window application -> minimizes on click
            app.running_windows = [
                {"wid": 201, "title": "xterm", "wm_class": "XTerm", "wm_instance": "xterm", "active": True, "minimized": False},
            ]
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Terminal"]._app_state, "active")
            self.assertEqual(app.dock_dots["Terminal"]._window_count, 1)
            fake_tracker.reset_mock()
            app.dock_activate_or_launch("Terminal", ["xterm"])
            fake_tracker.minimize_window.assert_called_once_with(201)

            # 4. Minimized application -> distinct from closed; clicking restores via activate_window
            app.running_windows = [
                {"wid": 301, "title": "Viewnior", "wm_class": "viewnior", "wm_instance": "viewnior", "active": False, "minimized": True},
            ]
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Images"]._app_state, "minimized")
            self.assertEqual(app.dock_dots["Images"]._window_count, 1)
            fake_tracker.reset_mock()
            app.dock_activate_or_launch("Images", ["viewnior"])
            fake_tracker.activate_window.assert_called_once_with(301)

            # 5. Minimized -> restored transition
            app.running_windows = [
                {"wid": 301, "title": "Viewnior", "wm_class": "viewnior", "wm_instance": "viewnior", "active": True, "minimized": False},
            ]
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Images"]._app_state, "active")

            # 6. Running -> closed transition
            app.running_windows = []
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Images"]._app_state, "closed")
            self.assertEqual(app.dock_dots["Images"]._window_count, 0)

            # 7. Multiple windows from one app -> single Dock icon, count=2, active click cycles focus
            app.running_windows = [
                {"wid": 401, "title": "Terminal - 1", "wm_class": "XTerm", "wm_instance": "xterm", "active": True, "minimized": False},
                {"wid": 402, "title": "Terminal - 2", "wm_class": "XTerm", "wm_instance": "xterm", "active": False, "minimized": False},
                {"wid": 403, "title": "Mousepad", "wm_class": "mousepad", "wm_instance": "mousepad", "active": False, "minimized": False},
                {"wid": 404, "title": "Viewnior", "wm_class": "viewnior", "wm_instance": "viewnior", "active": False, "minimized": True},
            ]
            app.update_dock_indicators()
            self.assertEqual(len([k for k in app.dock_dots if k == "Terminal"]), 1)
            self.assertEqual(app.dock_dots["Terminal"]._app_state, "active")
            self.assertEqual(app.dock_dots["Terminal"]._window_count, 2)
            fake_tracker.reset_mock()
            app.dock_activate_or_launch("Terminal", ["xterm"])
            fake_tracker.activate_window.assert_called_once_with(402)
            fake_tracker.minimize_window.assert_not_called()

            # 8, 9, 10, 11. Overlay transitions NEVER create fake app indicators and preserve running app states
            def _assert_apps_preserved():
                self.assertEqual(app.dock_dots["Terminal"]._app_state, "active")
                self.assertEqual(app.dock_dots["Terminal"]._window_count, 2)
                self.assertEqual(app.dock_dots["Text Editor"]._app_state, "running")
                self.assertEqual(app.dock_dots["Images"]._app_state, "minimized")
                self.assertEqual(app.dock_dots["Giri Files"]._app_state, "closed")
                self.assertEqual(app.dock_dots["Monitor"]._app_state, "closed")
                self.assertEqual(app.dock_dots["Giri Control"]._app_state, "closed")
                self.assertFalse(app.dock_dots["Giri Control"]._overlay_active)
                self.assertEqual(app.dock_dots["Giri Launch"]._app_state, "closed")
                self.assertEqual(app.dock_dots["Giri Launch"]._window_count, 0)

            # Quick Settings opens -> no fake Settings indicator
            app.toggle_quick_settings()
            self.assertEqual(app.overlays.state, "quick_settings")
            self.assertFalse(app.dock_dots["Giri Launch"]._overlay_active)
            _assert_apps_preserved()

            # Launcher opens -> overlay flag only on Giri Launch, no fake app
            app.toggle_launcher()
            self.assertEqual(app.overlays.state, "launcher")
            self.assertTrue(app.dock_dots["Giri Launch"]._overlay_active)
            _assert_apps_preserved()

            # Session Control opens -> no fake app, running states preserved
            app.show_session_dialog()
            self.assertEqual(app.overlays.state, "session")
            self.assertFalse(app.dock_dots["Giri Launch"]._overlay_active)
            _assert_apps_preserved()

            # Return to idle -> all real app states preserved
            app.close_all_overlays()
            self.assertEqual(app.overlays.state, "idle")
            self.assertFalse(app.dock_dots["Giri Launch"]._overlay_active)
            _assert_apps_preserved()

            # And if a REAL Giri Control Center X11 window exists, it tracks genuinely
            app.running_windows.append(
                {"wid": 501, "title": "Giri Control Center", "wm_class": "giri-control", "wm_instance": "giri-control", "active": False, "minimized": False}
            )
            app.update_dock_indicators()
            self.assertEqual(app.dock_dots["Giri Control"]._app_state, "running")
            app.toggle_quick_settings()
            self.assertEqual(app.dock_dots["Giri Control"]._app_state, "running")
            app.close_all_overlays()
        finally:
            app.destroy()

    def test_19_lock_screen_ui_security_and_session_guards(self):
        from unittest import mock

        lock_ui = _load_module("m1_2_ii_giri_lock_ui", os.path.join(SESSION_DIR, "giri_lock_ui.py"))
        lock_ui_src = self._read("desktop/giri-space/session/giri_lock_ui.py")
        # Visual renderer must stay strictly separated from credentials & auth
        for forbidden in ("pam", "getpass.getpass", "crypt.", "hashlib", "tk.Entry", "show='*'", "XGrabKeyboard", "XGrabPointer"):
            if forbidden == "pam":
                # Only allow human-readable attribution text "Protected by PAM", never pam imports/APIs
                self.assertNotIn("import pam", lock_ui_src.lower())
                self.assertNotIn("libpam", lock_ui_src.lower())
            else:
                self.assertNotIn(forbidden, lock_ui_src)

        # Verify circle-free responsive geometry across 5 resolutions (zero dial/ring fields)
        for w, h in [(800, 600), (1024, 768), (1280, 720), (1366, 768), (1920, 1080)]:
            lay = lock_ui.compute_lock_layout(w, h)
            self.assertNotIn("ring_zone_r", lay)
            self.assertGreater(lay["card_y0"], lay["date_y"] + lay["date_size"], f"Clock overlaps card at {w}x{h}")
            self.assertGreater(lay["prompt_y0"], lay["handle_y"] + 14, f"Prompt overlaps handle at {w}x{h}")
            self.assertLess(lay["prompt_y1"], lay["sec_y"], f"Prompt overlaps security caption at {w}x{h}")
            self.assertLess(lay["sec_y"] + 12, lay["card_y1"], f"Security caption clips card at {w}x{h}")
            self.assertLess(lay["card_y1"], h - 24, f"Card clips bottom note at {w}x{h}")

        # Verify zero circle/ring/ellipse primitives remain in lock UI (Python or native C++20/Qt6)
        self.assertNotIn("ellipse", lock_ui_src)
        self.assertNotIn("preview_ring", lock_ui_src)
        self.assertNotIn("ring_zone_r", lock_ui_src)
        native_lock_src = self._read("native/cpp/giri-lock-ui/src/main.cpp")
        self.assertNotIn("drawEllipse", native_lock_src)
        self.assertNotIn("ringZoneRadius", self._read("native/cpp/giri-shell-core/include/girishell/LockLayout.hpp"))
        sw_src_chk = self._read("desktop/giri-space/session/giri_account_switcher.py")
        self.assertNotIn("ellipse", sw_src_chk)

        # Verify real image generation output dimensions (honest status off, no fake values)
        im_small = lock_ui.render_lock_backdrop(800, 600, user_name="TestUser", time_str="09:42", date_str="Monday, December 21")
        self.assertEqual(im_small.size, (800, 600))
        self.assertEqual(im_small.mode, "RGB")

        # Verify giri-lock POSIX hardening, Dunst privacy pause/restore, sleep-lock FD handoff & solid fallback
        lock_src = self._read("desktop/giri-space/session/giri-lock")
        self.assertIn("dunstctl is-paused", lock_src)
        self.assertIn("dunstctl set-paused true", lock_src)
        self.assertIn("dunstctl set-paused false", lock_src)
        self.assertIn("trap cleanup_lock EXIT INT TERM", lock_src)
        self.assertIn("XSS_SLEEP_LOCK_FD", lock_src)
        self.assertIn(" -n -u -c 050811 -e", lock_src)
        self.assertIn("GIRI_LOCK_INDICATOR_DISABLED=true", lock_src)
        self.assertIn("retrying solid fail-closed lock", lock_src)
        self.assertIn('rm -f "$LOCK_BG_FILE"', lock_src)
        self.assertNotIn("[[", lock_src)
        self.assertNotIn("exec {", lock_src)

        # Verify ISO build & chroot audit hook stage and check giri-lock + giri_lock_ui.py
        iso_src = self._read("scripts/build-iso.sh")
        self.assertIn("giri_lock_ui.py", iso_src)
        hook_src = self._read("build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot")
        self.assertIn("/usr/bin/giri-lock", hook_src)
        self.assertIn("giri_lock_ui.py", hook_src)

        # Verify non-blocking action_lock(), duplicate lock guard, overlay cleanup & locked power guards
        gs = _load_module("m1_2_ii_giri_space_lockguards", os.path.join(SHELL_DIR, "giri_space.py"))
        app = gs.GiriSpaceDesktop(profile="modern", non_interactive=True)
        try:
            fake_proc = mock.MagicMock()
            fake_proc.poll.return_value = None  # simulate active lock process
            app.toggle_launcher()
            self.assertTrue(app.launcher_open)
            with mock.patch.object(app, "_resolve_giri_lock", return_value="/usr/bin/giri-lock"), \
                 mock.patch.object(gs.subprocess, "Popen", return_value=fake_proc) as mock_popen:
                app.action_lock()
                mock_popen.assert_called_once_with(["/usr/bin/giri-lock"], shell=False)
                self.assertFalse(app.launcher_open)
                self.assertTrue(app._is_session_locked())

                # Duplicate lock request while locked must NOT spawn a second locker
                app.action_lock()
                self.assertEqual(mock_popen.call_count, 1)

            # While locked, logout/reboot/shutdown must NOT prompt or execute
            with mock.patch.object(gs.messagebox, "askyesno") as mock_ask:
                app.action_logout()
                app.action_reboot()
                app.action_shutdown()
                mock_ask.assert_not_called()

            # Once unlocked, duplicate power action guard prevents re-entrant confirmation dialogs
            fake_proc.poll.return_value = 0
            self.assertFalse(app._is_session_locked())
            app._power_action_in_progress = True
            with mock.patch.object(gs.messagebox, "askyesno") as mock_ask:
                app.action_reboot()
                app.action_shutdown()
                app.action_logout()
                mock_ask.assert_not_called()
            app._power_action_in_progress = False
        finally:
            app.destroy()

    def test_20_multi_user_accounts_and_switching(self):
        from unittest import mock

        ga = _load_module("m1_2_ii_giri_accounts", os.path.join(SHELL_DIR, "giri_accounts.py"))
        with tempfile.TemporaryDirectory() as tmp:
            ld = os.path.join(tmp, "login.defs")
            with open(ld, "w", encoding="utf-8") as f:
                f.write("# comment\nUID_MIN 1000\nUID_MAX 59999\n")
            self.assertEqual(ga.read_uid_bounds(ld), (1000, 59999))

        # System accounts, nologin shells, and unsafe names must be excluded
        self.assertIsNone(ga.build_account_entry("root", 0, "Root", "/root", "/bin/bash", "alice", []))
        self.assertIsNone(ga.build_account_entry("daemon", 1, "daemon", "/usr/sbin", "/usr/sbin/nologin", "alice", []))
        self.assertIsNone(ga.build_account_entry("svc", 1050, "Svc", "/nonexistent", "/bin/false", "alice", []))
        self.assertIsNone(ga.build_account_entry("bad;user", 1001, "Bad", "/home/bad", "/bin/bash", "alice", []))

        sessions = ga._parse_loginctl_sessions("c1 1000 alice seat0 tty7\nc2 1001 bob seat0 tty8\n")
        self.assertEqual(len(sessions), 2)
        alice = ga.build_account_entry("alice", 1000, "Alice Giri,,,", "/home/alice", "/bin/bash", "alice", sessions)
        self.assertEqual(alice["display_name"], "Alice Giri")
        self.assertTrue(alice["is_current"])
        self.assertEqual(alice["session_count"], 1)
        self.assertNotIn("password", alice)
        self.assertNotIn("pw_passwd", alice)

        # Off Linux, discovery must stay honest (zero fabricated accounts)
        if not sys.platform.startswith("linux"):
            info = ga.discover_accounts()
            self.assertFalse(info["available"])
            self.assertEqual(info["accounts"], [])

        # Mocked Linux switching verifies lock-first, locked-account refusal, logind activate & dm-tool fallback
        fake_snap = {
            "available": True,
            "switching_available": True,
            "current_user": "alice",
            "accounts": [
                {"username": "alice", "display_name": "Alice", "is_current": True, "locked": False, "active_sessions": [{"session_id": "c1"}]},
                {"username": "bob", "display_name": "Bob", "is_current": False, "locked": False, "active_sessions": [{"session_id": "c2"}]},
                {"username": "carol", "display_name": "Carol", "is_current": False, "locked": False, "active_sessions": []},
                {"username": "dave", "display_name": "Dave", "is_current": False, "locked": True, "active_sessions": []},
            ],
        }
        lock_fn = mock.MagicMock()
        with mock.patch.object(ga.sys, "platform", "linux"), \
             mock.patch.object(ga.shutil, "which", side_effect=lambda c: f"/usr/bin/{c}"), \
             mock.patch.object(ga, "_run_cmd", return_value=(True, "", "")) as mock_run:
            ok_d, msg_d = ga.switch_to_account("dave", lock_current_fn=lock_fn, accounts_snapshot=fake_snap)
            self.assertFalse(ok_d)
            self.assertIn("locked", msg_d.lower())
            lock_fn.assert_not_called()

            ok_u, _ = ga.switch_to_account("ghost", lock_current_fn=lock_fn, accounts_snapshot=fake_snap)
            self.assertFalse(ok_u)
            lock_fn.assert_not_called()

            ok_b, _ = ga.switch_to_account("bob", lock_current_fn=lock_fn, accounts_snapshot=fake_snap)
            self.assertTrue(ok_b)
            lock_fn.assert_called_once()
            mock_run.assert_called_with(["loginctl", "activate", "c2"], timeout=1.5)

            lock_fn.reset_mock()
            ok_c, _ = ga.switch_to_account("carol", lock_current_fn=lock_fn, accounts_snapshot=fake_snap)
            self.assertTrue(ok_c)
            lock_fn.assert_called_once()
            mock_run.assert_called_with(["dm-tool", "switch-to-user", "carol"], timeout=1.5)

    def test_21_personalization_store_validation_and_presets(self):
        gp = _load_module("m1_2_ii_giri_prefs", os.path.join(SHELL_DIR, "giri_prefs.py"))
        tokens = _load_module("m1_2_ii_giri_ui_tokens_p", os.path.join(SHELL_DIR, "giri_ui_tokens.py"))

        # Validation clamps bad inputs safely
        bad_a = gp.validate_appearance({
            "theme_mode": "invalid",
            "accent_color": "javascript:alert(1)",
            "transparency_intensity": 999,
            "blur_intensity": -50,
            "surface_style": "neon",
            "corner_radius": "blob",
        })
        self.assertEqual(bad_a["theme_mode"], "dark")
        self.assertEqual(bad_a["accent_color"], "#00d2ff")
        self.assertEqual(bad_a["transparency_intensity"], 100)
        self.assertEqual(bad_a["blur_intensity"], 0)
        self.assertEqual(bad_a["surface_style"], "glass")
        self.assertEqual(bad_a["corner_radius"], "rounded")

        bad_d = gp.validate_desktop({"dock_icon_size": 999, "workspace_count": 20, "lock_timeout_seconds": 5})
        self.assertEqual(bad_d["dock_icon_size"], 34)
        self.assertEqual(bad_d["workspace_count"], 4)
        self.assertEqual(bad_d["lock_timeout_seconds"], 30)

        with tempfile.TemporaryDirectory() as tmp:
            pm = gp.PersonalizationManager(config_dir=tmp)
            pm.begin_preview()
            pm.appearance["accent_color"] = "#2563eb"
            pm.appearance["surface_style"] = "solid"
            self.assertTrue(pm.revert_preview())
            self.assertEqual(pm.appearance["accent_color"], "#00d2ff")
            self.assertEqual(pm.appearance["surface_style"], "glass")

            pm.apply_low_power_preset()
            self.assertEqual(pm.appearance["blur_intensity"], 0)
            self.assertTrue(pm.appearance["reduced_motion"])
            self.assertEqual(pm.desktop["dock_size"], "compact")

            pm2 = gp.PersonalizationManager(config_dir=tmp)
            self.assertEqual(pm2.appearance["blur_intensity"], 0)
            self.assertTrue(pm2.appearance["reduced_motion"])

            pm2.restore_defaults()
            self.assertEqual(pm2.appearance["surface_style"], "glass")
            self.assertEqual(pm2.desktop["dock_size"], "standard")

        # Runtime theme helper adapts cleanly across dark/light/solid/balanced
        t_solid = tokens.resolve_runtime_theme({"surface_style": "solid", "blur_intensity": 80, "transparency_intensity": 80})
        self.assertEqual(t_solid["blur_intensity"], 0)
        self.assertEqual(t_solid["transparency_intensity"], 0)
        t_light = tokens.resolve_runtime_theme({"theme_mode": "light", "corner_radius": "sharp"})
        self.assertEqual(t_light["mode"], "light")
        self.assertLess(t_light["radius_panel"], tokens.RADII["panel"])

    def test_22_persistent_dock_pinning_and_unpinning(self):
        gp = _load_module("m1_2_ii_giri_prefs_pins", os.path.join(SHELL_DIR, "giri_prefs.py"))
        gs = _load_module("m1_2_ii_giri_space_pins", os.path.join(SHELL_DIR, "giri_space.py"))

        with tempfile.TemporaryDirectory() as tmp:
            pm = gp.PersonalizationManager(config_dir=tmp)
            base_count = len(pm.get_pins())
            entry = {
                "desktop_id": "org.example.notes",
                "name": "Notes",
                "category": "Office",
                "argv": ["nonexistent-notes-bin-xyz"],
                "desktop_file": "/usr/share/applications/org.example.notes.desktop",
            }
            ok1, _ = pm.pin_app(entry)
            self.assertTrue(ok1)
            self.assertEqual(len(pm.get_pins()), base_count + 1)
            # Duplicate pin prevented
            ok_dup, _ = pm.pin_app(entry)
            self.assertFalse(ok_dup)
            self.assertEqual(len(pm.get_pins()), base_count + 1)

            # Persists across reload
            pm_reload = gp.PersonalizationManager(config_dir=tmp)
            self.assertTrue(pm_reload.is_pinned("org.example.notes"))

            app = gs.GiriSpaceDesktop(profile="modern", non_interactive=True)
            app.prefs = pm_reload
            try:
                app._rebuild_dock_slots()
                self.assertIn("Notes", app.dock_dots)
                # Unavailable pinned binary must be marked honestly
                self.assertFalse(app.dock_dots["Notes"]._available)

                # Unpinned running app appears while open and disappears when closed
                app.running_windows = [{"wid": 701, "title": "Calculator", "wm_class": "galculator", "wm_instance": "galculator", "active": True, "minimized": False}]
                app._sync_unpinned_running_apps()
                self.assertIn("galculator", app.dock_dots)
                app.running_windows = []
                app._sync_unpinned_running_apps()
                self.assertNotIn("galculator", app.dock_dots)
                # Pinned app stays visible after closing
                self.assertIn("Notes", app.dock_dots)

                # Unpin removes it
                ok_u, _ = app.unpin_app_from_dock("Notes")
                self.assertTrue(ok_u)
                self.assertNotIn("Notes", app.dock_dots)

                # Restore Default Dock restores default 6 apps
                app.restore_default_dock()
                self.assertEqual(len(app.prefs.get_pins()), base_count)
                self.assertIn("Giri Files", app.dock_dots)
            finally:
                app.destroy()

    def test_23_sliding_account_switcher_and_refined_lock_ui(self):
        sw_mod = _load_module("m1_2_ii_acct_switcher", os.path.join(SESSION_DIR, "giri_account_switcher.py"))
        lock_ui = _load_module("m1_2_ii_lock_ui_v3", os.path.join(SESSION_DIR, "giri_lock_ui.py"))

        # Easing & reduced-motion instant snap
        self.assertAlmostEqual(sw_mod.compute_slide_offset(0, 10, 0, 100), 0.0)
        self.assertAlmostEqual(sw_mod.compute_slide_offset(10, 10, 0, 100), 100.0)
        self.assertAlmostEqual(sw_mod.compute_slide_offset(2, 10, 0, 100, reduced_motion=True), 100.0)

        # No fake password verification inside switcher
        sw_src = self._read("desktop/giri-space/session/giri_account_switcher.py")
        self.assertNotIn("tk.Entry", sw_src)
        self.assertNotIn("import pam", sw_src.lower())

        # Circle-free lock UI passes all 6 required resolutions with zero overlap
        for w, h in [(1920, 1080), (1600, 900), (1366, 768), (1280, 720), (1024, 768), (800, 600)]:
            lay = lock_ui.compute_lock_layout(w, h)
            self.assertNotIn("ring_zone_r", lay)
            self.assertGreater(lay["card_y0"], lay["date_y"] + lay["date_size"], f"Clock overlaps card at {w}x{h}")
            self.assertGreater(lay["prompt_y0"], lay["handle_y"] + 14, f"Prompt overlaps handle at {w}x{h}")
            self.assertLess(lay["prompt_y1"], lay["sec_y"], f"Prompt overlaps security badge at {w}x{h}")
            self.assertLess(lay["sec_y"] + 12, lay["card_y1"], f"Security badge clips card at {w}x{h}")

        # Headless switcher slide toggle with zero fake accounts
        app = sw_mod.GiriAccountSwitcher(non_interactive=True, accounts_override={"available": False, "accounts": [], "reason": "Test non-Linux"})
        try:
            self.assertEqual(app.view_mode, "cover")
            app.show_accounts_view()
            self.assertEqual(app.view_mode, "accounts")
            app.show_cover_view()
            self.assertEqual(app.view_mode, "cover")
        finally:
            app.destroy()


if __name__ == "__main__":
    unittest.main()
