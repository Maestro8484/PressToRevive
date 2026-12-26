"""Draws presstorevive-wiring.png from the pin table in include/config.h.
Run:  python docs/publish/make_wiring.py
"""
import os, re
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
CFG = open(os.path.join(HERE, "..", "..", "include", "config.h"), encoding="utf-8").read()

def pin(name):
    m = re.search(r"#if defined\(ESP8266\)[^#]*?#define %s (\d+)\s*// NodeMCU silkscreen (D\d)" % name, CFG, re.S)
    if not m:  # LED pins share one #if block
        m = re.search(r"#define %s (\d+)\s*// NodeMCU silkscreen (D\d)" % name, CFG)
    return int(m.group(1)), m.group(2)

PINS = {n: pin(n) for n in ("PIN_BUTTON", "PIN_LED_RED", "PIN_LED_GREEN", "PIN_LED_BLUE")}

def font(size, bold=False):
    for f in (("arialbd.ttf" if bold else "arial.ttf"), "DejaVuSans.ttf"):
        try: return ImageFont.truetype(f, size)
        except OSError: pass
    return ImageFont.load_default()

W, H = 1600, 900
im = Image.new("RGB", (W, H), "white")
d = ImageDraw.Draw(im)
F, FB, FT, FS = font(30), font(30, True), font(44, True), font(24)
INK = (30, 30, 30)

d.text((60, 40), "PressToRevive wiring", font=FT, fill=INK)
d.text((60, 100), "ESP8266 NodeMCU, one arcade button, one KY-016 RGB LED module. No resistors or transistors to add.", font=FS, fill=(90, 90, 90))

# NodeMCU
bx0, by0, bx1, by1 = 560, 220, 1040, 780
d.rounded_rectangle((bx0, by0, bx1, by1), 18, fill=(24, 44, 70), outline=INK, width=4)
d.text((bx0 + 120, by0 + 24), "ESP8266 NodeMCU", font=FB, fill="white")
d.rectangle((bx0 + 190, by1 - 40, bx1 - 190, by1 + 14), fill=(190, 190, 190), outline=INK, width=3)
d.text((bx0 + 156, by1 + 24), "micro USB, 5V", font=FS, fill=INK)

def board_pin(side, y, label):
    x = bx0 if side == "L" else bx1
    d.ellipse((x - 12, y - 12, x + 12, y + 12), fill=(230, 190, 60), outline=INK, width=3)
    tx = x + 24 if side == "L" else x - 24 - d.textlength(label, font=FB)
    d.text((tx, y - 18), label, font=FB, fill="white")
    return x, y

b_gpio, b_lab = PINS["PIN_BUTTON"]
r_gpio, r_lab = PINS["PIN_LED_RED"]
g_gpio, g_lab = PINS["PIN_LED_GREEN"]
bl_gpio, bl_lab = PINS["PIN_LED_BLUE"]

pb = board_pin("L", 360, "%s (GPIO%d)" % (b_lab, b_gpio))
pbg = board_pin("L", 480, "G (GND)")
pr = board_pin("R", 330, "%s (GPIO%d)" % (r_lab, r_gpio))
pg = board_pin("R", 420, "%s (GPIO%d)" % (g_lab, g_gpio))
pbl = board_pin("R", 510, "%s (GPIO%d)" % (bl_lab, bl_gpio))
plg = board_pin("R", 600, "G (GND)")

# Arcade button
cx, cy = 230, 420
d.ellipse((cx - 110, cy - 110, cx + 110, cy + 110), fill=(40, 150, 70), outline=INK, width=4)
d.ellipse((cx - 78, cy - 78, cx + 78, cy + 78), fill=(60, 185, 95), outline=INK, width=3)
d.text((cx - 105, cy + 130), "30mm arcade button", font=FB, fill=INK)
d.text((cx - 105, cy + 170), "normally open, either", font=FS, fill=INK)
d.text((cx - 105, cy + 200), "terminal to either wire", font=FS, fill=INK)
t1, t2 = (cx + 110, 360), (cx + 110, 480)
for t in (t1, t2):
    d.rectangle((t[0] - 6, t[1] - 10, t[0] + 26, t[1] + 10), fill=(200, 200, 200), outline=INK, width=3)
d.line((t1[0] + 26, t1[1], pb[0] - 12, pb[1]), fill=(150, 60, 200), width=7)
d.line((t2[0] + 26, t2[1], pbg[0] - 12, pbg[1]), fill=INK, width=7)
d.text((380, 318), "signal", font=FS, fill=(150, 60, 200))
d.text((380, 492), "ground", font=FS, fill=INK)

# RGB module
mx0, my0, mx1, my1 = 1280, 290, 1500, 640
d.rounded_rectangle((mx0, my0, mx1, my1), 12, fill=(20, 20, 20), outline=INK, width=4)
d.ellipse((mx1 - 110, my0 + 130, mx1 - 30, my0 + 210), fill=(235, 235, 235), outline=INK, width=3)
d.text((mx0 - 130, my1 + 20), "KY-016 RGB LED module", font=FB, fill=INK)
d.text((mx0 - 130, my1 + 60), "resistors already on it", font=FS, fill=INK)
for (lab, y, col, bp) in (("R", 330, (220, 40, 40), pr), ("G", 420, (40, 170, 70), pg), ("B", 510, (40, 90, 220), pbl), ("-", 600, INK, plg)):
    d.rectangle((mx0 - 26, y - 10, mx0 + 6, y + 10), fill=(200, 200, 200), outline=INK, width=3)
    d.text((mx0 + 22, y - 18), lab, font=FB, fill="white")
    d.line((bp[0] + 12, bp[1], mx0 - 26, y), fill=col, width=7)

d.text((60, H - 60), "Button pin uses the chip's internal pull-up: idle reads HIGH, pressed reads LOW.", font=FS, fill=(90, 90, 90))
out = os.path.join(HERE, "presstorevive-wiring.png")
im.save(out)
print("wrote", out, PINS)
