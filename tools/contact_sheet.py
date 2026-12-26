"""Run in the private RGB565 preview directory. Requires Pillow."""
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

examples = [
    ("01-left", "Turn / short street"), ("02-1200", "Before threshold"),
    ("02-500", "Halfway"), ("02-100", "Final quarter"),
    ("02-600", "Retreat"), ("03-exit", "Exit and destination"),
    ("05-sharp", "Sharp turn"), ("06-merge", "Merge / decimal comma"),
    ("07-uturn", "U-turn"), ("08-roundabout", "Roundabout"),
    ("09-no-distance", "No distance"), ("10-unknown", "Unclassified"),
    ("11-waiting", "Cleared"), ("13-offline", "Connection lost"),
    ("14-reconnect", "Reconnected"), ("15-recovered", "Fresh guidance"),
]
bg = "#171d24"
sheet = Image.new("RGB", (1360, 1616), bg)
draw = ImageDraw.Draw(sheet)
title = ImageFont.load_default(size=31)
caption = ImageFont.load_default(size=20)
draw.text((32, 24), "Keychain OS   /   Navigation", fill="white", font=title)
draw.text((32, 71), "SYNTHETIC     /     C152     /     466 x 466     /     RGB565     /     Desktop preview", fill="#93cfee", font=caption)
mask = Image.new("L", (466, 466))
ImageDraw.Draw(mask).ellipse((0, 0, 465, 465), fill=255)
for path in Path(".").glob("*.rgb565"):
    raw = path.read_bytes()
    assert len(raw) == 466 * 466 * 2
    if sys.byteorder != "little":
        raise SystemExit("Use little-endian captures")
    im = Image.frombytes("RGB", (466, 466), raw, "raw", "BGR;16")
    im.putalpha(mask)
    im.save(path.with_suffix(".png"))
for i, (stem, label) in enumerate(examples):
    im = Image.open(stem + ".png").resize((306, 306), Image.Resampling.LANCZOS)
    x, y = 17 + i % 4 * 340, 114 + i // 4 * 372
    sheet.paste(im, (x, y), im)
    draw.text((x + 153, y + 329), label, anchor="mm", font=caption, fill="#d1dbe5")
sheet.save("navigation.png")
