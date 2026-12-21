#!/usr/bin/env python3
"""
Giri OS — Automated Headless ISO Boot Smoke Test (BIOS & UEFI)
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Audits ISO contents via xorriso and executes real headless QEMU boot tests
for both Legacy BIOS and UEFI (OVMF) firmware when available.
Never emits PASS on missing boot artifacts or an empty serial log.
"""

import os
import sys
import shutil
import subprocess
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


def run_qemu_mode(qemu_bin: str, iso_path: Path, log_path: Path, mode: str, ovmf_path: Path | None = None, timeout_s: int = 35) -> dict:
    """Boot the ISO in QEMU for either 'bios' or 'uefi' mode and inspect real serial evidence."""
    cmd = [
        qemu_bin,
        "-m", "2048",
        "-smp", "2",
        "-cdrom", str(iso_path),
        "-boot", "d",
        "-display", "none",
        "-serial", f"file:{log_path}",
        "-no-reboot",
    ]
    if mode == "uefi":
        if not ovmf_path:
            return {"mode": "uefi", "status": "NOT TESTED", "reason": "OVMF firmware image not installed", "log_bytes": 0}
        cmd.extend(["-drive", f"if=pflash,format=raw,readonly=on,file={ovmf_path}"])

    if os.path.exists("/dev/kvm") and os.access("/dev/kvm", os.R_OK | os.W_OK):
        cmd.extend(["-enable-kvm", "-cpu", "host"])

    if log_path.exists():
        try:
            log_path.unlink()
        except OSError:
            pass

    start = time.time()
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    crashed = False
    exit_code = 0
    try:
        proc.communicate(timeout=timeout_s)
        exit_code = proc.returncode or 0
        # Early non-zero exit before timeout indicates firmware/QEMU failure
        crashed = exit_code != 0
    except subprocess.TimeoutExpired:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()

    elapsed = time.time() - start
    log_text = log_path.read_text(encoding="utf-8", errors="ignore") if log_path.exists() else ""
    log_bytes = len(log_text.encode("utf-8"))

    if crashed:
        return {
            "mode": mode,
            "status": "FAIL",
            "reason": f"QEMU exited with code {exit_code} after {elapsed:.1f}s",
            "log_bytes": log_bytes,
        }

    # Look for real firmware/bootloader/kernel markers on serial if present.
    # Standard live ISO kernel cmdline uses quiet splash without console=ttyS0,
    # so a running QEMU without serial text is honestly reported as PARTIAL, not PASS.
    markers = ("GRUB", "ISOLINUX", "SYSLINUX", "Linux version", "Decompressing Linux", "EFI stub", "BdsDxe")
    matched = [m for m in markers if m.lower() in log_text.lower()]
    if matched:
        return {
            "mode": mode,
            "status": "PASS",
            "reason": f"Verified markers on serial ({', '.join(matched)}) in {elapsed:.1f}s",
            "log_bytes": log_bytes,
        }
    return {
        "mode": mode,
        "status": "PARTIAL",
        "reason": f"QEMU stayed alive {elapsed:.1f}s without crash, but serial log has no boot markers ({log_bytes} bytes; ISO cmdline lacks console=ttyS0)",
        "log_bytes": log_bytes,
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

    ovmf = find_ovmf_code()
    bios_res = run_qemu_mode(qemu_bin, iso_path, releases_dir / "qemu-boot.log", "bios")
    uefi_res = run_qemu_mode(qemu_bin, iso_path, releases_dir / "qemu-uefi-boot.log", "uefi", ovmf)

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
