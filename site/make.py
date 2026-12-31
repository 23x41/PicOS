#!/usr/bin/env python3
"""Puts the website in dist/site. Run build.py first.

play.html is picos.png itself, under a name that browsers open as a page."""
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dist/site"

shutil.rmtree(OUT, ignore_errors=True)
OUT.mkdir(parents=True)
for name in ("index.html", "desktop.png", "doom.png", "menu.png"):
    shutil.copy(ROOT / "site" / name, OUT)
shutil.copy(ROOT / "art.png", OUT)
for kind in ("png", "gif", "iso"):
    shutil.copy(ROOT / f"dist/picos.{kind}", OUT)
shutil.copy(ROOT / "dist/picos.png", OUT / "play.html")
print(f"{OUT}: {sum(f.stat().st_size for f in OUT.iterdir()) / 1e6:.1f} MB")
