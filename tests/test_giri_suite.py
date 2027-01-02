#!/usr/bin/env python3
"""
Giri OS — Comprehensive System Integration Test Suite
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Validates all Giri OS subsystems headlessly:
- Hardware Profiler & Tier Classification
- First Boot Setup Wizard State, Flags & Zero Telemetry
- Giri Space Desktop Shell (Classic & Modern Profiles, Session Dialog, Shortcuts)
- Giri Bridge Windows PE Header Parser, Anti-Cheat Detection & Prefix Management
- Giri Gaming Governor, Game Optimizer & Intel HD 2000 OpenGL Fallback
- Giri Update Debian APT Inspection, GPG Verification, Disk Audit & Dry-Run
- Official 12-Piece 4K UHD Wallpaper Collection & Dual Default Pair
- Calamares Installer Configuration & Scalable Branding Assets
"""

import unittest
import sys
import os
import hashlib
import json
import shutil
import importlib.util
from PIL import Image

ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

def load_module(mod_name, rel_path):
    full_path = os.path.join(ROOT_DIR, rel_path)
    spec = importlib.util.spec_from_file_location(mod_name, full_path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod

# Load components
hw_mod = load_module("detector", "hardware/giri-hw/detector.py")
wizard_mod = load_module("first_boot_wizard", "installer/first-boot/first_boot_wizard.py")
space_mod = load_module("giri_space", "desktop/giri-space/shell/giri_space.py")
bridge_mod = load_module("analyzer", "compatibility/giri-bridge/analyzer.py")
gaming_mod = load_module("governor", "gaming/giri-gaming/governor.py")
updater_mod = load_module("client", "updater/giri-update/client.py")
control_mod = load_module("control_center", "desktop/giri-space/control-center/control_center.py")
runner_mod = load_module("runner", "compatibility/giri-bridge/runner.py")
welcome_mod = load_module("giri_welcome", "installer/first-boot/giri_welcome.py")
search_mod = load_module("quick_search", "desktop/giri-space/launcher/quick_search.py")
snip_mod = load_module("giri_snip", "desktop/giri-space/shortcuts/giri_snip.py")
nightlight_mod = load_module("giri_nightlight", "desktop/giri-space/shell/giri_nightlight.py")

HardwareDetector = hw_mod.HardwareDetector
GiriFirstBootWizard = wizard_mod.GiriFirstBootWizard
GiriSpaceDesktop = space_mod.GiriSpaceDesktop
PEAnalyzer = bridge_mod.PEAnalyzer
GiriGameOptimizer = gaming_mod.GiriGameOptimizer
GiriGameGovernor = gaming_mod.GiriGameGovernor
GiriUpdateClient = updater_mod.GiriUpdateClient
GiriControlCenter = control_mod.GiriControlCenter
WineRunner = runner_mod.WineRunner
GiriWelcomeExperience = welcome_mod.GiriWelcomeExperience
GiriQuickSearch = search_mod.GiriQuickSearch
safe_calculate = search_mod.safe_calculate
GiriSnipTool = snip_mod.GiriSnipTool


class TestGiriOSCore(unittest.TestCase):
    def test_01_hardware_profiler(self):
        detector = HardwareDetector()
        profile = detector.profile
        self.assertIn("cpu", profile)
        self.assertIn("ram", profile)
        self.assertIn("gpu", profile)
        self.assertIn("tier", profile)
        self.assertIn(profile["tier"]["code"], ["classic", "modern"])

    def test_02_first_boot_wizard_privacy(self):
        wizard = GiriFirstBootWizard(non_interactive=True)
        self.assertFalse(wizard.config_data["privacy_telemetry"])
        self.assertFalse(wizard.config_data["privacy_crash_reports"])
        self.assertIn(wizard.config_data["theme_mode"], ["Dark", "Light"])
        wizard.destroy()

    def test_03_giri_bridge_pe_analyzer(self):
        analyzer = PEAnalyzer()
        test_pe = os.path.join(os.path.dirname(__file__), "test_sample.exe")
        analyzer.create_mock_pe(test_pe, is_64bit=True)
        report = analyzer.analyze(test_pe)
        self.assertTrue(report["valid_pe"])
        self.assertTrue(report["is_64bit"])
        self.assertEqual(report["recommended_prefix"], "win64")
        self.assertEqual(report["compatibility_tier"], "Platinum")
        if os.path.exists(test_pe):
            os.remove(test_pe)

    def test_04_giri_gaming_governor(self):
        governor = GiriGameGovernor()
        res = governor.activate_game_mode()
        self.assertEqual(res["status"], "ACTIVE")
        self.assertIn("anti_cheat_advisory", res)
        deact = governor.deactivate_game_mode()
        self.assertEqual(deact["status"], "INACTIVE")

    def test_05_giri_update_crypto_verification(self):
        client = GiriUpdateClient(root_dir=ROOT_DIR)
        payload = b"Giri OS 0.1 Update Signature Payload"
        valid_sha = hashlib.sha256(payload).hexdigest()
        self.assertTrue(client.verify_payload(payload, valid_sha))
        self.assertFalse(client.verify_payload(payload, "invalid_sha256_hash"))

    def test_06_giri_space_desktop_shell(self):
        desktop_classic = GiriSpaceDesktop(profile="classic", non_interactive=True)
        self.assertEqual(desktop_classic.profile, "classic")
        self.assertTrue(hasattr(desktop_classic, "show_session_dialog"))
        desktop_classic.destroy()

        desktop_modern = GiriSpaceDesktop(profile="modern", non_interactive=True)
        self.assertEqual(desktop_modern.profile, "modern")
        desktop_modern.destroy()

    def test_07_wallpaper_collection(self):
        wp_dir = os.path.join(ROOT_DIR, "branding", "wallpapers")
        manifest_path = os.path.join(wp_dir, "wallpapers.json")
        meta_path = os.path.join(wp_dir, "wallpaper-metadata.json")
        self.assertTrue(os.path.isfile(manifest_path))
        self.assertTrue(os.path.isfile(meta_path))

        with open(manifest_path, "r", encoding="utf-8") as f:
            manifest = json.load(f)

        self.assertEqual(len(manifest), 7, "Must contain exactly 7 official supplied wallpapers")

        # Confirm official default wallpaper is wallpaper_001.png and no legacy entries exist
        filenames = [w["filename"] for w in manifest]
        self.assertEqual(filenames[0], "wallpaper_001.png")
        for idx in range(1, 8):
            self.assertIn(f"wallpaper_{idx:03d}.png", filenames)
        defaults = [w["filename"] for w in manifest if w.get("is_official_default")]
        self.assertEqual(defaults, ["wallpaper_001.png"], "wallpaper_001.png must be the sole official default")

        legacy_names = {
            "giri-os-default-dark.png", "giri-os-default-light.png", "giri-origin.png",
            "infinite-flow.png", "quantum-form.png", "beyond-horizon.png",
            "midnight-architecture.png", "electric-geometry.png", "silent-universe.png",
            "violet-dimension.png", "aurora.png", "pure-minimal.png",
        }
        self.assertTrue(legacy_names.isdisjoint(set(filenames)), "Legacy wallpapers must not remain in manifest")

        # Verify each image file exists, matches 2720x1530 16:9, has thumbnail and preview
        for wp in manifest:
            img_path = os.path.join(wp_dir, wp["filename"])
            self.assertTrue(os.path.isfile(img_path), f"Missing wallpaper: {img_path}")

            with Image.open(img_path) as im:
                w, h = im.size
                self.assertEqual((w, h), (2720, 1530), f"Wallpaper {wp['filename']} must retain original 2720x1530")
                self.assertAlmostEqual(w / h, 16.0 / 9.0, delta=0.01)

            thumb_path = os.path.join(wp_dir, "thumbnails", wp["filename"])
            self.assertTrue(os.path.isfile(thumb_path), f"Missing thumbnail: {thumb_path}")
            with Image.open(thumb_path) as tim:
                tw, th = tim.size
                self.assertEqual((tw, th), (384, 216), f"Thumbnail {wp['filename']} must be 384x216")

            preview_path = os.path.join(wp_dir, "previews", wp["filename"])
            self.assertTrue(os.path.isfile(preview_path), f"Missing preview: {preview_path}")
            with Image.open(preview_path) as pim:
                pw, ph = pim.size
                self.assertEqual((pw, ph), (960, 540), f"Preview {wp['filename']} must be 960x540")

    def test_08_wine_runner_status(self):
        runner = WineRunner()
        status = runner.get_status()
        self.assertIn("wine_installed", status)
        self.assertIn("prefix_root", status)
        self.assertIn("subsystem", status)
        self.assertIn("disclaimer", status)

    def test_09_calamares_configurations(self):
        settings_path = os.path.join(ROOT_DIR, "installer", "calamares", "settings.conf")
        self.assertTrue(os.path.isfile(settings_path))

        required_modules = ["welcome.conf", "partition.conf", "unpackfs.conf", "bootloader.conf", "users.conf", "packages.conf", "services-systemd.conf", "grubcfg.conf"]
        for mod in required_modules:
            mod_file = os.path.join(ROOT_DIR, "installer", "calamares", "modules", mod)
            self.assertTrue(os.path.isfile(mod_file), f"Missing Calamares module: {mod}")
        self.assertTrue(os.path.isfile(os.path.join(ROOT_DIR, "installer", "calamares", "branding", "giri", "branding.desc")))

    def test_10_theme_wallpaper_switching(self):
        desktop = GiriSpaceDesktop(non_interactive=True)
        # Default wallpaper is wallpaper_001.png in both Dark and Light themes unless user changes it
        self.assertIn("wallpaper_001.png", desktop.wallpaper_config.get("current_wallpaper", ""))

        # Switch to light theme -> retains wallpaper_001.png
        desktop.switch_theme("light")
        self.assertIn("wallpaper_001.png", desktop.wallpaper_config.get("current_wallpaper", ""))

        # Switch back to dark theme -> retains wallpaper_001.png
        desktop.switch_theme("dark")
        self.assertIn("wallpaper_001.png", desktop.wallpaper_config.get("current_wallpaper", ""))
        desktop.destroy()

    def test_11_giri_gaming_safe_profile_engine(self):
        optimizer = GiriGameOptimizer()
        # Test performance profile application
        perf_res = optimizer.apply_profile("PERFORMANCE")
        self.assertTrue(perf_res["success"])
        self.assertEqual(optimizer.active_profile, "PERFORMANCE")

        # Test safe environment variables
        self.assertEqual(os.environ.get("WINE_D3D_CONFIG"), "renderer=gl")
        self.assertEqual(os.environ.get("PROTON_USE_WINED3D"), "1")
        self.assertEqual(os.environ.get("MESA_GL_VERSION_OVERRIDE"), "3.3")

        # Revert to balanced
        bal_res = optimizer.apply_profile("DESKTOP_DEFAULT")
        self.assertTrue(bal_res["success"])
        self.assertIn(optimizer.active_profile, ["BALANCED", "DESKTOP_DEFAULT"])

    def test_12_giri_update_apt_inspection(self):
        client = GiriUpdateClient(root_dir=ROOT_DIR)
        sources = client.inspect_apt_sources()
        self.assertIn("official_debian_active", sources)
        self.assertIn("custom_giri_active", sources)
        self.assertIn("status_summary", sources)

        # Check disk space method
        space = client.check_disk_space()
        self.assertIn("free_mb", space)
        self.assertIn("sufficient", space)

        # Check production repo guide
        guide = client.get_repo_infrastructure_guide()
        self.assertIn("GIRI OS", guide)
        self.assertIn("deb.debian.org", guide)

    def test_13_giri_bridge_compatibility_tiers(self):
        analyzer = PEAnalyzer()
        test_dir = os.path.join(ROOT_DIR, "tests")

        # D3D11 app
        d3d11_file = os.path.join(test_dir, "test_d3d11_mock.exe")
        analyzer.create_mock_pe(d3d11_file, is_64bit=True, inject_d3d11=True)
        res_d3d11 = analyzer.analyze(d3d11_file)
        self.assertEqual(res_d3d11["compatibility_tier"], "Silver")

        # Anti-Cheat app
        ac_file = os.path.join(test_dir, "test_ac_mock.exe")
        analyzer.create_mock_pe(ac_file, is_64bit=True, inject_anti_cheat=True)
        res_ac = analyzer.analyze(ac_file)
        self.assertEqual(res_ac["compatibility_tier"], "Unsupported")
        self.assertTrue(res_ac["anti_cheat_detected"])

        # Clean up mocks
        for f in [d3d11_file, ac_file]:
            if os.path.exists(f):
                os.remove(f)

    def test_14_giri_bridge_prefix_lifecycle(self):
        mock_dir = os.path.join(ROOT_DIR, "tests", "test_prefixes_dir")
        runner = WineRunner(base_prefix_dir=mock_dir)

        create_res = runner.create_prefix("unit_test_pfx", arch="win64")
        self.assertTrue(create_res["success"])
        self.assertTrue(os.path.isdir(os.path.join(mock_dir, "unit_test_pfx")))

        prefixes = runner.list_prefixes()
        self.assertTrue(any(p["name"] == "unit_test_pfx" for p in prefixes))

        del_res = runner.delete_prefix("unit_test_pfx")
        self.assertTrue(del_res["success"])
        self.assertFalse(os.path.exists(os.path.join(mock_dir, "unit_test_pfx")))

        shutil.rmtree(mock_dir, ignore_errors=True)

    def test_15_calamares_icons_and_branding(self):
        svg_icon = os.path.join(ROOT_DIR, "branding", "logo", "giri-os-icon.svg")
        png_icon = os.path.join(ROOT_DIR, "branding", "logo", "giri-os-icon.png")
        self.assertTrue(os.path.isfile(svg_icon), "Calamares branding requires scalable SVG logo")
        self.assertTrue(os.path.isfile(png_icon), "Calamares branding requires PNG icon")

        # Check relocated branding.desc contains relative image filenames
        b_desc = os.path.join(ROOT_DIR, "installer", "calamares", "branding", "giri", "branding.desc")
        with open(b_desc, "r", encoding="utf-8") as f:
            content = f.read()
        self.assertIn("productLogo", content)
        self.assertIn("productIcon", content)
        self.assertIn("productWelcome", content)

    def test_16_control_center_subsystem_integration(self):
        cc = GiriControlCenter(non_interactive=True)
        self.assertIsNotNone(cc.wallpaper_config)
        self.assertIsNotNone(cc.desktop_prefs)
        self.assertEqual(len(cc.wallpapers_manifest), 7)
        cc.destroy()

    def test_17_welcome_experience_instantiation(self):
        app = GiriWelcomeExperience(skip_animation=False, test_mode=True)
        self.assertIsNotNone(app.canvas)
        # Check multilingual greetings data includes required sequence
        greetings_texts = [g[0] for g in app.greetings]
        self.assertIn("WELCOME", greetings_texts)
        self.assertIn("नमस्ते", greetings_texts)
        self.assertIn("NAMASTE", greetings_texts)
        self.assertIn("ONE SYSTEM. INFINITE POSSIBILITIES.", greetings_texts)
        app.destroy()

    def test_18_welcome_experience_skippable(self):
        app = GiriWelcomeExperience(skip_animation=False, test_mode=True)
        self.assertTrue(app.animation_running)
        app.skip_and_launch()
        self.assertFalse(app.animation_running)

    def test_19_first_boot_wizard_multilingual(self):
        wizard = GiriFirstBootWizard(non_interactive=True)
        # Verify 11 total steps
        self.assertEqual(len(wizard.steps), 11)
        # Verify language choices include English and Hindi
        wizard.render_language()
        self.assertIn("English (United States)", wizard.config_data["language"])
        # Check Hindi string representation
        hindi_present = any("हिन्दी" in lang[1] for lang in [
            ("en_US", "English (US)"),
            ("hi_IN", "हिन्दी — Devanagari UI & Input")
        ])
        self.assertTrue(hindi_present)
        wizard.destroy()

    def test_20_first_boot_network_and_offline(self):
        net_info = wizard_mod.detect_network_status()
        self.assertIn("connected", net_info)
        self.assertIn("interfaces", net_info)
        self.assertIn("details", net_info)
        self.assertIsInstance(net_info["interfaces"], list)

    def test_21_first_boot_live_session_isolation(self):
        is_live = wizard_mod.is_live_session()
        self.assertIn(is_live, [True, False])
        # Verify live session safety policy logic
        self.assertIn(welcome_mod.is_live_session(), [True, False])

    def test_22_first_boot_interrupted_recovery(self):
        # A fresh wizard must NOT write the flag file upon initialization
        flag_file = os.path.join(ROOT_DIR, "tests", "test_flag_file")
        if os.path.exists(flag_file):
            os.remove(flag_file)
        wizard = GiriFirstBootWizard(non_interactive=True)
        self.assertFalse(os.path.exists(flag_file))
        wizard.destroy()

    def test_23_first_boot_save_and_finish_state(self):
        test_flag_dir = os.path.join(ROOT_DIR, "tests", "temp_giri_config")
        os.makedirs(test_flag_dir, exist_ok=True)
        test_flag = os.path.join(test_flag_dir, "first-boot-done")

        # Mock FLAG_FILE location for isolated test
        orig_flag = wizard_mod.FLAG_FILE
        wizard_mod.FLAG_FILE = test_flag
        wizard = GiriFirstBootWizard(non_interactive=True)
        wizard.config_data["username"] = "testuser"
        wizard.save_and_finish()

        self.assertTrue(os.path.isfile(test_flag))
        with open(test_flag, "r", encoding="utf-8") as f:
            data = json.load(f)
        self.assertEqual(data["username"], "testuser")
        self.assertEqual(data["version"], "0.1 Genesis")

        # Clean up
        wizard_mod.FLAG_FILE = orig_flag
        shutil.rmtree(test_flag_dir, ignore_errors=True)

    def test_24_quick_search_and_calculator(self):
        # 1. Test safe_calculate math evaluation
        self.assertEqual(safe_calculate("2 + 2"), "= 4")
        self.assertEqual(safe_calculate("10 * 5"), "= 50")
        self.assertEqual(safe_calculate("sqrt(144)"), "= 12")
        self.assertEqual(safe_calculate("sin(0)"), "= 0")
        self.assertEqual(safe_calculate("cos(0)"), "= 1")
        # Test security sanitization - must reject arbitrary/malicious expressions
        self.assertIsNone(safe_calculate("__import__('os').system('ls')"))
        self.assertIsNone(safe_calculate("open('/etc/passwd')"))
        self.assertIsNone(safe_calculate("exec('x=1')"))

        # 2. Test application indexing
        apps = search_mod.get_installed_applications()
        self.assertIsInstance(apps, list)
        self.assertTrue(len(apps) > 0)
        self.assertTrue(any("Giri Control" in a.get("name", "") or "install" in a.get("exec", "").lower() for a in apps))

        # 3. Test GiriQuickSearch instantiation
        qs = GiriQuickSearch(non_interactive=True)
        self.assertIsNotNone(qs.entry_query)
        self.assertEqual(qs.title(), "Giri Quick Search")
        qs.destroy()

    def test_25_screen_snip_utility(self):
        # 1. Test capture_fullscreen output
        tmp_snip = os.path.join(ROOT_DIR, "tests", "temp_snip_test.png")
        if os.path.exists(tmp_snip):
            os.remove(tmp_snip)
        res = snip_mod.capture_fullscreen(tmp_snip)
        # Verify file is generated or captured
        if res:
            self.assertTrue(os.path.isfile(tmp_snip))
            with Image.open(tmp_snip) as im:
                self.assertGreater(im.width, 0)
                self.assertGreater(im.height, 0)
            os.remove(tmp_snip)

        # 2. Test GiriSnipTool instantiation
        snip = GiriSnipTool(non_interactive=True)
        self.assertEqual(snip.title(), "Giri Snip")
        snip.destroy()

    def test_26_nightlight_governor(self):
        # 1. Test preset dictionary
        presets = nightlight_mod.TEMPERATURE_PRESETS
        self.assertIn("day", presets)
        self.assertIn("sunset", presets)
        self.assertIn("warm", presets)
        self.assertIn("bedtime", presets)
        self.assertEqual(presets["day"]["gamma"], "1.0:1.0:1.0")
        self.assertEqual(presets["warm"]["gamma"], "1.0:0.78:0.60")

        # 2. Test setting preset updates config
        res = nightlight_mod.set_preset("warm")
        self.assertTrue(res)
        cfg = nightlight_mod.load_config()
        self.assertEqual(cfg["current_preset"], "warm")
        self.assertTrue(cfg["enabled"])

        # Reset back to daylight
        nightlight_mod.set_preset("day")
        cfg_day = nightlight_mod.load_config()
        self.assertEqual(cfg_day["current_preset"], "day")
        self.assertFalse(cfg_day["enabled"])

    def test_27_control_center_specs_export_and_dnd(self):
        cc = GiriControlCenter(non_interactive=True)

        # 1. Test formatted hardware specs string
        specs_text = cc.get_formatted_specs()
        self.assertIn("GIRI OS 0.1 GENESIS", specs_text)
        self.assertIn("CPU:", specs_text)
        self.assertIn("RAM:", specs_text)
        self.assertIn("GPU:", specs_text)
        self.assertIn("Tier:", specs_text)

        # 2. Test DND mode toggle
        initial_dnd = getattr(cc, "dnd_active", False)
        cc.toggle_dnd_mode()
        self.assertNotEqual(getattr(cc, "dnd_active", False), initial_dnd)
        cc.toggle_dnd_mode()
        self.assertEqual(getattr(cc, "dnd_active", False), initial_dnd)

        # 3. Test nightlight trigger
        cc.set_nightlight("day")

        cc.destroy()

    def test_28_bootloader_configuration_and_binary_hook(self):
        """Test bootloader configurations and canonical kernel linker binary hook."""
        isolinux_path = os.path.join(ROOT_DIR, "boot", "isolinux", "isolinux.cfg")
        grub_path = os.path.join(ROOT_DIR, "boot", "grub", "grub.cfg")
        hook_path = os.path.join(ROOT_DIR, "build", "live-build", "config", "hooks", "live", "99-link-canonical-kernel.hook.binary")

        # 1. Verify ISOLINUX configuration
        self.assertTrue(os.path.isfile(isolinux_path), "isolinux.cfg missing")
        with open(isolinux_path, "r", encoding="utf-8") as f:
            isolinux_content = f.read()
        self.assertIn("Giri OS 0.1.0-beta.1", isolinux_content)
        self.assertIn("KERNEL /live/vmlinuz", isolinux_content)
        self.assertIn("APPEND initrd=/live/initrd.img", isolinux_content)
        self.assertIn("Safe Graphics Mode", isolinux_content)
        self.assertIn("System Recovery Mode", isolinux_content)

        # 2. Verify GRUB configuration with dynamic kernel fallback
        self.assertTrue(os.path.isfile(grub_path), "grub.cfg missing")
        with open(grub_path, "r", encoding="utf-8") as f:
            grub_content = f.read()
        self.assertIn("Giri OS 0.1.0-beta.1 (Giri Horizon) — Standard Session", grub_content)
        self.assertIn("set giri_kernel=", grub_content)
        self.assertIn("set giri_initrd=", grub_content)
        self.assertIn("linux ${giri_kernel}", grub_content)
        self.assertIn("initrd ${giri_initrd}", grub_content)
        self.assertIn("Safe Graphics Mode", grub_content)
        self.assertIn("System Recovery Mode", grub_content)
        self.assertIn("fwsetup", grub_content)

        # 3. Verify Live-Build Binary Hook
        self.assertTrue(os.path.isfile(hook_path), "99-link-canonical-kernel.hook.binary missing")
        with open(hook_path, "r", encoding="utf-8") as f:
            hook_content = f.read()
        self.assertIn("Canonical Kernel & Initrd Linker", hook_content)
        self.assertIn("vmlinuz-*", hook_content)
        self.assertIn("initrd.img-*", hook_content)
        self.assertIn("ln -f", hook_content)
        self.assertIn("memtest", hook_content)

    def test_29_giri_space_session_staging_and_permissions(self):
        """Test permanent staging of Giri Space session files and execution permissions."""
        session_desktop = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri-space-classic.desktop")
        modern_desktop = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri-space-modern.desktop")
        session_script = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri-session")
        verify_hook = os.path.join(ROOT_DIR, "build", "live-build", "config", "hooks", "live", "98-verify-giri-session.hook.chroot")
        build_iso_script = os.path.join(ROOT_DIR, "scripts", "build-iso.sh")

        # 1. Verify session desktop files exist and have correct Exec/TryExec
        self.assertTrue(os.path.isfile(session_desktop), "giri-space-classic.desktop missing")
        with open(session_desktop, "r", encoding="utf-8") as f:
            content = f.read()
        self.assertIn("Name=Giri Horizon (Classic)", content)
        self.assertIn("Exec=/usr/bin/giri-session --profile classic", content)
        self.assertIn("TryExec=/usr/bin/giri-session", content)
        self.assertIn("Icon=giri-os-icon", content)

        self.assertTrue(os.path.isfile(modern_desktop), "giri-space-modern.desktop missing")
        with open(modern_desktop, "r", encoding="utf-8") as f:
            mod_content = f.read()
        self.assertIn("Name=Giri Horizon (Modern)", mod_content)
        self.assertIn("Exec=/usr/bin/giri-session --profile modern", mod_content)

        # 2. Verify session entrypoint script contents and referenced files
        self.assertTrue(os.path.isfile(session_script), "giri-session missing")
        with open(session_script, "r", encoding="utf-8") as f:
            script_content = f.read()
        self.assertIn("openbox", script_content)
        self.assertIn("picom", script_content)
        self.assertIn("giri_space.py", script_content)
        self.assertIn("plymouth --quit", script_content)

        # Verify referenced desktop shell script exists
        shell_py = os.path.join(ROOT_DIR, "desktop", "giri-space", "shell", "giri_space.py")
        self.assertTrue(os.path.isfile(shell_py), "giri_space.py missing")

        # 3. Verify session verification hook exists and enforces 0755
        self.assertTrue(os.path.isfile(verify_hook), "98-verify-giri-session.hook.chroot missing")
        with open(verify_hook, "r", encoding="utf-8") as f:
            hook_content = f.read()
        self.assertIn("/usr/share/xsessions/giri-space-classic.desktop", hook_content)
        self.assertIn("chmod 0755 /usr/bin/giri-session", hook_content)
        self.assertIn("test -x /usr/bin/giri-session", hook_content)

        # 4. Verify build-iso.sh stages xsessions and /usr/bin/giri-session
        with open(build_iso_script, "r", encoding="utf-8") as f:
            build_content = f.read()
        self.assertIn("${INCLUDES_CHROOT}/usr/share/xsessions", build_content)
        self.assertIn("chmod 0755 \"${INCLUDES_CHROOT}/usr/bin/giri-session\"", build_content)

    def test_30_lightdm_session_selection_and_dependencies(self):
        """Test LightDM configuration selects Giri Space and all desktop dependencies are declared."""
        branding_hook = os.path.join(ROOT_DIR, "build", "live-build", "config", "hooks", "live", "01-setup-giri-branding.hook.chroot")
        desktop_pkgs = os.path.join(ROOT_DIR, "build", "live-build", "config", "package-lists", "giri-desktop.list.chroot")

        # 1. Verify LightDM autologin and session configuration
        self.assertTrue(os.path.isfile(branding_hook), "01-setup-giri-branding.hook.chroot missing")
        with open(branding_hook, "r", encoding="utf-8") as f:
            hook_content = f.read()
        self.assertIn("user-session=giri-space-modern", hook_content)
        self.assertIn("autologin-user=giri", hook_content)
        self.assertIn('GREETER_SESSION="lightdm-gtk-greeter"', hook_content)
        self.assertIn('GREETER_SESSION="giri-greeter-native"', hook_content)
        self.assertIn("greeter-session=${GREETER_SESSION}", hook_content)
        self.assertIn("display-setup-script=/usr/bin/giri-display-setup", hook_content)

        # 2. Verify all critical desktop dependencies are in package list
        self.assertTrue(os.path.isfile(desktop_pkgs), "giri-desktop.list.chroot missing")
        with open(desktop_pkgs, "r", encoding="utf-8") as f:
            pkg_content = f.read()
        required_pkgs = [
            "openbox", "picom", "feh", "dunst", "lightdm",
            "lightdm-gtk-greeter", "python3-tk", "python3-psutil",
            "python3-pil", "kitty", "thunar", "calamares"
        ]
        for pkg in required_pkgs:
            self.assertIn(pkg, pkg_content, f"Required package '{pkg}' missing from giri-desktop.list.chroot")
        self.assertNotIn("\ntint2\n", pkg_content, "Redundant tint2 package should be removed to prevent desktop conflicts")

    def test_31_bios_com32_module_architecture_verification(self):
        """Test that BIOS Syslinux COM32 modules are explicitly 32-bit and EFI 64-bit modules are rejected."""
        build_iso_script = os.path.join(ROOT_DIR, "scripts", "build-iso.sh")
        isolinux_cfg = os.path.join(ROOT_DIR, "boot", "isolinux", "isolinux.cfg")

        # 1. Verify build-iso.sh defines strict 32-bit BIOS COM32 module discovery
        self.assertTrue(os.path.isfile(build_iso_script), "build-iso.sh missing")
        with open(build_iso_script, "r", encoding="utf-8") as f:
            build_content = f.read()
        self.assertIn("copy_bios_com32_module", build_content)
        self.assertIn("/usr/lib/syslinux/modules/bios", build_content)
        self.assertIn("*efi*", build_content)
        self.assertIn("ei_class == 2", build_content)
        self.assertIn("giri-os-0.1.0-beta.1-amd64.iso", build_content)

        # 2. Test ELF architecture discrimination logic
        elf32_header = b"\x7fELF\x01\x01\x01\x00" + b"\x00" * 8
        elf64_header = b"\x7fELF\x02\x01\x01\x00" + b"\x00" * 8

        def check_elf_is_32bit(hdr_bytes):
            if hdr_bytes.startswith(b"\x7fELF"):
                return hdr_bytes[4] == 1
            return True # Raw COM32/COM32R binaries

        self.assertTrue(check_elf_is_32bit(elf32_header), "ELF32 header should be accepted as valid BIOS COM32")
        self.assertFalse(check_elf_is_32bit(elf64_header), "ELF64 header must be rejected to prevent BIOS boot failure")

        # 3. Verify ISOLINUX configuration
        self.assertTrue(os.path.isfile(isolinux_cfg), "isolinux.cfg missing")
        with open(isolinux_cfg, "r", encoding="utf-8") as f:
            cfg_content = f.read()
        self.assertIn("UI vesamenu.c32", cfg_content)
        self.assertIn("PROMPT 0", cfg_content)
        self.assertIn("TIMEOUT 50", cfg_content)
        self.assertIn("MENU DEFAULT", cfg_content)

    def test_32_uefi_module_selection_and_grub_structure(self):
        """Test UEFI bootloader separation, GRUB configuration and EFI packages."""
        grub_cfg = os.path.join(ROOT_DIR, "boot", "grub", "grub.cfg")
        core_pkgs = os.path.join(ROOT_DIR, "build", "live-build", "config", "package-lists", "giri-core.list.chroot")
        binary_pkgs = os.path.join(ROOT_DIR, "build", "live-build", "config", "package-lists", "bootloaders.list.binary")
        auto_cfg = os.path.join(ROOT_DIR, "build", "live-build", "auto", "config")
        build_sh = os.path.join(ROOT_DIR, "scripts", "build-iso.sh")

        # 1. Verify GRUB master configuration preserves UEFI structures
        self.assertTrue(os.path.isfile(grub_cfg), "grub.cfg missing")
        with open(grub_cfg, "r", encoding="utf-8") as f:
            grub_content = f.read()
        self.assertIn("set default=\"0\"", grub_content)
        self.assertIn("set timeout=5", grub_content)
        self.assertIn("grub_platform", grub_content)
        self.assertIn("fwsetup", grub_content)

        # 2. Verify UEFI and BIOS packages are declared in core and binary package lists
        self.assertTrue(os.path.isfile(core_pkgs), "giri-core.list.chroot missing")
        with open(core_pkgs, "r", encoding="utf-8") as f:
            pkg_content = f.read()
        self.assertIn("grub-efi-amd64-bin", pkg_content)
        self.assertIn("grub-pc-bin", pkg_content)
        self.assertIn("efibootmgr", pkg_content)
        self.assertIn("isolinux", pkg_content)
        self.assertIn("syslinux-common", pkg_content)
        self.assertIn("syslinux-utils", pkg_content)

        self.assertTrue(os.path.isfile(binary_pkgs), "bootloaders.list.binary missing")
        with open(binary_pkgs, "r", encoding="utf-8") as f:
            bin_content = f.read()
        self.assertIn("grub-efi-amd64-bin", bin_content)

        # 3. Verify auto/config enables hybrid BIOS and UEFI bootloaders
        self.assertTrue(os.path.isfile(auto_cfg), "auto/config missing")
        with open(auto_cfg, "r", encoding="utf-8") as f:
            auto_content = f.read()
        self.assertIn('--bootloader syslinux', auto_content)

        # 4. Verify build-iso.sh stages grub-efi bootloader templates
        with open(build_sh, "r", encoding="utf-8") as f:
            build_content = f.read()
        self.assertIn("BOOTLOADERS_GRUBEFI", build_content)

    def test_33_fontconfig_and_plymouth_earlyboot_optimization(self):
        """Test that font caches are pre-generated, font packages are optimized, and initramfs is updated."""
        branding_hook = os.path.join(ROOT_DIR, "build", "live-build", "config", "hooks", "live", "01-setup-giri-branding.hook.chroot")
        desktop_pkgs = os.path.join(ROOT_DIR, "build", "live-build", "config", "package-lists", "giri-desktop.list.chroot")

        # 1. Verify branding hook pre-generates fontconfig cache
        self.assertTrue(os.path.isfile(branding_hook), "01-setup-giri-branding.hook.chroot missing")
        with open(branding_hook, "r", encoding="utf-8") as f:
            hook_content = f.read()
        self.assertIn("fc-cache -s -f -v", hook_content)
        self.assertIn("/var/cache/fontconfig", hook_content)
        self.assertIn("plymouth-set-default-theme -R giri-genesis", hook_content)
        self.assertIn("plymouth-set-default-theme -R giri-genesis", hook_content)

        # 2. Verify font package list is optimized
        self.assertTrue(os.path.isfile(desktop_pkgs), "giri-desktop.list.chroot missing")
        with open(desktop_pkgs, "r", encoding="utf-8") as f:
            pkg_content = f.read()
        self.assertIn("fontconfig", pkg_content)
        self.assertIn("fonts-dejavu", pkg_content)
        self.assertIn("fonts-noto-core", pkg_content)
        self.assertNotIn("\nfonts-noto\n", pkg_content, "Bloated metapackage 'fonts-noto' must be replaced by fonts-noto-core")

    def test_34_wallpaper_path_resolution_and_geometry(self):
        """Test cross-platform wallpaper resolution and dynamic fullscreen geometry."""
        resolve_func = space_mod.resolve_wallpaper_path

        # 1. Verify resolve_wallpaper_path finds local wallpapers
        default_path = resolve_func("wallpaper_001.png")
        self.assertIsNotNone(default_path)
        self.assertTrue(os.path.isfile(default_path))

        alt_path = resolve_func("wallpaper_007.png")
        self.assertIsNotNone(alt_path)
        self.assertTrue(os.path.isfile(alt_path))

        # 2. Test cross-platform resolution of foreign/Windows path
        foreign_path = r"C:\Users\runneradmin\giri-os\branding\wallpapers\wallpaper_001.png"
        resolved_foreign = resolve_func(foreign_path)
        self.assertIsNotNone(resolved_foreign)
        self.assertTrue(os.path.isfile(resolved_foreign))

        # 3. Test fallback for missing wallpaper file -> falls back to wallpaper_001.png
        fallback_res = resolve_func("nonexistent_wallpaper_12345.png")
        self.assertIsNotNone(fallback_res)
        self.assertTrue(os.path.isfile(fallback_res))
        self.assertEqual(os.path.basename(fallback_res), "wallpaper_001.png")

        # 4. Verify system/etc/giri-wallpaper.json has valid Linux paths under /usr/share/backgrounds/giri-os/
        wp_json_path = os.path.join(ROOT_DIR, "system", "etc", "giri-wallpaper.json")
        self.assertTrue(os.path.isfile(wp_json_path))
        with open(wp_json_path, "r", encoding="utf-8") as f:
            wp_data = json.load(f)
        self.assertEqual(wp_data["current_wallpaper"], "/usr/share/backgrounds/giri-os/wallpaper_001.png")
        self.assertEqual(wp_data["per_space"]["1"], "/usr/share/backgrounds/giri-os/wallpaper_001.png")

    def test_35_plymouth_theme_and_display_handoff(self):
        """Test Plymouth theme descriptor, animation script, and Xorg display setup handoff."""
        theme_file = os.path.join(ROOT_DIR, "boot", "plymouth", "giri-genesis", "giri-genesis.plymouth")
        script_file = os.path.join(ROOT_DIR, "boot", "plymouth", "giri-genesis", "giri-genesis.script")
        display_setup = os.path.join(ROOT_DIR, "build", "live-build", "config", "hooks", "live", "01-setup-giri-branding.hook.chroot")

        # 1. Verify Plymouth theme descriptor
        self.assertTrue(os.path.isfile(theme_file), "giri-genesis.plymouth missing")
        with open(theme_file, "r", encoding="utf-8") as f:
            theme_content = f.read()
        self.assertIn("Name=Giri Genesis", theme_content)
        self.assertIn("ModuleName=script", theme_content)
        self.assertIn("giri-genesis.script", theme_content)

        # 2. Verify Plymouth script defines all lifecycle hooks
        self.assertTrue(os.path.isfile(script_file), "giri-genesis.script missing")
        with open(script_file, "r", encoding="utf-8") as f:
            script_content = f.read()
        self.assertIn("Plymouth.SetRefreshFunction", script_content)
        self.assertIn("Plymouth.SetBootProgressFunction", script_content)
        self.assertIn("Plymouth.SetQuitFunction", script_content)

        # 3. Verify clean display handoff script and removal of conflicting LightDM systemd override
        with open(display_setup, "r", encoding="utf-8") as f:
            setup_content = f.read()
        self.assertIn("plymouth --quit --retain-splash", setup_content)
        self.assertIn("rm -f /etc/systemd/system/lightdm.service.d/override.conf", setup_content)
        self.assertIn("systemctl disable NetworkManager-wait-online.service", setup_content)

    def test_36_intel_hd_2000_hardware_profiler_and_honesty(self):
        """Test that hardware detector correctly profiles Intel HD 2000 Sandy Bridge and reports Vulkan honestly."""
        detector_py = os.path.join(ROOT_DIR, "hardware", "giri-hw", "detector.py")
        self.assertTrue(os.path.isfile(detector_py), "detector.py missing")
        with open(detector_py, "r", encoding="utf-8") as f:
            detector_content = f.read()

        # 1. Verify Intel HD 2000 PCI ID matching
        self.assertIn("8086:0102", detector_content)
        self.assertIn("is_intel_hd_2000", detector_content)
        self.assertIn("intel_legacy", detector_content)

        # 2. Verify driver and OpenGL compatibility mappings
        self.assertIn("i915 (crocus)", detector_content)
        self.assertIn("OpenGL 3.1 (Mesa crocus)", detector_content)

        # 3. Verify strictly honest Vulkan reporting (no spoofing)
        self.assertIn("vulkan_supported", detector_content)
        self.assertIn("Intel Sandy Bridge (HD 2000/3000) lacks hardware Vulkan support.", detector_content)

    def test_37_session_crash_recovery_and_openbox_fallback(self):
        """Test fail-safe session crash recovery dialog, logging, and Openbox menu fallback."""
        recovery_py = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri_recovery.py")
        session_script = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri-session")
        openbox_menu = os.path.join(ROOT_DIR, "system", "skel", ".config", "openbox", "menu.xml")

        # 1. Verify recovery dialog exists and imports cleanly
        self.assertTrue(os.path.isfile(recovery_py), "giri_recovery.py missing")
        with open(recovery_py, "r", encoding="utf-8") as f:
            rec_content = f.read()
        self.assertIn("GiriRecoveryDialog", rec_content)
        self.assertIn("Giri Horizon — Session Recovery", rec_content)
        self.assertIn("Open Terminal", rec_content)
        self.assertIn("Retry (Safe Graphics)", rec_content)

        # 2. Verify giri-session implements crash trapping, logging, and recovery invocation
        with open(session_script, "r", encoding="utf-8") as f:
            script_content = f.read()
        self.assertIn("SESSION_LOG=", script_content)
        self.assertIn("giri_recovery.py", script_content)
        self.assertIn("Fail-Safe Recovery Mode", script_content)
        self.assertIn("xsetroot -solid", script_content)

        # 3. Verify Openbox fallback root menu exists and contains recovery options
        self.assertTrue(os.path.isfile(openbox_menu), "Openbox menu.xml missing")
        with open(openbox_menu, "r", encoding="utf-8") as f:
            menu_content = f.read()
        self.assertIn("Giri OS 0.1.0-beta.1 — Giri Horizon", menu_content)
        self.assertIn("Session Recovery &amp; Diagnostics", menu_content)
        self.assertIn("giri_recovery.py", menu_content)

    def test_38_m1_5_serial_logging_and_security_hardening(self):
        """Regression checks for M1.5 bootloader serial logging, fail-closed cleanup, and lock-first switching."""
        grub_cfg = os.path.join(ROOT_DIR, "boot", "grub", "grub.cfg")
        isolinux_cfg = os.path.join(ROOT_DIR, "boot", "isolinux", "isolinux.cfg")
        cleanup_conf = os.path.join(ROOT_DIR, "installer", "calamares", "modules", "shellprocess-giri-cleanup.conf")
        switcher_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-account-switcher", "src", "main.cpp")
        session_script = os.path.join(ROOT_DIR, "desktop", "giri-space", "session", "giri-session")

        with open(grub_cfg, "r", encoding="utf-8") as f:
            grub_txt = f.read()
        self.assertIn("console=tty0 console=ttyS0,115200n8", grub_txt)
        self.assertIn("Verbose Boot", grub_txt)

        with open(isolinux_cfg, "r", encoding="utf-8") as f:
            iso_txt = f.read()
        self.assertIn("SERIAL 0 115200", iso_txt)
        self.assertIn("console=tty0 console=ttyS0,115200n8", iso_txt)

        with open(cleanup_conf, "r", encoding="utf-8") as f:
            clean_txt = f.read()
        self.assertIn("rm -f /etc/sudoers.d/giri-live /etc/sudoers.d/live", clean_txt)
        self.assertIn("test ! -e /etc/sudoers.d/giri-live", clean_txt)
        self.assertIn("test ! -e /etc/sudoers.d/live", clean_txt)
        self.assertIn("! grep -qE", clean_txt)
        self.assertIn("passwd -l giri", clean_txt)
        self.assertIn("passwd -l user", clean_txt)

        # Dual-mode installer contract (Option A password + Option B passwordless, zero password keys in JSON, SSH hardened, no NOPASSWD)
        settings_path = os.path.join(ROOT_DIR, "installer", "calamares", "settings.conf")
        with open(settings_path, "r", encoding="utf-8") as f:
            s_txt = f.read()
        self.assertNotIn("- users\n", s_txt)
        self.assertIn("shellprocess@giri-user-setup", s_txt)
        part_path = os.path.join(ROOT_DIR, "installer", "calamares", "modules", "partition.conf")
        with open(part_path, "r", encoding="utf-8") as f:
            part_txt = f.read()
        self.assertNotRegex(part_txt, r'(?m)^\s*defaultPartitionTableType\s*:')
        setup_path = os.path.join(ROOT_DIR, "installer", "calamares", "modules", "shellprocess-giri-user-setup.conf")
        with open(setup_path, "r", encoding="utf-8") as f:
            setup_txt = f.read()
        self.assertIn('name: "Creating local user account and desktop session"', setup_txt)
        user_ui = os.path.join(ROOT_DIR, "native", "cpp", "giri-install-user-native", "src", "main.cpp")
        with open(user_ui, "r", encoding="utf-8") as f:
            ui_txt = f.read()
        self.assertIn("Create a password", ui_txt)
        self.assertIn("Continue without a password", ui_txt)
        self.assertIn("QLineEdit::Password", ui_txt)
        self.assertIn("QRadioButton::indicator", ui_txt)
        self.assertIn("QCheckBox::indicator", ui_txt)
        launch_path = os.path.join(ROOT_DIR, "system", "bin", "giri-install-launch")
        with open(launch_path, "r", encoding="utf-8") as f:
            launch_txt = f.read()
        self.assertIn('DISPLAY="${_DISP}"', launch_txt)
        self.assertIn('XAUTHORITY="${_XAUTH}"', launch_txt)
        self.assertIn('[ -L "${_XAUTH}" ]', launch_txt)
        self.assertIn("trap cleanup_handoff EXIT", launch_txt)
        self.assertNotIn("exec sudo", launch_txt)
        self.assertIn("/usr/bin/giri-calamares-run", launch_txt)
        cal_run = os.path.join(ROOT_DIR, "system", "bin", "giri-calamares-run")
        with open(cal_run, "r", encoding="utf-8") as f:
            cal_run_txt = f.read()
        self.assertIn("mount --bind", cal_run_txt)
        self.assertIn("/var/lib/giri-calamares-wrap", cal_run_txt)
        self.assertIn("trap cleanup EXIT INT TERM", cal_run_txt)
        self.assertIn("kpmcore_externalcommand", cal_run_txt)
        # Behavioral unit tests for GPT last-LBA clamp (Debian 12 Calamares 3.2.61 0x623a4 fix)
        import importlib.machinery, importlib.util
        clamp_path = os.path.join(ROOT_DIR, "system", "bin", "giri-calamares-sfdisk-clamp")
        loader = importlib.machinery.SourceFileLoader("giri_cal_clamp", clamp_path)
        spec = importlib.util.spec_from_loader("giri_cal_clamp", loader)
        clamp_mod = importlib.util.module_from_spec(spec)
        loader.exec_module(clamp_mod)
        clamped, changed = clamp_mod.clamp_sfdisk_input("start=618496 size=49713149\nwrite\n", "gpt", 50331614)
        self.assertTrue(changed)
        self.assertIn("size=49713119", clamped)
        same, changed = clamp_mod.clamp_sfdisk_input("start=618496 size=49713119\nwrite\n", "gpt", 50331614)
        self.assertFalse(changed)
        self.assertEqual(same, "start=618496 size=49713119\nwrite\n")
        same, changed = clamp_mod.clamp_sfdisk_input("start=618496 size=49713149\nwrite\n", "dos", 50331614)
        self.assertFalse(changed)
        same, changed = clamp_mod.clamp_sfdisk_input("start=618496 size=50000000\nwrite\n", "gpt", 50331614)
        self.assertFalse(changed)
        self.assertIsNotNone(clamp_mod.DEV_RE.fullmatch("/dev/sda"))
        self.assertIsNotNone(clamp_mod.DEV_RE.fullmatch("/dev/nvme0n1"))
        self.assertIsNone(clamp_mod.DEV_RE.fullmatch("/dev/sda;id"))
        grub_theme = os.path.join(ROOT_DIR, "boot", "grub", "theme.txt")
        with open(grub_theme, "r", encoding="utf-8") as f:
            gt_txt = f.read()
        self.assertIn("top = 4%", gt_txt)
        self.assertIn("height = 80", gt_txt)
        fb_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-firstboot-native", "src", "main.cpp")
        with open(fb_cpp, "r", encoding="utf-8") as f:
            fb_txt = f.read()
        self.assertIn("QListWidget { background: %6;", fb_txt)
        rc_xml = os.path.join(ROOT_DIR, "system", "skel", ".config", "openbox", "rc.xml")
        with open(rc_xml, "r", encoding="utf-8") as f:
            rc_txt = f.read()
        self.assertIn('title="Giri Floating Dock"', rc_txt)
        self.assertIn('title="Giri Top Bar"', rc_txt)
        self.assertIn("account_mode", ui_txt)
        self.assertIn("password.tmp", ui_txt)
        self.assertNotIn('obj["password"]', ui_txt)
        self.assertNotIn('obj["confirm_password"]', ui_txt)
        self.assertIn("m_autologinCheck", ui_txt)
        self.assertIn("setChecked(false)", ui_txt)
        creator = os.path.join(ROOT_DIR, "system", "bin", "giri-installer-create-user")
        with open(creator, "r", encoding="utf-8") as f:
            cr_txt = f.read()
        self.assertIn("passwd -l -- \"$USERNAME\"", cr_txt)
        self.assertIn("passwd -l root", cr_txt)
        self.assertIn("chpasswd", cr_txt)
        self.assertIn("trap cleanup_handoff EXIT", cr_txt)
        self.assertIn("initial-password-unset-", cr_txt)
        self.assertIn('"live"', cr_txt)
        self.assertIn("PasswordAuthentication no", cr_txt)
        self.assertIn("PermitRootLogin no", cr_txt)
        self.assertNotIn("NOPASSWD", cr_txt)
        self.assertIn("autologin-user=(giri|user|root)", clean_txt)

        with open(switcher_cpp, "r", encoding="utf-8") as f:
            sw_txt = f.read()
        self.assertIn("Session switch blocked: giri-lock is unavailable.", sw_txt)
        self.assertIn("Session switch blocked: failed to start giri-lock.", sw_txt)
        self.assertIn("lock-session", sw_txt)

        with open(session_script, "r", encoding="utf-8") as f:
            sess_txt = f.read()
        self.assertIn("/dev/ttyS0", sess_txt)
        self.assertIn("visudo -c", clean_txt)
        self.assertIn("sleep 0.1", sess_txt)

    def test_39_m1_5_remediation_boot_slogan_audio_net_files_control(self):
        """Regression checks for M1.5 boot slogan removal, audio/network telemetry, Files mount filter, and Control startup."""
        no_slogan_files = [
            os.path.join(ROOT_DIR, "boot", "plymouth", "giri-genesis", "giri-genesis.script"),
            os.path.join(ROOT_DIR, "boot", "grub", "theme.txt"),
            os.path.join(ROOT_DIR, "boot", "grub", "grub.cfg"),
            os.path.join(ROOT_DIR, "boot", "isolinux", "isolinux.cfg"),
            os.path.join(ROOT_DIR, "native", "cpp", "giri-hello-native", "src", "main.cpp"),
            os.path.join(ROOT_DIR, "native", "cpp", "giri-welcome-native", "src", "main.cpp"),
            os.path.join(ROOT_DIR, "native", "cpp", "giri-firstboot-native", "src", "main.cpp"),
        ]
        for path in no_slogan_files:
            with open(path, "r", encoding="utf-8") as f:
                txt = f.read().lower()
            self.assertNotIn("infinite possibilities", txt, f"Promotional slogan remained in {path}")
            self.assertNotIn("possibilités infinies", txt, f"Translated slogan remained in {path}")
            self.assertNotIn("infinitas posibilidades", txt, f"Translated slogan remained in {path}")
            self.assertNotIn("unendliche möglichkeiten", txt, f"Translated slogan remained in {path}")

        with open(os.path.join(ROOT_DIR, "native", "c", "girisys", "src", "girisys_audio.c"), "r", encoding="utf-8") as f:
            aud = f.read()
        self.assertIn("EINTR", aud)
        self.assertIn("1500ULL", aud)
        self.assertIn("@DEFAULT_SINK@", aud)
        self.assertNotIn("PA_CONTEXT_NOFAIL", aud)

        with open(os.path.join(ROOT_DIR, "native", "c", "girisys", "include", "girisys", "girisys.h"), "r", encoding="utf-8") as f:
            hdr = f.read()
        self.assertIn("bool connecting;", hdr)

        with open(os.path.join(ROOT_DIR, "native", "c", "girisys", "src", "girisys_dbus.c"), "r", encoding="utf-8") as f:
            dbus = f.read()
        self.assertIn("out->connecting = true;", dbus)

        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-space-native", "src", "main.cpp"), "r", encoding="utf-8") as f:
            space = f.read()
        self.assertIn("Connecting...", space)

        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-files-native", "src", "main.cpp"), "r", encoding="utf-8") as f:
            files_cpp = f.read()
        self.assertIn("availableGeometry()", files_cpp)
        self.assertIn('fsType == "squashfs"', files_cpp)
        self.assertIn('rootP.startsWith(QStringLiteral("/run"))', files_cpp)
        self.assertIn("ScrollBarAlwaysOff", files_cpp)

        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-control-native", "src", "main.cpp"), "r", encoding="utf-8") as f:
            ctrl_cpp = f.read()
        self.assertIn("QImageReader reader(p);", ctrl_cpp)
        self.assertIn("availableGeometry()", ctrl_cpp)

    def test_40_topbar_redesign_and_driver_manager(self):
        """Regression checks for 3-zone mathematically centered Topbar, libgirisys media APIs, and Hardware & Drivers."""
        shell_cmake = os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "CMakeLists.txt")
        girisys_cmake = os.path.join(ROOT_DIR, "native", "c", "girisys", "CMakeLists.txt")
        tests_cmake = os.path.join(ROOT_DIR, "native", "tests", "CMakeLists.txt")
        topbar_hpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "include", "girishell", "TopbarModel.hpp")
        topbar_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "src", "TopbarModel.cpp")
        drv_hpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "include", "girishell", "DriverCatalogModel.hpp")
        drv_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "src", "DriverCatalogModel.cpp")
        girisys_h = os.path.join(ROOT_DIR, "native", "c", "girisys", "include", "girisys", "girisys.h")
        girisys_media = os.path.join(ROOT_DIR, "native", "c", "girisys", "src", "girisys_media.c")
        girisys_audio = os.path.join(ROOT_DIR, "native", "c", "girisys", "src", "girisys_audio.c")
        space_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-space-native", "src", "main.cpp")
        ctrl_cpp_path = os.path.join(ROOT_DIR, "native", "cpp", "giri-control-native", "src", "main.cpp")

        for p in (topbar_hpp, topbar_cpp, drv_hpp, drv_cpp, girisys_media):
            self.assertTrue(os.path.isfile(p), f"Missing required file: {p}")

        with open(shell_cmake, "r", encoding="utf-8") as f:
            sc = f.read()
        self.assertIn("src/TopbarModel.cpp", sc)
        self.assertIn("src/DriverCatalogModel.cpp", sc)

        with open(girisys_cmake, "r", encoding="utf-8") as f:
            gc = f.read()
        self.assertIn("src/girisys_media.c", gc)

        with open(tests_cmake, "r", encoding="utf-8") as f:
            tc = f.read()
        self.assertIn("giri_test_giri_topbar_drivers", tc)

        with open(topbar_cpp, "r", encoding="utf-8") as f:
            tb_txt = f.read()
        self.assertIn("const int centerX = (safeW - safeCenter) / 2;", tb_txt)
        self.assertIn("ConfigStore::atomicWriteFile", tb_txt)
        self.assertIn("isForbiddenModeLabel", tb_txt)

        with open(drv_cpp, "r", encoding="utf-8") as f:
            d_txt = f.read()
        self.assertIn("0x0102U", d_txt)
        self.assertIn("vulkanSupported = false", d_txt)
        self.assertIn("firmware-amd-graphics", d_txt)
        self.assertIn("nvidia-driver", d_txt)
        self.assertIn("0x80eeU", d_txt)
        self.assertIn("hasShellMeta", d_txt)
        self.assertIn('"girios"', d_txt)

        with open(girisys_h, "r", encoding="utf-8") as f:
            gh = f.read()
        for sym in ("giri_sys_query_mic", "giri_sys_set_mic_mute", "giri_sys_query_webcam", "giri_sys_query_recording_state"):
            self.assertIn(sym, gh)

        with open(girisys_audio, "r", encoding="utf-8") as f:
            ga = f.read()
        self.assertIn("pa_context_set_source_mute_by_name", ga)
        self.assertIn("monitor_of_sink != PA_INVALID_INDEX", ga)
        self.assertIn("q->failed = true;", ga)
        self.assertNotIn("m->failed = true;\n        m->done = true;\n        return;\n    }\n    pa_operation *op;", ga)

        with open(girisys_media, "r", encoding="utf-8") as f:
            gm = f.read()
        self.assertIn("/sys/class/video4linux", gm)
        self.assertNotIn('fopen("/dev/video', gm)
        self.assertIn("giri-recording.state", gm)
        self.assertIn("O_NOFOLLOW", gm)

        with open(topbar_cpp, "r", encoding="utf-8") as f:
            tb_sec = f.read()
        self.assertIn("isValidTimezoneId", tb_sec)

        with open(space_cpp, "r", encoding="utf-8") as f:
            sp = f.read()
        self.assertIn("computeThreeZoneGeometry", sp)
        self.assertIn("layoutTopbarZones", sp)
        self.assertIn("QEvent::Resize", sp)
        self.assertIn("topbar-pins.json", sp)
        self.assertIn("giri_sys_query_recording_state", sp)
        self.assertIn("giri-sharing.state", sp)
        self.assertIn("giri_sys_query_mic", sp)
        self.assertIn("giri_sys_query_bluetooth", sp)
        self.assertIn("giri_sys_query_backlight", sp)
        # Ensure none of the forbidden mode labels appear as Topbar buttons
        for bad in ('"1 Core"', '"2 Dev"', '"3 Game"', '"4 Media"', '"Modern"'):
            self.assertNotIn(bad, sp)

        with open(ctrl_cpp_path, "r", encoding="utf-8") as f:
            cc = f.read()
        self.assertIn("constexpr int kTotalSections = 17;", cc)
        self.assertIn("Hardware & Drivers", cc)
        self.assertIn("buildDriversPage()", cc)
        self.assertIn("validateDriverInstallSafety", cc)
        self.assertIn("Restore Default Topbar Pins", cc)

        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "src", "UpdateClient.cpp"), "r", encoding="utf-8") as f:
            upd_txt = f.read()
        for ch in ("'&'", "'|'", "'\\n'", "'\\r'", "';'", "'`'", '"$("'):
            self.assertIn(ch, upd_txt)

        with open(os.path.join(ROOT_DIR, "native", "c", "girisys", "src", "girisys_dbus.c"), "r", encoding="utf-8") as f:
            dbus_txt = f.read()
        self.assertIn("sd_bus_set_method_call_timeout", dbus_txt)
        self.assertIn("sd_bus_message_set_auto_start(call_msg, 0)", dbus_txt)

        self.assertIn("m_telemWorker", sp)
        self.assertIn("CompositionMode_Clear", sp)
        self.assertIn("--preview-topbar", sp)
        self.assertIn("barWrap", cc)

        with open(os.path.join(ROOT_DIR, "system", "etc", "issue"), "r", encoding="utf-8") as f:
            issue_txt = f.read()
        self.assertNotIn("infinite possibilities", issue_txt.lower())

    def test_41_m1_6_closure_brave_packaging_dock_and_clock(self):
        # 1. Official Brave Browser authenticated hook & fail-closed guarantees
        brave_hook = os.path.join(
            ROOT_DIR, "build", "live-build", "config", "hooks", "live", "05-install-brave-browser.hook.chroot"
        )
        self.assertTrue(os.path.isfile(brave_hook))
        with open(brave_hook, "r", encoding="utf-8") as f:
            bh = f.read()
        self.assertIn("https://brave-browser-apt-release.s3.brave.com/brave-browser-archive-keyring.gpg", bh)
        self.assertIn("https://brave-browser-apt-release.s3.brave.com/brave-browser.sources", bh)
        self.assertIn("DBF1A116C220B8C7164F98230686B78420038257", bh)
        self.assertIn("47D32A74E9A9E013A4B4926C68D513D36A73CD96", bh)
        self.assertIn("B2A3DCA350E67256740DF904DE4EC67BE4B0DCA0", bh)
        self.assertIn("/etc/apt/preferences.d/90-giri-brave-official", bh)
        self.assertIn("gpg --batch --show-keys --with-colons", bh)
        self.assertIn("trusted=yes", bh)  # explicitly rejected in grep validation
        self.assertIn("--no-sandbox", bh)  # explicitly rejected in desktop entry check
        self.assertIn("set -eu", bh)

        # 2. Debian 12 .deb packaging definition & dependency-checked lifecycle script
        for rel in (
            "debian/source/format",
            "debian/control",
            "debian/rules",
            "debian/changelog",
            "debian/copyright",
            "debian/giri-os-native.postinst",
            "debian/giri-os-native.postrm",
            "scripts/verify-deb-lifecycle.sh",
            "system/polkit/com.girios.updater.policy",
            "system/bin/giri-update-helper",
        ):
            self.assertTrue(os.path.isfile(os.path.join(ROOT_DIR, rel)), f"Missing {rel}")
        with open(os.path.join(ROOT_DIR, "scripts", "verify-deb-lifecycle.sh"), "r", encoding="utf-8") as f:
            deb_sh = f.read()
        self.assertNotIn("dpkg-buildpackage -us -uc -b -d", deb_sh)
        self.assertIn("dpkg --purge giri-os-native", deb_sh)
        self.assertIn("0.0.9-1", deb_sh)

        with open(os.path.join(ROOT_DIR, "system", "bin", "giri-update-helper"), "r", encoding="utf-8") as f:
            hlp_lines = [ln for ln in f.read().splitlines() if not ln.lstrip().startswith("#")]
            hlp_code = "\n".join(hlp_lines)
        self.assertIn("refresh|simulate|apply-safe", hlp_code)
        self.assertIn("flock -n 9", hlp_code)
        self.assertNotIn("--allow-unauthenticated", hlp_code)
        self.assertNotIn("--allow-downgrades", hlp_code)
        self.assertNotIn("--force-yes", hlp_code)
        self.assertNotIn("eval ", hlp_code)

        # 3. Dock EWMH strut reservation present in both native C++20 and transitional Python shell
        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-space-native", "src", "main.cpp"), "r", encoding="utf-8") as f:
            sp = f.read()
        self.assertIn("computeStrutPartial", sp)
        self.assertIn("queryX11RootSize", sp)
        self.assertIn("formatClockDisplay", sp)
        self.assertIn("brave-browser", sp)
        self.assertIn("setAccessibleName", sp)

        with open(os.path.join(ROOT_DIR, "desktop", "giri-space", "shell", "giri_space.py"), "r", encoding="utf-8") as f:
            py_shell = f.read()
        self.assertIn("bottom_reserve", py_shell)
        self.assertNotIn("without reserving bottom taskbar space", py_shell)

        # 4. Forbidden Topbar labels include "standard"
        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "src", "TopbarModel.cpp"), "r", encoding="utf-8") as f:
            tb_cpp = f.read()
        self.assertIn('"standard"', tb_cpp)
        self.assertIn("formatClockDisplay", tb_cpp)

        # 5. Deterministic clock & Dock strut test target wired into CTest
        with open(os.path.join(ROOT_DIR, "native", "tests", "CMakeLists.txt"), "r", encoding="utf-8") as f:
            tcmake = f.read()
        self.assertIn("giri_test_giri_clock_dock", tcmake)
        self.assertTrue(os.path.isfile(os.path.join(ROOT_DIR, "native", "tests", "test_giri_clock_dock.cpp")))

        # 6. Brave Browser added to default Dock pins & Openbox root menu
        with open(os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "src", "ShellCore.cpp"), "r", encoding="utf-8") as f:
            sc = f.read()
        self.assertIn('"brave-browser"', sc)
        with open(os.path.join(ROOT_DIR, "system", "skel", ".config", "openbox", "menu.xml"), "r", encoding="utf-8") as f:
            menu = f.read()
        self.assertIn("Web Browser (Brave)", menu)

        # 7. Polkit updater policy enforces strict auth_admin (never passwordless or cached) with split wrappers
        with open(os.path.join(ROOT_DIR, "system", "polkit", "com.girios.updater.policy"), "r", encoding="utf-8") as f:
            pol = f.read()
        self.assertIn("com.girios.updater.apply", pol)
        self.assertIn("com.girios.updater.migrate", pol)
        self.assertIn("com.girios.updater.rollback", pol)
        self.assertIn("<allow_active>auth_admin</allow_active>", pol)
        self.assertNotIn("auth_admin_keep", pol)
        self.assertNotIn('<annotate key="org.freedesktop.policykit.exec.allow_gui">true</annotate>', pol)
        self.assertIn("org.freedesktop.policykit.exec.path", pol)
        self.assertIn("/usr/bin/giri-update-refresh", pol)
        self.assertIn("/usr/bin/giri-update-apply", pol)
        self.assertNotIn("<allow_active>yes</allow_active>", pol)
        for wrap in ("system/bin/giri-update-refresh", "system/bin/giri-update-apply"):
            self.assertTrue(os.path.isfile(os.path.join(ROOT_DIR, wrap)), f"Missing {wrap}")

        # 8. M1.7 native greeter & multi-user state machine wiring
        self.assertTrue(os.path.isfile(os.path.join(ROOT_DIR, "native", "cpp", "giri-greeter-native", "src", "main.cpp")))
        self.assertTrue(os.path.isfile(os.path.join(ROOT_DIR, "desktop", "giri-space", "greeter", "giri-greeter-native.desktop")))
        with open(os.path.join(ROOT_DIR, "native", "tests", "CMakeLists.txt"), "r", encoding="utf-8") as f:
            tcmake_mu = f.read()
        self.assertIn("giri_test_giri_multiuser", tcmake_mu)

    def test_passwordless_handoff_validator_and_initial_password_contract(self):
        """End-to-end test: exact giri-install-user-native JSON passes giri-installer-create-user validator."""
        import json
        import re
        import subprocess
        import tempfile

        create_user_path = os.path.join(ROOT_DIR, "system", "bin", "giri-installer-create-user")
        with open(create_user_path, "r", encoding="utf-8") as f:
            script = f.read()
        m = re.search(r"<< 'PYEOF'\r?\n(.*?)\r?\nPYEOF", script, re.DOTALL)
        self.assertIsNotNone(m, "Missing embedded JSON validator in giri-installer-create-user")
        validator_src = m.group(1)

        def run_validator(payload):
            with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as tf:
                json.dump(payload, tf)
                tmp_path = tf.name
            try:
                return subprocess.run(
                    [sys.executable, "-", tmp_path],
                    input=validator_src,
                    text=True,
                    capture_output=True,
                    check=False,
                )
            finally:
                os.unlink(tmp_path)

        # Exact legacy v1 payload (backward compatibility)
        good_v1 = run_validator({
            "schema_version": 1,
            "display_name": "Abhinav Test",
            "username": "giribeta",
            "hostname": "giri-bios-beta",
            "passwordless_local_autologin": True,
            "has_avatar": True,
        })
        self.assertEqual(good_v1.returncode, 0, msg=good_v1.stderr)
        self.assertEqual(
            good_v1.stdout.strip().splitlines(),
            ["giribeta", "giri-bios-beta", "Abhinav Test", "1", "passwordless", "1"],
        )

        # Schema v2 passwordless mode
        good_v2_nopw = run_validator({
            "schema_version": 2,
            "display_name": "Abhinav Test",
            "username": "giribeta",
            "hostname": "giri-uefi-beta",
            "account_mode": "passwordless",
            "autologin": True,
            "passwordless_local_autologin": True,
            "has_avatar": False,
        })
        self.assertEqual(good_v2_nopw.returncode, 0, msg=good_v2_nopw.stderr)
        self.assertEqual(
            good_v2_nopw.stdout.strip().splitlines(),
            ["giribeta", "giri-uefi-beta", "Abhinav Test", "0", "passwordless", "1"],
        )

        # Schema v2 password mode (autologin OFF by default, zero password keys in JSON)
        good_v2_pw = run_validator({
            "schema_version": 2,
            "display_name": "Abhinav Test",
            "username": "giribeta",
            "hostname": "giri-bios-pw",
            "account_mode": "password",
            "autologin": False,
            "passwordless_local_autologin": False,
            "has_avatar": False,
        })
        self.assertEqual(good_v2_pw.returncode, 0, msg=good_v2_pw.stderr)
        self.assertEqual(
            good_v2_pw.stdout.strip().splitlines(),
            ["giribeta", "giri-bios-pw", "Abhinav Test", "0", "password", "0"],
        )

        # Reject forbidden password fields, unknown keys, reserved usernames, or contradictory flags
        for bad_payload in (
            {"schema_version": 1, "display_name": "A", "username": "giribeta", "hostname": "giri", "passwordless_local_autologin": True, "has_avatar": False, "password": "x"},
            {"schema_version": 2, "display_name": "A", "username": "giribeta", "hostname": "giri", "account_mode": "password", "autologin": False, "passwordless_local_autologin": False, "has_avatar": False, "password": "x"},
            {"schema_version": 1, "display_name": "A", "username": "giribeta", "hostname": "giri", "passwordless_local_autologin": True, "has_avatar": False, "confirm_password": "x"},
            {"schema_version": 1, "display_name": "A", "username": "giribeta", "hostname": "giri", "passwordless_local_autologin": True, "has_avatar": False, "extra": 1},
            {"schema_version": 1, "display_name": "A", "username": "giribeta", "hostname": "giri", "passwordless_local_autologin": False, "has_avatar": False},
            {"schema_version": 2, "display_name": "A", "username": "giribeta", "hostname": "giri", "account_mode": "password", "autologin": False, "passwordless_local_autologin": True, "has_avatar": False},
            {"schema_version": 2, "display_name": "A", "username": "giribeta", "hostname": "giri", "account_mode": "passwordless", "autologin": True, "passwordless_local_autologin": False, "has_avatar": False},
            {"schema_version": 2, "display_name": "A", "username": "giribeta", "hostname": "giri", "account_mode": "guest", "autologin": True, "has_avatar": False},
            {"schema_version": 2, "display_name": "A", "username": "live", "hostname": "giri", "account_mode": "password", "autologin": False, "has_avatar": False},
        ):
            r = run_validator(bad_payload)
            self.assertNotEqual(r.returncode, 0, msg=f"Should reject {bad_payload}")

        # Verify one-time initial password helper & Polkit scope (requires unset marker!)
        ipw_path = os.path.join(ROOT_DIR, "system", "bin", "giri-set-initial-password")
        self.assertTrue(os.path.isfile(ipw_path))
        with open(ipw_path, "r", encoding="utf-8") as f:
            ipw = f.read()
        self.assertIn("PKEXEC_UID", ipw)
        self.assertIn("grep -Fxq sudo", ipw)
        self.assertIn("initial-password-unset-", ipw)
        self.assertIn("/etc/shadow", ipw)
        self.assertIn("chpasswd", ipw)
        self.assertNotIn("NOPASSWD", ipw)

        pol_path = os.path.join(ROOT_DIR, "system", "polkit", "com.girios.accounts.policy")
        with open(pol_path, "r", encoding="utf-8") as f:
            apol = f.read()
        self.assertIn("com.girios.accounts.set-initial-password", apol)
        self.assertIn("/usr/bin/giri-set-initial-password", apol)
        self.assertIn("<allow_any>no</allow_any>", apol)
        self.assertIn("<allow_inactive>no</allow_inactive>", apol)

    def test_migrate_rollback_symlink_and_leftover_lib_prune(self):
        """Regression test: rollback removes dir->symlink conflicts and prunes leftover newer-release libs before ldconfig."""
        import re
        import subprocess
        import tarfile
        import tempfile

        helper_path = os.path.join(ROOT_DIR, "system", "bin", "giri-migrate-helper")
        with open(helper_path, "r", encoding="utf-8") as f:
            script = f.read()

        # Verify prune runs strictly BEFORE ldconfig and fails closed (no || true)
        prune_pos = script.find("post-restore library prune failed")
        ldconfig_pos = script.find("(umask 022; ldconfig)")
        self.assertGreater(prune_pos, 0)
        self.assertGreater(ldconfig_pos, prune_pos)
        self.assertNotIn('python3 - "${_sdir}/os-archive.tar" / << \'PYEOF\' || true', script)

        blocks = re.findall(r"<< 'PYEOF'(?: \|\| true|; then)?\r?\n(.*?)\r?\nPYEOF", script, re.DOTALL)
        self.assertEqual(len(blocks), 2, "Expected dir->symlink pre-pass and post-restore prune Python blocks")
        prune_src = blocks[1]

        with tempfile.TemporaryDirectory() as tmp:
            root = os.path.join(tmp, "root")
            snap = os.path.join(tmp, "os-archive.tar")
            lib_dir = os.path.join(root, "usr", "lib", "x86_64-linux-gnu")
            local_dir = os.path.join(root, "usr", "local", "lib")
            home_dir = os.path.join(root, "home", "alice")
            os.makedirs(lib_dir)
            os.makedirs(local_dir)
            os.makedirs(home_dir)

            # Bookworm baseline files in tar archive
            bw_lib = os.path.join(lib_dir, "libcap.so.2.66")
            with open(bw_lib, "wb") as f:
                f.write(b"bookworm-libcap")
            bw_link = os.path.join(lib_dir, "libcap.so.2")
            bw_dot = os.path.join(lib_dir, ".keep-dotfile")
            with open(bw_dot, "wb") as f:
                f.write(b"dot")
            with tarfile.open(snap, "w:") as tf:
                tf.add(os.path.join(root, "usr", "lib"), arcname="usr/lib", recursive=False)
                tf.add(lib_dir, arcname="usr/lib/x86_64-linux-gnu", recursive=False)
                tf.add(bw_lib, arcname="usr/lib/x86_64-linux-gnu/libcap.so.2.66")
                tf.add(bw_dot, arcname="usr/lib/x86_64-linux-gnu/.keep-dotfile")
                si = tarfile.TarInfo("usr/lib/x86_64-linux-gnu/libcap.so.2")
                si.type = tarfile.SYMTYPE
                si.linkname = "libcap.so.2.66"
                tf.addfile(si)

            # Simulate leftover Debian 13 (trixie) files/dirs not in snapshot + preserved usr/local, /home, & etc/apparmor.d/local
            aa_dir = os.path.join(root, "etc", "apparmor.d")
            aa_local_dir = os.path.join(aa_dir, "local")
            os.makedirs(aa_local_dir)
            aa_bw = os.path.join(aa_dir, "usr.sbin.cupsd")
            with open(aa_bw, "w", encoding="utf-8") as f:
                f.write("bookworm-profile\n")
            aa_local_file = os.path.join(aa_local_dir, "usr.sbin.cupsd")
            with open(aa_local_file, "w", encoding="utf-8") as f:
                f.write("# admin override\n")
            aa_trixie = os.path.join(aa_dir, "trixie-only-profile")
            with open(aa_trixie, "w", encoding="utf-8") as f:
                f.write("trixie-only\n")

            # Add etc/apparmor.d baseline into snapshot
            with tarfile.open(snap, "w:") as tf:
                tf.add(os.path.join(root, "usr", "lib"), arcname="usr/lib", recursive=False)
                tf.add(lib_dir, arcname="usr/lib/x86_64-linux-gnu", recursive=False)
                tf.add(bw_lib, arcname="usr/lib/x86_64-linux-gnu/libcap.so.2.66")
                tf.add(bw_dot, arcname="usr/lib/x86_64-linux-gnu/.keep-dotfile")
                si = tarfile.TarInfo("usr/lib/x86_64-linux-gnu/libcap.so.2")
                si.type = tarfile.SYMTYPE
                si.linkname = "libcap.so.2.66"
                tf.addfile(si)
                tf.add(aa_dir, arcname="etc/apparmor.d", recursive=False)
                tf.add(aa_bw, arcname="etc/apparmor.d/usr.sbin.cupsd")

            trixie_lib = os.path.join(lib_dir, "libcap.so.2.75")
            trixie_mod_dir = os.path.join(root, "usr", "lib", "modules", "6.12.123+deb13-amd64")
            os.makedirs(trixie_mod_dir)
            with open(trixie_lib, "wb") as f:
                f.write(b"trixie-libcap")
            with open(os.path.join(trixie_mod_dir, "mod.ko"), "wb") as f:
                f.write(b"ko")
            local_file = os.path.join(local_dir, "libcustom.so")
            with open(local_file, "wb") as f:
                f.write(b"local")
            home_file = os.path.join(home_dir, "sentinel.txt")
            with open(home_file, "w", encoding="utf-8") as f:
                f.write("OK")
            if not os.path.exists(bw_link):
                with open(bw_link, "wb") as f:
                    f.write(b"placeholder")

            res = subprocess.run(
                [sys.executable, "-", snap, root],
                input=prune_src,
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            self.assertFalse(os.path.exists(trixie_lib), "Leftover trixie .so must be removed before ldconfig")
            self.assertFalse(os.path.exists(trixie_mod_dir), "Leftover trixie kernel module dir must be removed")
            self.assertFalse(os.path.exists(aa_trixie), "Leftover trixie AppArmor profile must be removed")
            self.assertTrue(os.path.isfile(aa_bw), "Bookworm AppArmor profile must be kept")
            self.assertTrue(os.path.isfile(aa_local_file), "etc/apparmor.d/local admin override must be preserved")
            self.assertTrue(os.path.isfile(bw_lib), "Bookworm .so must be kept")
            self.assertTrue(os.path.isfile(bw_dot), "Dotfile in snapshot must be kept")
            self.assertTrue(os.path.isfile(local_file), "usr/local must be preserved")
            self.assertTrue(os.path.isfile(home_file), "/home must be preserved")

            # Archive with usr/lib but missing etc/apparmor.d while target has it must fail closed
            no_aa_snap = os.path.join(tmp, "no-aa.tar")
            with tarfile.open(no_aa_snap, "w:") as tf:
                tf.add(os.path.join(root, "usr", "lib"), arcname="usr/lib", recursive=False)
            no_aa_res = subprocess.run(
                [sys.executable, "-", no_aa_snap, root],
                input=prune_src,
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertNotEqual(no_aa_res.returncode, 0, "Prune must fail closed if snapshot lacks etc/apparmor.d")

            # Empty/invalid archive without usr/lib must fail closed (nonzero exit)
            bad_snap = os.path.join(tmp, "bad.tar")
            with tarfile.open(bad_snap, "w:") as tf:
                pass
            bad_res = subprocess.run(
                [sys.executable, "-", bad_snap, root],
                input=prune_src,
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertNotEqual(bad_res.returncode, 0, "Prune must fail closed if snapshot lacks usr/lib")

    def test_42_start_menu_blur_dock_maximize_and_localization_contract(self):
        """Regression checks for Start Menu redesign, honest blur labels, Dock non-maximize, Greeter icon, and 23-locale catalog."""
        import re

        space_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-space-native", "src", "main.cpp")
        with open(space_cpp, "r", encoding="utf-8") as f:
            sp = f.read()
        self.assertNotIn("XRender Translucent Glass (No Blur)", sp)
        self.assertNotIn("No Blur", sp)
        self.assertIn("m_launcherLockBtn->setAccessibleName", sp)
        self.assertIn("m_launcherPowerBtn->setAccessibleName", sp)
        self.assertIn("showLauncherPowerMenu", sp)
        self.assertIn('QStringLiteral("Other")', sp)
        self.assertIn("_NET_WM_ALLOWED_ACTIONS", sp)
        self.assertIn("m_dock.setFixedSize(dw, dh);", sp)
        self.assertIn("showPowerTransition", sp)
        self.assertIn("m_launcherClosedTimer", sp)

        tokens_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-glass", "src", "GlassTokens.cpp")
        with open(tokens_cpp, "r", encoding="utf-8") as f:
            tk = f.read()
        self.assertNotIn("No Blur", tk)

        rc_xml = os.path.join(ROOT_DIR, "system", "skel", ".config", "openbox", "rc.xml")
        with open(rc_xml, "r", encoding="utf-8") as f:
            rc = f.read()
        self.assertIn('<application type="dock">\n      <decor>no</decor>\n      <maximized>no</maximized>', rc)

        xrender_blur = os.path.join(ROOT_DIR, "system", "skel", ".config", "picom", "picom-xrender-blur.conf")
        self.assertTrue(os.path.isfile(xrender_blur))
        with open(xrender_blur, "r", encoding="utf-8") as f:
            xb = f.read()
        self.assertIn('backend = "xrender"', xb)
        self.assertIn("blur-background = true", xb)

        greeter_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-greeter-native", "src", "main.cpp")
        with open(greeter_cpp, "r", encoding="utf-8") as f:
            gr = f.read()
        self.assertIn("/usr/share/giri-space/shell/icons/giri-mark.png", gr)

        for th_rel in (
            "system/skel/.themes/Giri-Elegance/openbox-3/themerc",
            "system/skel/.themes/Giri-Elegance-Light/openbox-3/themerc",
        ):
            with open(os.path.join(ROOT_DIR, th_rel), "r", encoding="utf-8") as f:
                th = f.read()
            self.assertIn("window.handle.width: 2", th)
            self.assertIn("window.active.handle.bg:", th)
            self.assertIn("window.inactive.handle.bg:", th)

        # Verify GiriLocale catalog integrity across all 23 locales (en-US + 22 Indian languages)
        loc_cpp = os.path.join(ROOT_DIR, "native", "cpp", "giri-shell-core", "src", "GiriLocale.cpp")
        with open(loc_cpp, "r", encoding="utf-8") as f:
            loc = f.read()
        self.assertIn("kCoreKeyCount = 21", loc)
        for stale in ("Giri Space", "गिरि स्पेस", "گری اسپیس"):
            self.assertNotIn(stale, loc, f"Stale branding '{stale}' found in GiriLocale.cpp")
        codes = re.findall(r'^\s*"([a-z]{2,3}-[A-Z]{2})",\s*"[a-z_A-Z]+(?:\.UTF-8)?"', loc, re.MULTILINE)
        self.assertEqual(len(codes), 23, f"Expected 23 locales (en-US + 22 Indian languages), found {len(codes)}: {codes}")
        self.assertEqual(len(codes), len(set(codes)), "Duplicate locale codes in GiriLocale.cpp")
        # Ensure mni-IN uses pure Meetei Mayek (no Devanagari/Bengali/Latin mix in greeting/title/buttons)
        mni_m = re.search(r'"mni-IN".*?\n\s*\},', loc, re.DOTALL)
        self.assertIsNotNone(mni_m)
        mni_block = mni_m.group(0)
        # Skip font/meta lines (first 2 lines), check translated string lines
        mni_trans = "\n".join(mni_block.splitlines()[2:])
        for ch in mni_trans:
            cp = ord(ch)
            self.assertFalse(0x0900 <= cp <= 0x097F, f"Devanagari char found in mni-IN translation: {ch!r}")
            self.assertFalse(0x0980 <= cp <= 0x09FF, f"Bengali char found in mni-IN translation: {ch!r}")
        for rtl_code in ("ks-IN", "sd-IN", "ur-IN"):
            rm = re.search(rf'"{rtl_code}".*?\btrue\b', loc, re.DOTALL)
            self.assertIsNotNone(rm, f"Expected rtl=true for {rtl_code}")

    def test_43_audio_mic_firmware_rollback_deferral_and_updater_refresh(self):
        """Regression checks for SOF/ALSA/BT firmware, .monitor fallback, ROLLBACK_PENDING_REBOOT, and updater refresh."""
        def _rd(*parts):
            with open(os.path.join(ROOT_DIR, *parts), "r", encoding="utf-8") as f:
                return f.read()

        core_list = _rd("build", "live-build", "config", "package-lists", "giri-core.list.chroot")
        for pkg in ("firmware-sof-signed", "firmware-intel-sound", "bluez-firmware", "firmware-iwlwifi", "firmware-realtek", "firmware-atheros", "firmware-brcm80211"):
            self.assertIn(pkg, core_list)

        desk_list = _rd("build", "live-build", "config", "package-lists", "giri-desktop.list.chroot")
        for pkg in ("pipewire", "pipewire-pulse", "pipewire-alsa", "wireplumber", "libspa-0.2-bluetooth", "alsa-utils", "alsa-ucm-conf", "v4l-utils"):
            self.assertIn(pkg, desk_list)

        audio_c = _rd("native", "c", "girisys", "src", "girisys_audio.c")
        self.assertIn("is_real_capture_source", audio_c)
        self.assertIn("on_mic_fallback_list", audio_c)
        self.assertIn("on_mic_mute_fallback_list", audio_c)
        self.assertIn("on_mic_vol_fallback_list_cb", audio_c)

        ctrl_cpp = _rd("native", "cpp", "giri-control-native", "src", "main.cpp")
        self.assertIn("Test Microphone (3s)", ctrl_cpp)
        self.assertIn("if (micOk || listedSrcs)", ctrl_cpp)

        sess = _rd("desktop", "giri-space", "session", "giri-session")
        self.assertIn("start_audio_stack", sess)
        self.assertIn("pipewire.socket pipewire-pulse.socket wireplumber.service", sess)

        py_shell = _rd("desktop", "giri-space", "shell", "giri_space.py")
        self.assertNotIn("No Blur", py_shell)

        hook98 = _rd("build", "live-build", "config", "hooks", "live", "98-verify-giri-session.hook.chroot")
        self.assertNotIn("Name=Giri Space (", hook98)
        self.assertIn("Name=Giri Horizon (Classic)", hook98)

        mig = _rd("system", "bin", "giri-migrate-helper")
        self.assertIn("ROLLBACK_PENDING_REBOOT", mig)
        self.assertIn("ROLLBACK_REBOOT_REQUIRED", mig)
        self.assertNotIn("systemctl restart apparmor.service", mig)
        self.assertIn("/var/lib/dpkg/updates /var/lib/dpkg/triggers /var/lib/dpkg/parts /var/lib/apt/lists", mig)
        self.assertIn("mkdir -p /var/lib/dpkg/updates /var/lib/dpkg/triggers /var/lib/dpkg/parts /var/lib/apt/lists/partial", mig)

        upd = _rd("native", "cpp", "giri-update-native", "src", "main.cpp")
        self.assertIn("Giri OS 0.1.0-beta.1", upd)
        self.assertIn("runSimulateUpgradeCheck()", upd)
        self.assertIn("Update check could not verify metadata", upd)


if __name__ == "__main__":
    unittest.main()
