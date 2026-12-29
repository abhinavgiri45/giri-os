"""
Giri OS GRUB Theme Asset Generator
Generates pixel-perfect PNG assets for GRUB gfxmenu featuring the official
four-pane geometric window logo (2x2 symmetrical formation).
"""

import os
import struct
import zlib
import math

def create_png(width, height, pixel_func, output_path):
    raw_data = bytearray()
    for y in range(height):
        raw_data.append(0)  # Filter type 0 (None)
        for x in range(width):
            r, g, b, a = pixel_func(x, y)
            raw_data.extend((r, g, b, a))
            
    compressed = zlib.compress(bytes(raw_data), level=9)
    
    png = bytearray()
    png.extend(b"\x89PNG\r\n\x1a\n")
    
    # IHDR
    ihdr_data = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    png.extend(struct.pack(">I", 13))
    png.extend(b"IHDR")
    png.extend(ihdr_data)
    png.extend(struct.pack(">I", zlib.crc32(b"IHDR" + ihdr_data)))
    
    # IDAT
    png.extend(struct.pack(">I", len(compressed)))
    png.extend(b"IDAT")
    png.extend(compressed)
    png.extend(struct.pack(">I", zlib.crc32(b"IDAT" + compressed)))
    
    # IEND
    png.extend(struct.pack(">I", 0))
    png.extend(b"IEND")
    png.extend(struct.pack(">I", zlib.crc32(b"IEND")))
    
    with open(output_path, "wb") as f:
        f.write(png)

def generate_assets(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    
    # 1. Background image (1920x1080)
    bg_path = os.path.join(out_dir, "background.png")
    print(f"Generating {bg_path} (1920x1080)...")
    def bg_pixel(x, y):
        # Clean minimalist deep navy/black gradient
        dx = (x - 960) / 960.0
        dy = (y - 500) / 540.0
        dist = math.sqrt(dx*dx + dy*dy)
        
        base_r = int(max(6, 16 - dist * 10))
        base_g = int(max(10, 22 - dist * 14))
        base_b = int(max(24, 48 - dist * 28))
        return (base_r, base_g, base_b, 255)
        
    create_png(1920, 1080, bg_pixel, bg_path)
    
    # 2. Header Logo — preserve official geometric "G" mark (do NOT regenerate legacy 2x2 tile)
    logo_path = os.path.join(out_dir, "logo.png")
    official_logo = os.path.join(out_dir, "themes", "giri", "logo.png")
    if os.path.isfile(official_logo):
        import shutil
        shutil.copyfile(official_logo, logo_path)
        print(f"Copied official 128x128 Giri G mark to {logo_path}.")
    else:
        print(f"Preserving existing {logo_path} (official Giri G mark source not found at {official_logo}).")

    # 3. Selection Box Pixmaps (thin 2px n/s, 4px w/e nine-slice so highlight hugs 1 row)
    sel_color = lambda x, y: (0, 102, 255, 190)
    sel_sizes = {
        "c": (4, 4), "n": (4, 2), "s": (4, 2), "w": (4, 4), "e": (4, 4),
        "nw": (4, 2), "ne": (4, 2), "sw": (4, 2), "se": (4, 2),
    }
    for part, (w, h) in sel_sizes.items():
        create_png(w, h, sel_color, os.path.join(out_dir, f"select_box_{part}.png"))

    # 4. Menu Box Pixmaps (thin 2px nine-slice frame)
    menu_color = lambda x, y: (12, 18, 36, 190)
    menu_sizes = {
        "c": (4, 4), "n": (4, 2), "s": (4, 2), "w": (2, 4), "e": (2, 4),
        "nw": (2, 2), "ne": (2, 2), "sw": (2, 2), "se": (2, 2),
    }
    for part, (w, h) in menu_sizes.items():
        create_png(w, h, menu_color, os.path.join(out_dir, f"menu_box_{part}.png"))

    # 5. Progress Bar
    pbar_path = os.path.join(out_dir, "progress_bar_c.png")
    create_png(16, 8, lambda x, y: (20, 30, 50, 220), pbar_path)
    
    phl_path = os.path.join(out_dir, "progress_highlight_c.png")
    create_png(16, 8, lambda x, y: (0, 210, 255, 255), phl_path)
    
    print("All GRUB 2 theme assets generated successfully.")

if __name__ == "__main__":
    import sys
    target = sys.argv[1] if len(sys.argv) > 1 else "."
    generate_assets(target)
