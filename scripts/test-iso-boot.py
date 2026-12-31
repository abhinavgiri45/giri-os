#!/usr/bin/env python3
"""
Giri OS — Automated Headless ISO Boot Smoke Test (BIOS & UEFI + QMP Screendump)
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Audits ISO contents via xorriso and executes real headless QEMU boot tests
for both Legacy BIOS (SeaBIOS) and UEFI (OVMF) firmware when available.
Captures genuine VGA framebuffer screenshots via QMP screendump (PPM -> PNG)
when supported so boot evidence can be visually inspected without claiming
early GRUB/firmware output proves a full graphical desktop boot.
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path


def run_xorriso_audit(xorriso_bin: str, iso_path: Path) -> dict:
    """Strictly verify required /live and EFI boot artifacts inside the ISO."""
    result = {"ok": True, "errors": [], "live_ls": "", "efi_ls": ""}
    try:
        res_live = subprocess.run(
            [xorriso_bin, "-indev", str(iso_path), "-ls", "/live"],
            capture_output=True, text=True, timeout=30
        )
        result["live_ls"] = (res_live.stdout or "") + (res_live.stderr or "")
        for required in ("vmlinuz", "initrd.img", "filesystem.squashfs"):
            if required not in result["live_ls"]:
                result["ok"] = False
                result["errors"].append(f"Missing /live/{required} inside ISO")

        res_efi = subprocess.run(
            [xorriso_bin, "-indev", str(iso_path), "-find", "/", "-name", "BOOTX64.EFI"],
            capture_output=True, text=True, timeout=30
        )
        result["efi_ls"] = (res_efi.stdout or "") + (res_efi.stderr or "")
        if "bootx64.efi" not in result["efi_ls"].lower():
            res_efi_ls = subprocess.run(
                [xorriso_bin, "-indev", str(iso_path), "-ls", "/EFI/BOOT"],
                capture_output=True, text=True, timeout=30
            )
            result["efi_ls"] += "\n" + (res_efi_ls.stdout or "") + (res_efi_ls.stderr or "")
        if "bootx64.efi" not in result["efi_ls"].lower():
            result["ok"] = False
            result["errors"].append("Missing EFI/BOOT/BOOTX64.EFI inside ISO")
    except Exception as exc:
        result["ok"] = False
        result["errors"].append(f"xorriso audit failed: {exc}")
    return result


def find_ovmf_code() -> Path | None:
    """Locate a Debian/Ubuntu UEFI OVMF firmware image."""
    for candidate in (
        "/usr/share/OVMF/OVMF_CODE_4M.fd",
        "/usr/share/OVMF/OVMF_CODE.fd",
        "/usr/share/ovmf/OVMF.fd",
        "/usr/share/qemu/OVMF.fd",
    ):
        p = Path(candidate)
        if p.is_file():
            return p
    return None


def qmp_screendump(qmp_sock: Path, ppm_path: Path, png_path: Path) -> bool:
    """Capture genuine QEMU VGA framebuffer via QMP screendump command."""
    if not qmp_sock.exists():
        return False
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(10.0)
    try:
        sock.connect(str(qmp_sock))
        # Read QMP greeting
        _ = sock.recv(4096)
        sock.sendall(b'{"execute":"qmp_capabilities"}\n')
        _ = sock.recv(4096)
        cmd = json.dumps({"execute": "screendump", "arguments": {"filename": str(ppm_path)}}) + "\n"
        sock.sendall(cmd.encode("utf-8"))
        resp = sock.recv(4096).decode("utf-8", errors="ignore")
        if '"return"' not in resp or not ppm_path.is_file() or ppm_path.stat().st_size == 0:
            return False
    except Exception:
        return False
    finally:
        try:
            sock.close()
        except OSError:
            pass

    try:
        from PIL import Image
        with Image.open(ppm_path) as im:
            im.save(png_path)
        try:
            ppm_path.unlink()
        except OSError:
            pass
        return png_path.is_file() and png_path.stat().st_size > 0
    except Exception:
        return ppm_path.is_file() and ppm_path.stat().st_size > 0


def run_qemu_mode(
    qemu_bin: str,
    iso_path: Path,
    log_path: Path,
    mode: str,
    ovmf_path: Path | None = None,
    timeout_s: int = 120,
    shot_dir: Path | None = None,
) -> dict:
    """Boot the ISO in QEMU for either 'bios' or 'uefi' mode, capturing serial & VGA evidence."""
    qmp_sock = log_path.with_suffix(".qmp.sock")
    if qmp_sock.exists():
        try:
            qmp_sock.unlink()
        except OSError:
            pass

    cmd = [
        qemu_bin,
        "-m", "2048",
        "-smp", "2",
        "-cdrom", str(iso_path),
        "-boot", "d",
        "-display", "none",
        "-vga", "std",
        "-serial", f"file:{log_path}",
        "-qmp", f"unix:{qmp_sock},server,nowait",
        "-no-reboot",
    ]
    if mode == "uefi":
        if not ovmf_path:
            return {"mode": "uefi", "status": "NOT TESTED", "reason": "OVMF firmware image not installed", "log_bytes": 0, "shots": []}
        cmd.extend(["-drive", f"if=pflash,format=raw,readonly=on,file={ovmf_path}"])

    if os.path.exists("/dev/kvm") and os.access("/dev/kvm", os.R_OK | os.W_OK):
        cmd.extend(["-enable-kvm", "-cpu", "host"])

    if log_path.exists():
        try:
            log_path.unlink()
        except OSError:
            pass

    shots = []
    start = time.time()
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    crashed = False
    exit_code = 0
    capture_points = (
        sorted({cp for cp in (20, 60, 115, 150, max(175, timeout_s - 5)) if 0 < cp < timeout_s} | ({max(1, timeout_s - 5)} if timeout_s > 10 else set()))
        if shot_dir
        else []
    )
    taken = set()

    try:
        while True:
            elapsed = time.time() - start
            rc = proc.poll()
            if rc is not None:
                exit_code = rc
                crashed = rc != 0
                break
            if elapsed >= timeout_s:
                break
            if shot_dir:
                for cp in capture_points:
                    if cp not in taken and elapsed >= cp:
                        taken.add(cp)
                        ppm = shot_dir / f"qemu-{mode}-{cp}s.ppm"
                        png = shot_dir / f"qemu-{mode}-{cp}s.png"
                        if qmp_screendump(qmp_sock, ppm, png):
                            shots.append(png.name if png.is_file() else ppm.name)
            time.sleep(1.0)
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
        if qmp_sock.exists():
            try:
                qmp_sock.unlink()
            except OSError:
                pass

    elapsed = time.time() - start
    log_text = log_path.read_text(encoding="utf-8", errors="ignore") if log_path.exists() else ""
    log_bytes = len(log_text.encode("utf-8"))

    if crashed:
        return {
            "mode": mode,
            "status": "FAIL",
            "reason": f"QEMU exited with code {exit_code} after {elapsed:.1f}s",
            "log_bytes": log_bytes,
            "shots": shots,
        }

    shot_note = f", VGA shots: {', '.join(shots)}" if shots else ", VGA shots: none"
    lower_log = log_text.lower()
    fatal_markers = (
        "configfile.mod",
        "not found.",
        "unknown command",
        "error: file",
        "kernel panic",
        "grub rescue>",
        "grub>",
    )
    matched_fatal = [m for m in fatal_markers if m in lower_log]
    if matched_fatal:
        return {
            "mode": mode,
            "status": "FAIL",
            "reason": f"Boot failure markers detected on serial ({', '.join(matched_fatal)}) in {elapsed:.1f}s{shot_note}",
            "log_bytes": log_bytes,
            "shots": shots,
        }

    # Firmware/bootloader banner alone (BdsDxe/GRUB) only proves firmware started, not OS boot.
    os_markers = ("Linux version", "Decompressing Linux", "EFI stub", "systemd", "giri-os login:", "Giri OS 0.1.0-beta.1")
    matched_os = [m for m in os_markers if m.lower() in lower_log]
    session_markers = ("lightdm", "giri-session", "giri-space-native")
    matched_session = [m for m in session_markers if m.lower() in lower_log]
    session_note = f", session markers: {', '.join(matched_session)}" if matched_session else ""
    early_markers = ("GRUB", "ISOLINUX", "SYSLINUX", "BdsDxe")
    matched_early = [m for m in early_markers if m.lower() in lower_log]
    if matched_os:
        return {
            "mode": mode,
            "status": "PASS",
            "reason": f"Verified OS boot markers ({', '.join(matched_os)}){session_note} in {elapsed:.1f}s{shot_note}",
            "log_bytes": log_bytes,
            "shots": shots,
        }
    if matched_early:
        return {
            "mode": mode,
            "status": "PARTIAL",
            "reason": f"Reached firmware/bootloader ({', '.join(matched_early)}) without fatal error in {elapsed:.1f}s; no kernel serial markers captured{shot_note}",
            "log_bytes": log_bytes,
            "shots": shots,
        }
    return {
        "mode": mode,
        "status": "PARTIAL",
        "reason": f"QEMU stayed alive {elapsed:.1f}s without crash; serial log {log_bytes} bytes (no kernel serial markers captured){shot_note}",
        "log_bytes": log_bytes,
        "shots": shots,
    }


def main():
    print("======================================================================")
    print("    GIRI OS — AUTOMATED ISO BOOT SMOKE TEST (BIOS & UEFI / OVMF)      ")
    print("======================================================================")

    script_dir = Path(__file__).resolve().parent
    project_root = script_dir.parent
    releases_dir = project_root / "releases"
    releases_dir.mkdir(parents=True, exist_ok=True)
    status_file = releases_dir / "BOOT-TEST-STATUS.txt"

    iso_candidates = list(releases_dir.glob("giri-os-*.iso"))
    if iso_candidates:
        iso_path = sorted(iso_candidates, key=lambda p: p.stat().st_mtime, reverse=True)[0]
    else:
        iso_path = releases_dir / "giri-os-0.1-genesis-v6-amd64.iso"

    if not iso_path.exists():
        print(f"[-] ERROR: Target ISO not found at {iso_path}")
        status_file.write_text("STATUS: FAIL\nREASON: ISO missing\n", encoding="utf-8")
        return 1

    iso_size = iso_path.stat().st_size
    print(f"[+] ISO Found: {iso_path.name} ({iso_size / (1024 * 1024):.2f} MB)")
    if iso_size < 100 * 1024 * 1024:
        print(f"[-] ERROR: ISO file size is suspiciously small: {iso_size} bytes")
        status_file.write_text(f"STATUS: FAIL\nREASON: Invalid ISO size {iso_size}\n", encoding="utf-8")
        return 1

    xorriso_bin = shutil.which("xorriso")
    if xorriso_bin:
        audit = run_xorriso_audit(xorriso_bin, iso_path)
        print(f"[+] xorriso /live audit:\n{audit['live_ls']}")
        if not audit["ok"]:
            for err in audit["errors"]:
                print(f"[-] AUDIT FAILURE: {err}")
            status_file.write_text(
                "STATUS: FAIL\nREASON: " + "; ".join(audit["errors"]) + "\n",
                encoding="utf-8",
            )
            return 1
        print("[+] xorriso verified /live/vmlinuz, /live/initrd.img, /live/filesystem.squashfs, and BOOTX64.EFI.")
    else:
        print("[*] Note: xorriso not installed; internal ISO structure audit skipped.")

    qemu_bin = shutil.which("qemu-system-x86_64")
    if not qemu_bin:
        print("[-] QEMU emulator ('qemu-system-x86_64') is not installed in PATH.")
        status_file.write_text(
            "STATUS: NOT TESTED\nBIOS: NOT TESTED\nUEFI: NOT TESTED\nREASON: qemu-system-x86_64 not present on runner\n",
            encoding="utf-8",
        )
        return 0

    boot_timeout = int(os.environ.get("GIRI_QEMU_TIMEOUT_S", "180"))
    ovmf = find_ovmf_code()
    bios_res = run_qemu_mode(qemu_bin, iso_path, releases_dir / "qemu-boot.log", "bios", None, boot_timeout, releases_dir)
    uefi_res = run_qemu_mode(qemu_bin, iso_path, releases_dir / "qemu-uefi-boot.log", "uefi", ovmf, boot_timeout, releases_dir)

    print(f"[+] BIOS result : {bios_res['status']} — {bios_res['reason']}")
    print(f"[+] UEFI result : {uefi_res['status']} — {uefi_res['reason']}")

    if bios_res["status"] == "FAIL" or uefi_res["status"] == "FAIL":
        overall = "FAIL"
        rc = 1
    elif bios_res["status"] == "PASS" and uefi_res["status"] == "PASS":
        overall = "PASS"
        rc = 0
    else:
        overall = "PARTIAL"
        rc = 0

    status_file.write_text(
        f"STATUS: {overall}\n"
        f"BIOS: {bios_res['status']} ({bios_res['reason']})\n"
        f"UEFI: {uefi_res['status']} ({uefi_res['reason']})\n",
        encoding="utf-8",
    )
    return rc


if __name__ == "__main__":
    sys.exit(main())
