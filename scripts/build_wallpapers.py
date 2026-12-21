#!/usr/bin/env python3
"""
Giri OS 0.1 Beta — Official Wallpaper Integration Pipeline
Author: Abhinav Giri / Giri OS Core Engineering Team
License: GPL-3.0-or-later

Integrates the user-supplied Giri OS wallpaper collection byte-for-byte
(zero recompression, zero color alteration, zero unintended cropping),
generates aspect-preserving thumbnails (384x216) and previews (960x540),
removes obsolete legacy wallpaper files inside branding/wallpapers/, and
writes portable metadata manifests with wallpaper_001.png as the official default.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Tuple

from PIL import Image

PROJECT_ROOT = Path(__file__).resolve().parent.parent
WALLPAPER_DIR = PROJECT_ROOT / "branding" / "wallpapers"
THUMBNAILS_DIR = WALLPAPER_DIR / "thumbnails"
PREVIEWS_DIR = WALLPAPER_DIR / "previews"

INSTALL_BASE_DIR = "/usr/share/backgrounds/giri-os"
DEFAULT_WALLPAPER_FILENAME = "wallpaper_001.png"

THUMB_MAX_SIZE = (384, 216)
PREVIEW_MAX_SIZE = (960, 540)

SUPPORTED_EXTENSIONS = {".png", ".jpg", ".jpeg", ".webp"}


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def canonicalize_filename(raw_name: str) -> str:
    """Normalize supplied filenames like 'wallaper_001.png' -> 'wallpaper_001.png'."""
    stem = Path(raw_name).stem.lower()
    ext = Path(raw_name).suffix.lower()
    match = re.fullmatch(r"wallp?aper_?(\d+)", stem)
    if match:
        num = int(match.group(1))
        return f"wallpaper_{num:03d}{ext}"
    # Fallback: safe lowercase slug preserving original stem words
    slug = re.sub(r"[^a-z0-9]+", "_", stem).strip("_")
    return f"{slug}{ext}"


def format_display_name(canonical_name: str) -> str:
    stem = Path(canonical_name).stem
    match = re.fullmatch(r"wallpaper_(\d+)", stem)
    if match:
        return f"Wallpaper {int(match.group(1)):03d}"
    return stem.replace("_", " ").replace("-", " ").title()


def compute_aspect_ratio(width: int, height: int) -> str:
    if width * 9 == height * 16:
        return "16:9"
    if width * 10 == height * 16:
        return "16:10"
    if width * 3 == height * 4:
        return "4:3"
    if width * 9 == height * 21:
        return "21:9"
    # Reduce integer fraction
    from math import gcd

    g = gcd(width, height) if width and height else 1
    return f"{width // g}:{height // g}"


def discover_source_files(source_dir: Path) -> List[Path]:
    files = [
        p
        for p in sorted(source_dir.iterdir(), key=lambda x: x.name.lower())
        if p.is_file() and p.suffix.lower() in SUPPORTED_EXTENSIONS
    ]
    return files


def clear_directory_files(directory: Path, keep_names: set[str]) -> List[str]:
    removed: List[str] = []
    if not directory.exists():
        return removed
    for entry in sorted(directory.iterdir()):
        if entry.is_file() and entry.name not in keep_names:
            removed.append(str(entry.relative_to(WALLPAPER_DIR)))
            entry.unlink()
    return removed


def integrate_wallpapers(source_dir: Path) -> List[Dict[str, object]]:
    if not source_dir.is_dir():
        raise FileNotFoundError(f"Source wallpaper directory does not exist: {source_dir}")

    sources = discover_source_files(source_dir)
    if not sources:
        raise ValueError(f"No supported wallpaper images found in: {source_dir}")

    WALLPAPER_DIR.mkdir(parents=True, exist_ok=True)
    THUMBNAILS_DIR.mkdir(parents=True, exist_ok=True)
    PREVIEWS_DIR.mkdir(parents=True, exist_ok=True)

    # Plan canonical mapping and detect duplicates
    planned: List[Tuple[Path, str]] = []
    seen_targets: set[str] = set()
    for src in sources:
        canonical = canonicalize_filename(src.name)
        if canonical in seen_targets:
            raise ValueError(f"Duplicate canonical wallpaper filename detected: {canonical} (from {src.name})")
        seen_targets.add(canonical)
        planned.append((src, canonical))

    # Ensure default wallpaper_001 exists in planned set
    if DEFAULT_WALLPAPER_FILENAME not in seen_targets:
        raise ValueError(
            f"Required official default wallpaper '{DEFAULT_WALLPAPER_FILENAME}' not found in {source_dir}"
        )

    # Sort canonically so wallpaper_001 is first
    planned.sort(key=lambda item: item[1])

    # Remove obsolete files inside branding/wallpapers/, thumbnails/, and previews/
    keep_root = seen_targets | {"wallpaper-metadata.json", "wallpapers.json"}
    removed_files = []
    removed_files.extend(clear_directory_files(WALLPAPER_DIR, keep_root))
    removed_files.extend(clear_directory_files(THUMBNAILS_DIR, seen_targets))
    removed_files.extend(clear_directory_files(PREVIEWS_DIR, seen_targets))

    if removed_files:
        print(f"[+] Removed {len(removed_files)} obsolete wallpaper asset(s):")
        for rel in removed_files:
            print(f"    - {rel}")

    metadata: List[Dict[str, object]] = []
    for src_path, canonical_name in planned:
        dst_path = WALLPAPER_DIR / canonical_name
        thumb_path = THUMBNAILS_DIR / canonical_name
        preview_path = PREVIEWS_DIR / canonical_name

        # Validate image integrity before copying
        with Image.open(src_path) as check_im:
            check_im.verify()

        # Byte-for-byte copy to preserve original visual quality, color, and resolution
        if src_path.resolve() != dst_path.resolve():
            shutil.copy2(src_path, dst_path)

        src_sha = sha256_file(src_path)
        dst_sha = sha256_file(dst_path)
        if src_sha != dst_sha:
            raise RuntimeError(f"SHA-256 verification failed for {canonical_name}")

        with Image.open(dst_path) as im:
            width, height = im.size
            fmt = im.format or dst_path.suffix.lstrip(".").upper()
            color_mode = im.mode
            aspect_ratio = compute_aspect_ratio(width, height)

            rgb = im.convert("RGB")
            thumb = rgb.copy()
            thumb.thumbnail(THUMB_MAX_SIZE, Image.Resampling.LANCZOS)
            thumb.save(thumb_path, format="PNG", optimize=True)

            preview = rgb.copy()
            preview.thumbnail(PREVIEW_MAX_SIZE, Image.Resampling.LANCZOS)
            preview.save(preview_path, format="PNG", optimize=True)

        stem = Path(canonical_name).stem
        wid = stem.replace("_", "-")
        is_default = canonical_name == DEFAULT_WALLPAPER_FILENAME

        metadata.append(
            {
                "id": wid,
                "name": format_display_name(canonical_name),
                "filename": canonical_name,
                "source_filename": src_path.name,
                "category": "Official Default" if is_default else "Giri OS Collection",
                "description": (
                    "Official default wallpaper for Giri OS 0.1 Beta."
                    if is_default
                    else "Official Giri OS 0.1 Beta wallpaper collection."
                ),
                "theme_compatibility": "All",
                "is_official_default": is_default,
                "aspect_ratio": aspect_ratio,
                "resolution": f"{width}x{height}",
                "original_resolution": f"{width}x{height}",
                "format": fmt,
                "color_mode": color_mode,
                "file_size_bytes": dst_path.stat().st_size,
                "sha256": dst_sha,
                "install_path": f"{INSTALL_BASE_DIR}/{canonical_name}",
                "thumb_install_path": f"{INSTALL_BASE_DIR}/thumbnails/{canonical_name}",
                "preview_install_path": f"{INSTALL_BASE_DIR}/previews/{canonical_name}",
                "file_path": f"branding/wallpapers/{canonical_name}",
                "thumb_path": f"branding/wallpapers/thumbnails/{canonical_name}",
                "preview_path": f"branding/wallpapers/previews/{canonical_name}",
            }
        )
        print(
            f"[+] Integrated {canonical_name} (from {src_path.name}) "
            f"[{width}x{height} {aspect_ratio}, {dst_path.stat().st_size:,} B, default={is_default}]"
        )

    for manifest_name in ("wallpaper-metadata.json", "wallpapers.json"):
        manifest_path = WALLPAPER_DIR / manifest_name
        manifest_path.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
        print(f"[+] Wrote {manifest_path.relative_to(PROJECT_ROOT)}")

    return metadata


def main() -> int:
    parser = argparse.ArgumentParser(description="Giri OS 0.1 Beta wallpaper integration pipeline")
    parser.add_argument(
        "--source",
        type=Path,
        default=None,
        help="Directory containing supplied wallpaper image files.",
    )
    args = parser.parse_args()

    source_dir = args.source
    if source_dir is None:
        default_windows_dir = Path(r"C:\Users\abhin\Desktop\giri-os-arts")
        if default_windows_dir.is_dir():
            source_dir = default_windows_dir
        else:
            source_dir = WALLPAPER_DIR

    metadata = integrate_wallpapers(source_dir)
    print(f"[+] SUCCESS: {len(metadata)} official wallpaper(s) integrated.")
    print(f"[+] Official default: {INSTALL_BASE_DIR}/{DEFAULT_WALLPAPER_FILENAME}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
