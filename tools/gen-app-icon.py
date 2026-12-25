#!/usr/bin/env python3
"""Generate the app icon (a49): assets/app-icon.ico + .png.

The design is the generic Muse mark the app already draws
(drawMuseMark in src/canvas.hpp -- teal ring, waveform-like
"M", amber dot) on the same rounded-square tile as the
SteamVR dashboard tab thumbnail (DashboardPanel::
renderThumbnail in src/dashboard.cpp), so the exe icon,
taskbar/tray icon, settings-window icon and dashboard tab
all show the identical mark. It is deliberately generic:
no specific character/avatar design.

Geometry and colours below mirror those two C++ functions
(authored at 256px, mark geometry at r=56); keep them in
sync if the in-app mark ever changes. Drawn supersampled
(4x) and downscaled per size so small icons stay smooth.

Requires Pillow (pip install pillow). The generated .ico
is embedded into the Windows exe via src/app.rc; the .png
is referenced by the SteamVR manifest (image_path) and
shipped in assets/.
"""
import os
import sys

try:
    from PIL import Image, ImageDraw
except ImportError:
    sys.exit("Pillow is required: pip install pillow")

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
ASSETS = os.path.join(ROOT, "assets")

# Colours, mirroring src/canvas.hpp.
K_BG = (16, 22, 35, 244)
K_BORDER = (45, 212, 191, 255)      # teal
K_ACCENT = (245, 181, 68, 255)      # amber dot
RING = (19, 78, 74, 255)            # mark outer ring
INNER = (13, 36, 48, 255)           # mark inner disc
STROKE = (45, 212, 191, 255)        # teal "M"

SS = 4          # supersampling factor
BASE = 256      # authored size (dashboard thumbnail size)


def draw_icon(size):
    """One icon image at `size` px (drawn at BASE*SS, scaled)."""
    n = BASE * SS
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def s(v):  # authored 256-space -> supersampled px
        return v * SS

    # Tile: renderThumbnail's rounded rects (inset 4/r40
    # border, inset 10/r36 background).
    d.rounded_rectangle([s(4), s(4), s(BASE - 4), s(BASE - 4)],
                        radius=s(40), fill=K_BORDER)
    d.rounded_rectangle([s(10), s(10), s(BASE - 10), s(BASE - 10)],
                        radius=s(36), fill=K_BG)

    # Mark: drawMuseMark at centre (128, 120), r=84 (the
    # thumbnail's placement); mark geometry authored at r=56.
    cx, cy, r = s(BASE // 2), s(BASE // 2 - 8), s(84)
    scale = r / 56.0

    def x(dx):
        return cx + dx * scale

    def y(dy):
        return cy + dy * scale

    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=RING)
    inner = max(1, r - max(2 * SS, round(4 * scale)))
    d.ellipse([cx - inner, cy - inner, cx + inner, cy + inner],
              fill=INNER)
    thick = max(3 * SS, round(10 * scale))
    # "M": up, down to the centre dip, up, down (round joins
    # via joint="curve" plus round caps drawn as circles).
    pts = [(x(-27), y(26)), (x(-27), y(-16)), (x(0), y(8)),
           (x(27), y(-16)), (x(27), y(26))]
    d.line(pts, fill=STROKE, width=int(thick), joint="curve")
    for px, py in (pts[0], pts[-1]):
        rr = thick / 2
        d.ellipse([px - rr, py - rr, px + rr, py + rr], fill=STROKE)
    # Amber dot above the dip.
    dot_r = max(2 * SS, round(7 * scale))
    d.ellipse([cx - dot_r, y(-27) - dot_r,
               cx + dot_r, y(-27) + dot_r], fill=K_ACCENT)

    return img.resize((size, size), Image.LANCZOS)


def main():
    os.makedirs(ASSETS, exist_ok=True)
    png_path = os.path.join(ASSETS, "app-icon.png")
    ico_path = os.path.join(ASSETS, "app-icon.ico")
    draw_icon(256).save(png_path)
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    # Pillow embeds each requested size (PNG-compressed for
    # the large ones), which Windows uses for exe/taskbar/
    # tray/window icons at the matching DPI.
    draw_icon(256).save(ico_path, format="ICO",
                        sizes=[(s, s) for s in sizes])
    print("wrote", png_path)
    print("wrote", ico_path, "sizes", sizes)


if __name__ == "__main__":
    main()
