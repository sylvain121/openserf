#!/usr/bin/env python3
"""Upscale FreeSerf DataSourceCustom assets using nearest-neighbor.

Reads an extracted assets directory (produced by asset_extractor) and
writes an upscaled copy that DataSourceCustom can load.

Sprites/masks are upscaled physically; sprite delta/offset metadata is
scaled to match the new pixel size; the root meta.ini scale value is
updated. Animation tables are left untouched (the viewport multiplies
their x/y by the scale at render time), and sounds/music are copied
verbatim.

Usage:
    python3 tools/upscale_assets.py -i INPUT -o OUTPUT -s SCALE
"""

import argparse
import configparser
import os
import shutil
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("Error: Pillow is required (pip install Pillow)")

# Keys in resource meta.ini that must be multiplied by the scale factor.
DELTA_OFFSET_KEYS = ("delta_x", "delta_y", "offset_x", "offset_y")

# Root meta.ini keys that must be updated.
ROOT_SCALE_KEY = "scale"

# Subdirectories whose files must not be modified.
PASSTHROUGH_DIRS = {"animation", "sound", "music"}


def resource_dirs(root):
    """Return the list of resource subdirectories in an assets dir."""
    dirs = []
    for entry in os.listdir(root):
        path = os.path.join(root, entry)
        if os.path.isdir(path) and entry not in PASSTHROUGH_DIRS:
            dirs.append(entry)
    return dirs


def upscale_png(path, scale):
    """Resize a PNG in place using nearest-neighbor filtering."""
    with Image.open(path) as img:
        if img.mode != "RGBA":
            img = img.convert("RGBA")
        w, h = img.size
        new_w, new_h = w * scale, h * scale
        img = img.resize((new_w, new_h), Image.NEAREST)
        img.save(path)


def scale_meta_ini(path, scale):
    """Multiply delta/offset metadata values in a resource meta.ini."""
    config = configparser.ConfigParser()
    config.read(path)
    modified = False
    for section in config.sections():
        for key in DELTA_OFFSET_KEYS:
            if config.has_option(section, key):
                try:
                    value = int(config.get(section, key).strip())
                except ValueError:
                    continue
                config.set(section, key, str(value * scale))
                modified = True
    if modified:
        with open(path, "w") as fh:
            config.write(fh)


def scale_root_meta(path, scale):
    """Set the scale value in the root meta.ini."""
    config = configparser.ConfigParser()
    config.read(path)
    for section in config.sections():
        if config.has_option(section, ROOT_SCALE_KEY):
            config.set(section, ROOT_SCALE_KEY, str(scale))
    with open(path, "w") as fh:
        config.write(fh)


def copy_tree(src, dst, scale):
    """Copy the assets tree to dst, upscaling image data and metadata."""
    shutil.copytree(src, dst)
    os.makedirs(os.path.join(dst, "animation"), exist_ok=True)
    os.makedirs(os.path.join(dst, "sound"), exist_ok=True)
    os.makedirs(os.path.join(dst, "music"), exist_ok=True)

    upscaled = 0
    metas = 0
    string_metas = 0

    for name in resource_dirs(dst):
        res_dir = os.path.join(dst, name)
        print(f"  upscaling {name}...")
        for root, dirs, files in os.walk(res_dir):
            for fn in files:
                full = os.path.join(root, fn)
                if fn.lower().endswith(".png"):
                    upscale_png(full, scale)
                    upscaled += 1
                elif fn == "meta.ini":
                    scale_meta_ini(full, scale)
                    metas += 1
    return upscaled, metas, string_metas


def main():
    parser = argparse.ArgumentParser(
        description="Upscale FreeSerf DataSourceCustom assets.")
    parser.add_argument("-i", "--input", required=True,
                        help="Input assets directory (from asset_extractor)")
    parser.add_argument("-o", "--output", required=True,
                        help="Output directory for upscaled assets")
    parser.add_argument("-s", "--scale", type=int, default=4,
                        help="Upscale factor (default: 4)")
    args = parser.parse_args()

    if args.scale < 1:
        sys.exit("Error: scale must be >= 1")

    if not os.path.isdir(args.input):
        sys.exit(f"Error: input directory not found: {args.input}")
    if not os.path.isfile(os.path.join(args.input, "meta.ini")):
        sys.exit("Error: input does not look like a FreeSerf assets "
                 "directory (no root meta.ini)")

    if os.path.exists(args.output):
        sys.exit(f"Error: output directory already exists: {args.output}")

    os.makedirs(os.path.dirname(args.output) or ".", exist_ok=True)

    print(f"Upscaling {args.input} -> {args.output} (x{args.scale})")

    upscaled, metas, _ = copy_tree(args.input, args.output, args.scale)
    scale_root_meta(os.path.join(args.output, "meta.ini"), args.scale)

    print(f"Done: {upscaled} sprites upscaled, {metas} resource "
          f"meta.ini metadata scaled, root scale = {args.scale}")


if __name__ == "__main__":
    main()