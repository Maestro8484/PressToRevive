"""PressToRevive box, sized from the lid in make_lid.py.

Every size starts from the lid's numbers: its outline, corner radius and four
M3 hole positions. The box is drawn fresh from those numbers.

The four corner posts that take the M3 bolts end underneath in a 45 degree
slope into the walls, so the box prints open side up with no supports.

Run:  python cad/make_box.py
Writes cad/presstorevive_box.stl, floor down, only if the shape changed.
"""
import math, os
from build123d import (BuildPart, BuildSketch, RectangleRounded, Rectangle, Circle, Polygon,
                       Locations, Plane, Pos, Box, extrude, add, Mode, Align, export_stl)
import make_lid as L   # lid numbers: L.W, L.H, L.CORNER_R, L.screws, L.THICKNESS (run as: python cad/make_box.py)

# ---- numbers to edit ------------------------------------------------------
LID_GAP      = 0.6    # mm between lid edge and lip wall, each side
WALL         = 1.8    # mm, four 0.45 lines
HEIGHT       = 44.0   # mm outside, same as the box in use so the same parts fit
FLOOR        = 4.0    # mm, same as the box in use
RECESS_DEPTH = 6.0    # mm from rim down to the ledge the lid sits on
LEDGE        = 2.0    # mm wide shelf under the lid edge, sloped 45 degrees underneath
POST_R       = 3.6    # mm radius of each corner post around its bolt hole
POST_STRAIGHT = 10.0  # mm of full post below the ledge before the slope starts
THREAD_HOLE_D = 2.65  # mm, the M3 bolt cuts its own thread (same size as the box in use)
SLOT_W, SLOT_H = 13.3, 6.0   # mm, USB cable slot in the wall at the button end
# ---------------------------------------------------------------------------

REC_W, REC_H = L.W + 2 * LID_GAP, L.H + 2 * LID_GAP
REC_R = L.CORNER_R + LID_GAP
OUT_W, OUT_H, OUT_R = REC_W + 2 * WALL, REC_H + 2 * WALL, REC_R + WALL
Z_LEDGE = HEIGHT - RECESS_DEPTH

with BuildPart() as box:
    with BuildSketch():
        RectangleRounded(OUT_W, OUT_H, OUT_R)
    extrude(amount=HEIGHT)
    outer = box.part

    # cavity: straight up from the floor, narrowing 45 degrees under the ledge, then the lid recess
    with BuildSketch(Plane.XY.offset(FLOOR)):
        RectangleRounded(REC_W, REC_H, REC_R)
    extrude(amount=Z_LEDGE - LEDGE - FLOOR, mode=Mode.SUBTRACT)
    with BuildSketch(Plane.XY.offset(Z_LEDGE - LEDGE)):
        RectangleRounded(REC_W, REC_H, REC_R)
    extrude(amount=LEDGE, taper=45, mode=Mode.SUBTRACT)
    with BuildSketch(Plane.XY.offset(Z_LEDGE)):
        RectangleRounded(REC_W, REC_H, REC_R)
    extrude(amount=RECESS_DEPTH, mode=Mode.SUBTRACT)

    # corner posts
    for (px, py, _) in L.screws:
        sx, sy = (1 if px > 0 else -1), (1 if py > 0 else -1)
        cx, cy = sx * REC_W / 2, sy * REC_H / 2            # inside corner of the lip wall
        diag = math.hypot(cx - px, cy - py)                 # corner to bolt axis
        s_max = diag + POST_R                               # farthest point of the post from the corner
        zb = Z_LEDGE - POST_STRAIGHT                        # where the slope starts, at the post's tip
        z_low = zb - s_max - 2
        with BuildPart() as post:
            with BuildSketch(Plane.XY.offset(z_low)):
                with Locations((px, py)):
                    Circle(POST_R)
                with Locations(((px + cx + sx * WALL) / 2, (py + cy + sy * WALL) / 2)):
                    Rectangle(abs(cx - px) + WALL, abs(cy - py) + WALL)
            extrude(amount=Z_LEDGE - z_low)
            # keep only what is above the 45 degree plane that falls toward the corner
            dx, dy = -sx / math.sqrt(2), -sy / math.sqrt(2)  # from the corner toward the inside
            pl = Plane(origin=(cx, cy, 0), x_dir=(dx, dy, 0), z_dir=(dy, -dx, 0))
            with BuildSketch(pl) as wedge:
                Polygon((-6, zb - s_max - 6), (s_max + 2, zb + 2), (s_max + 2, Z_LEDGE + 1), (-6, Z_LEDGE + 1), align=None)
            extrude(amount=30, both=True, mode=Mode.INTERSECT)
            add(outer, mode=Mode.INTERSECT)                 # trim to the box's rounded corner
        add(post.part)
        with BuildSketch(Plane.XY.offset(FLOOR)):           # bolt hole, through the whole post
            with Locations((px, py)):
                Circle(THREAD_HOLE_D / 2)
        extrude(amount=Z_LEDGE - FLOOR, mode=Mode.SUBTRACT)

    # USB cable slot, button end (the -x wall), sitting on the floor
    with Locations(Pos(-OUT_W / 2 + WALL / 2, 0, FLOOR + SLOT_H / 2)):
        Box(WALL + 2, SLOT_W, SLOT_H, mode=Mode.SUBTRACT)

if __name__ == "__main__":
    print("outside %.2f x %.2f x %.1f mm, corner radius %.2f" % (OUT_W, OUT_H, HEIGHT, OUT_R))
    print("lid recess %.2f x %.2f, %.1f deep; lid is %.2f x %.2f x %.1f" % (REC_W, REC_H, RECESS_DEPTH, L.W, L.H, L.THICKNESS))
    print("posts: thread hole %.2f, straight %.1f, then 45 degree slope" % (THREAD_HOLE_D, POST_STRAIGHT))
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "presstorevive_box.stl"); tmp = out + ".tmp"
    export_stl(box.part, tmp, tolerance=0.01, angular_tolerance=0.05)
    new = open(tmp, "rb").read()
    if os.path.exists(out) and open(out, "rb").read() == new:
        os.remove(tmp); print("unchanged:", out)
    else:
        os.replace(tmp, out); print("wrote:", out)
