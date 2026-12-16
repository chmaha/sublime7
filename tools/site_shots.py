#!/usr/bin/env python3
# Sublime7 website screenshots: renders the plugin with the dev tool, writes docs/img/*.webp and sublime7.png
# Copyright (C) 2026 chmaha, GPL-3.0-or-later
import os, subprocess, tempfile
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parent.parent
dev = root / "build/Sublime7Dev_artefacts/Release/Sublime7Dev"
scale = 1.5
panel_top = int(412 * scale)
tabs = {"advanced": "advanced", "ducker": "ducker", "eq": "readme", "surround": "surround-tab"}
out = root / "docs/img"
captures = Path(os.environ.get("SUBLIME7_LS", Path.home() / ".local/share/Sublime7/LiquidSonics Bricasti M7 Fusion-IR Sources"))


def render(folder, size, theme="violet"):
    home = folder / "home"
    home.mkdir(parents=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("XDG_", "SUBLIME7_"))}
    env |= {"HOME": str(home), "SUBLIME7_LS": str(captures)}
    subprocess.run([str(dev), "gui", "--scale", str(size), "--theme", theme, "--out", str(folder)], env=env,
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def save(im, name):
    im.convert("RGB").save(out / f"{name}.webp", quality=88, method=6)


with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "large"
    render(src, scale)
    save(Image.open(src / "readme.png"), "hero")
    save(Image.open(src / "collapsed.png"), "main")
    save(Image.open(src / "surround-view1.png"), "main-surround")
    save(Image.open(src / "surround-view2.png"), "main-surround-wet")
    for name, shot in tabs.items():
        im = Image.open(src / f"{shot}.png")
        save(im.crop((0, panel_top, im.width, im.height)), f"panel-{name}")
    light = Path(tmp) / "light"
    render(light, scale, "light")
    save(Image.open(light / "readme.png"), "light")
    start = Path(tmp) / "start"
    env = {k: v for k, v in os.environ.items() if not k.startswith(("XDG_", "SUBLIME7_"))}
    env |= {"HOME": str(start), "SUBLIME7_LS": "off"}
    start.mkdir()
    subprocess.run([str(dev), "start", "--scale", str(scale), "--out", str(start)], env=env, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    save(Image.open(start / "start.png"), "start")
    small = Path(tmp) / "small"
    render(small, 1)
    Image.open(small / "readme.png").save(out / "sublime7.png", optimize=True)
