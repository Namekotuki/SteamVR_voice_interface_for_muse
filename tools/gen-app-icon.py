#!/usr/bin/env python3
"""Generate the app icon (a49): assets/app-icon.ico + .png
+ app-header.png (460x215 SteamVR manifest tile).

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
is embedded into the Windows exe via src/app.rc; the
460x215 header .png is referenced by the SteamVR manifest
(image_path -- the dashboard/library tile size SteamVR
expects; a square 256px image there can leave the tile
blank) and the square .png as image_path_capsule and the
standalone desktop icon. Both ship in assets/.
"""
import os
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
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


def _font(size, bold=True):
    """Sans font at `size` authored px (supersampled)."""
    names = (["NotoSans-Bold.ttf", "DejaVuSans-Bold.ttf",
              "LiberationSans-Bold.ttf"] if bold else
             ["NotoSans-Regular.ttf", "DejaVuSans.ttf",
              "LiberationSans-Regular.ttf"])
    for base in ("/usr/share/fonts/truetype/noto",
                 "/usr/share/fonts/truetype/dejavu",
                 "/usr/share/fonts/truetype/liberation"):
        for name in names:
            path = os.path.join(base, name)
            if os.path.exists(path):
                return ImageFont.truetype(path, size * SS)
    return ImageFont.load_default()


def draw_header(width=460, height=215):
    """SteamVR manifest tile / binding banner (460x215):
    icon left, title right, waveform under the title."""
    img = Image.new("RGBA", (width * SS, height * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(
        [4 * SS, 4 * SS, (width - 4) * SS, (height - 4) * SS],
        radius=28 * SS, fill=K_BORDER)
    d.rounded_rectangle(
        [10 * SS, 10 * SS, (width - 10) * SS, (height - 10) * SS],
        radius=24 * SS, fill=K_BG)
    icon_size = height - 51
    icon = draw_icon(icon_size)
    img.alpha_composite(icon.resize((icon_size * SS,) * 2,
                                     Image.LANCZOS),
                        (28 * SS, 26 * SS))
    tx = 210
    d.text((tx * SS, 34 * SS), "SteamVR", font=_font(32),
           fill=(238, 242, 247, 255))
    d.text((tx * SS, 74 * SS), "Voice Interface", font=_font(27),
           fill=K_BORDER)
    d.text((tx * SS, 116 * SS), "for Muse", font=_font(19, bold=False),
           fill=(154, 168, 184, 255))
    # Waveform bars under the title.
    heights = [10, 20, 32, 44, 30, 18, 36, 48, 28, 14,
               24, 40, 46, 32, 20, 34, 26, 12]
    cy = 172
    for i, h in enumerate(heights):
        x = tx + 4 + i * 12
        d.rounded_rectangle(
            [x * SS, (cy - h // 2) * SS, (x + 5) * SS,
             (cy + h // 2) * SS],
            radius=2 * SS, fill=K_BORDER)
    return img.resize((width, height), Image.LANCZOS)


def main():
    os.makedirs(ASSETS, exist_ok=True)
    png_path = os.path.join(ASSETS, "app-icon.png")
    ico_path = os.path.join(ASSETS, "app-icon.ico")
    draw_icon(256).save(png_path)
    header_path = os.path.join(ASSETS, "app-header.png")
    draw_header().save(header_path)
    print("wrote", header_path)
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
