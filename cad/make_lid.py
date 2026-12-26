"""Lid for the PressToRevive box: a printable STL and a laser drawing, from the numbers below.

Run:  python cad/make_lid.py
Writes cad/presstorevive_lid.stl (lying flat) and cad/presstorevive_lid.svg,
each only if it changed. All holes go through.
"""
import os
from build123d import BuildPart, BuildSketch, RectangleRounded, Circle, Locations, extrude, Mode, export_stl

# ---- numbers to edit, all in mm ---------------------------------------------
W, H = 79.2, 49.2          # lid outline
CORNER_R = 3.63            # outline corner radius
THICKNESS = 3.0            # printed lid; 3 mm acrylic for the laser version
SCREW_D = 3.05             # clearance hole for an M3 bolt
SCREW_X, SCREW_Y = 35.5, 20.5      # bolt holes sit at plus and minus these from the center
HOLES = [                  # (x, y, diameter) from the lid's center
    (-19.32, 0.0, 24.3),   # arcade button, 24 mm mounting hole
    (29.68, 0.0, 4.8),     # 5 mm RGB LED
]
# ------------------------------------------------------------------------------

screws = [(sx * SCREW_X, sy * SCREW_Y, SCREW_D) for sx in (-1, 1) for sy in (-1, 1)]


def build():
    with BuildPart() as lid:
        with BuildSketch():
            RectangleRounded(W, H, CORNER_R)
            for x, y, dia in HOLES + screws:
                with Locations((x, y)):
                    Circle(dia / 2, mode=Mode.SUBTRACT)
        extrude(amount=THICKNESS)
    return lid.part


def svg_text(margin=1.0):
    """One closed path per shape, true arcs, millimeters, no transforms."""
    pw, ph = W + 2 * margin, H + 2 * margin
    f = lambda v: ("%.3f" % v).rstrip("0").rstrip(".")
    X = lambda x: f(x + pw / 2)          # part x to page x
    Y = lambda y: f(ph / 2 - y)          # part y up to page y down
    r, hw, hh = CORNER_R, W / 2, H / 2
    a = "A %s %s 0 0 1 " % (f(r), f(r))
    outline = ("M %s %s L %s %s %s%s %s L %s %s %s%s %s L %s %s %s%s %s L %s %s %s%s %s Z" % (
        X(-hw + r), Y(hh), X(hw - r), Y(hh), a, X(hw), Y(hh - r),
        X(hw), Y(-hh + r), a, X(hw - r), Y(-hh),
        X(-hw + r), Y(-hh), a, X(-hw), Y(-hh + r),
        X(-hw), Y(hh - r), a, X(-hw + r), Y(hh)))
    paths = [outline]
    for x, y, dia in HOLES + screws:
        q = dia / 2
        c = "A %s %s 0 1 0 " % (f(q), f(q))
        paths.append("M %s %s %s%s %s %s%s %s Z" % (X(x - q), Y(y), c, X(x + q), Y(y), c, X(x - q), Y(y)))
    body = "\n".join('  <path d="%s" fill="none" stroke="#000000" stroke-width="0.05"/>' % p for p in paths)
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<svg xmlns="http://www.w3.org/2000/svg" width="%smm" height="%smm" '
            'viewBox="0 0 %s %s">\n%s\n</svg>\n' % (f(pw), f(ph), f(pw), f(ph), body))


def write_if_changed(path, data):
    if os.path.exists(path) and open(path, "rb").read() == data:
        print("unchanged:", path)
    else:
        open(path, "wb").write(data)
        print("wrote:", path)


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    tmp = os.path.join(here, "presstorevive_lid.stl.tmp")
    export_stl(build(), tmp, tolerance=0.01, angular_tolerance=0.05)
    data = open(tmp, "rb").read()
    os.remove(tmp)
    write_if_changed(os.path.join(here, "presstorevive_lid.stl"), data)
    write_if_changed(os.path.join(here, "presstorevive_lid.svg"), svg_text().encode("ascii"))
