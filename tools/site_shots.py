#!/usr/bin/env python3
# Sublime7 website screenshots: renders the plugin with the dev tool, writes docs/img/<colour>/*.webp, start.webp and sublime7.png
# Copyright (C) 2026 chmaha, GPL-3.0-or-later
import os, subprocess, tempfile
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parent.parent
dev = root / "build/Sublime7Dev_artefacts/Release/Sublime7Dev"
scale = 1.5
colours = ["violet", "sky", "amber", "tomato", "mint", "pink", "lime"]
panel_top = int(412 * scale)
tabs = {"advanced": "advanced", "ducker": "ducker", "eq": "readme", "surround": "surround-tab"}
out = root / "docs/img"
captures = Path(os.environ.get("SUBLIME7_LS", Path.home() / ".local/share/Sublime7/LiquidSonics Bricasti M7 Fusion-IR Sources"))


def render(folder, size, theme="dark", colour=1):
    home = folder / "home"
    home.mkdir(parents=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("XDG_", "SUBLIME7_"))}
    env |= {"HOME": str(home), "SUBLIME7_LS": str(captures), "SUBLIME7_VAPOR": "off"}
    subprocess.run([str(dev), "gui", "--scale", str(size), "--theme", theme, "--colour", str(colour), "--out", str(folder)], env=env,
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def save(im, name):
    (out / name).parent.mkdir(exist_ok=True)
    im.convert("RGB").save(out / f"{name}.webp", quality=88, method=6)


with tempfile.TemporaryDirectory() as tmp:
    for i, colour in enumerate(colours, start=1):
        src = Path(tmp) / colour
        render(src, scale, "dark", i)
        save(Image.open(src / "readme.png"), f"{colour}/hero")
        save(Image.open(src / "collapsed.png"), f"{colour}/main")
        save(Image.open(src / "surround-view1.png"), f"{colour}/main-surround")
        save(Image.open(src / "surround-view2.png"), f"{colour}/main-surround-wet")
        for name, shot in tabs.items():
            im = Image.open(src / f"{shot}.png")
            save(im.crop((0, panel_top, im.width, im.height)), f"{colour}/panel-{name}")
        light = Path(tmp) / f"{colour}-light"
        render(light, scale, "light", i)
        save(Image.open(light / "readme.png"), f"{colour}/light")
    start = Path(tmp) / "start"
    env = {k: v for k, v in os.environ.items() if not k.startswith(("XDG_", "SUBLIME7_"))}
    env |= {"HOME": str(start), "SUBLIME7_LS": "off", "SUBLIME7_VAPOR": str(root / "resources/vapor/Vapor7.irdata")}
    start.mkdir()
    subprocess.run([str(dev), "vapor", "gui", "--scale", str(scale), "--out", str(start)], env=env, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    save(Image.open(start / "setup.png"), "start")
    small = Path(tmp) / "small"
    render(small, 1)
    Image.open(small / "readme.png").save(out / "sublime7.png", optimize=True)
