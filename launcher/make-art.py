"""Makes the launcher's banner and icon from the repository's own art (assets/boot): the clouds
of the language select with the title logo over them, and a puck on the accent colour. Run it
again after changing either; the results are committed (launcher/banner.png, launcher.ico)."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
BOOT = HERE.parent / "assets" / "boot"
ACCENT = (0xFF, 0x57, 0x5C)  # the game's Dock UI accent (src/main.cpp)


def banner(width=1230, height=286):
    clouds = Image.open(BOOT / "language-clouds.webp").convert("RGB")
    scale = width / clouds.width
    clouds = clouds.resize((width, round(clouds.height * scale)), Image.LANCZOS)
    top = (clouds.height - height) // 2 - 40  # a little above the middle: the light, not the floor
    band = clouds.crop((0, top, width, top + height))
    logo = Image.open(BOOT / "title-logo.png").convert("RGBA")
    logo = logo.crop(logo.getbbox())
    h = height - 34
    logo = logo.resize((round(logo.width * h / logo.height), h), Image.LANCZOS)
    # A soft shadow so the chrome letters stand off the bright clouds.
    shadow = Image.new("RGBA", logo.size, (8, 14, 28, 0))
    shadow.putalpha(logo.getchannel("A").point(lambda a: a * 0.45))
    shadow = shadow.filter(ImageFilter.GaussianBlur(9))
    x, y = (width - logo.width) // 2, (height - logo.height) // 2
    out = band.convert("RGBA")
    out.alpha_composite(shadow, (x + 3, y + 6))
    out.alpha_composite(logo, (x, y))
    out.convert("RGB").save(HERE / "banner.png", optimize=True)


def icon_frame(size):
    s = size * 4  # drawn large, then scaled down for clean edges
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    top, bottom = tuple(min(255, c + 30) for c in ACCENT), tuple(int(c * 0.62) for c in ACCENT)
    grad = Image.new("RGBA", (s, s))
    gd = ImageDraw.Draw(grad)
    for row in range(s):
        t = row / (s - 1)
        gd.line([(0, row), (s, row)], fill=tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, s - 1, s - 1), radius=s * 0.22, fill=255)
    im.paste(grad, (0, 0), mask)
    # The puck: a dark cylinder seen from a little above, with a light rim.
    cx, w = s / 2, s * 0.62
    face_h, side = s * 0.24, s * 0.13
    y0 = s * 0.40
    d.rectangle((cx - w / 2, y0 + face_h / 2, cx + w / 2, y0 + face_h / 2 + side), fill=(18, 20, 26, 255))
    d.ellipse((cx - w / 2, y0 + side, cx + w / 2, y0 + side + face_h), fill=(18, 20, 26, 255))
    d.ellipse((cx - w / 2, y0, cx + w / 2, y0 + face_h), fill=(46, 50, 60, 255), outline=(235, 238, 245, 255), width=max(2, s // 40))
    return im.resize((size, size), Image.LANCZOS)


def icon():
    sizes = [16, 24, 32, 48, 64, 128, 256]
    frames = [icon_frame(n) for n in sizes]
    frames[-1].save(HERE / "launcher.ico", sizes=[(n, n) for n in sizes], append_images=frames[:-1])


if __name__ == "__main__":
    banner()
    icon()
