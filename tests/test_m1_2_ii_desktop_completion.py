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
        self.assertEqual(names, ["Core", "Dev", "Game", "Media"])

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


if __name__ == "__main__":
    unittest.main()
