"""Bond's phone's keypad and call keys drawn again at the pack's size. They are 64x16 pictures of glowing keys, too
small for the upscaler: it reads the letters for scratches and the 7, 8 and 9 for bars. The glowing keys are drawn anew
from a font, in the colours of the game's own picture; so are the call keys, lit and not, with their soft light."""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = "arialbd.ttf"
FINE = 4  # drawn so much larger than the pack's pictures first

# each key: its digit's left, top, right and bottom in the game's texels, then the small letters after it, if any
DIGIT_TOP, DIGIT_BOTTOM = 4.4, 14.2
LETTERS_TOP, LETTERS_BOTTOM = 10.2, 14.2
ROWS = {
    "64x16_dd025c2b89c9d844_DXT1": [(2.6, "1", "oo"), (22.4, "2", "ABC"), (43.4, "3", "DEF")],
    "64x16_779d9f9b8ded7c11_DXT1": [(3.0, "4", "GHI"), (22.8, "5", "JKL"), (43.2, "6", "MNO")],
    "64x16_32c7233e8ba402d3_DXT1": [(2.2, "7", "PQRS"), (23.2, "8", "TUV"), (43.2, "9", "WXYZ")],
    "64x16_e19011394f132b14_DXT1": [(3.4, "*", ""), (23.0, "0", "+"), (43.2, "#", "@")],
}
# the signs the game draws larger than the rest: their boxes in texels
LARGER = {"*": (3.0, 4.6, 11.4, 13.4), "@": (50.6, 5.6, 59.6, 14.4)}
DIGIT_WIDE = 5.4
LETTERS_GAP, LETTERS_WIDE = 1.2, 11.5  # after the digit; the widest the letters may be
GLOW, HAZE = 0.9, 3.0  # texels the light spreads round each key: near it, and the haze round all
LIT, UNLIT = "64x16_ad9841deef0bd488_DXT1", "64x16_cf92e4eea86c9e9c_DXT1"  # the green and red call keys, lit and not


def ink(font, text):
    """where text's ink is when drawn at (0, 0): a font's box for some signs, * among them, runs below what is drawn"""
    x0, y0, x1, y1 = font.getbbox(text)
    image = Image.new("L", (x1 + 2, y1 + 2))
    ImageDraw.Draw(image).text((0, 0), text, fill=255, font=font)
    return image.getbbox() or (x0, y0, x1, y1)


def fitted(draw, font, text, box, scale):
    """text drawn to fill box (game texels) at scale, keeping its shape unless it is wider than the box."""
    left, top, right, bottom = (v * scale for v in box)
    x0, y0, x1, y1 = ink(font, text)
    s = (bottom - top) / (y1 - y0)
    w = (x1 - x0) * s
    if w > right - left:
        s *= (right - left) / w
        w = right - left
    sized = font.font_variant(size=max(int(font.size * s), 1))
    x0, y0, x1, y1 = ink(sized, text)
    middle = (top + bottom) / 2
    draw.text((left - x0, middle - (y0 + y1) / 2), text, fill=255, font=sized)
    return left + (x1 - x0)


def mailbox(draw, box, scale):
    """the voicemail sign after the 1: two rings and the line under them"""
    left, top, right, bottom = (v * scale for v in box)
    r = (bottom - top) / 2
    line = max(r * 0.45, 1)
    for cx in (left + r, left + 3.2 * r):
        draw.ellipse((cx - r + line / 2, top + line / 2, cx + r - line / 2, bottom - line / 2), outline=255, width=int(line))
    draw.line((left + r, bottom - line / 2, left + 3.2 * r, bottom - line / 2), fill=255, width=int(line))


def keys(stem, small, size):
    w, h = size
    scale = w / small.shape[1] * FINE
    mask = Image.new("L", (w * FINE, h * FINE))
    draw = ImageDraw.Draw(mask)
    font = ImageFont.truetype(FONT, 400)
    for left, digit, letters in ROWS[stem]:
        right = fitted(draw, font, digit, LARGER.get(digit, (left, DIGIT_TOP, left + DIGIT_WIDE, DIGIT_BOTTOM)), scale) / scale
        box = (right + LETTERS_GAP, LETTERS_TOP, right + LETTERS_GAP + LETTERS_WIDE, LETTERS_BOTTOM)
        if letters in LARGER:
            fitted(draw, font, letters, LARGER[letters], scale)
        elif letters == "oo":
            mailbox(draw, (box[0], box[1], box[0] + 4.2 * (box[3] - box[1]) / 2, box[3]), scale)
        elif letters:
            fitted(draw, font, letters, box, scale)
    texel = w / small.shape[1]
    sharp = blurred(mask, size, 0.3 * texel)
    halo = np.clip(blurred(mask, size, GLOW * texel) * 2.0 + blurred(mask, size, HAZE * texel) * 2.6, 0, 1)
    # the game's own colours: the lit letters, their glow, and the black behind
    rgb = small[..., :3].reshape(-1, 3).astype(np.float32)
    order = np.argsort(rgb.sum(1))
    core = rgb[order[int(len(order) * 0.97)]]
    glow = rgb[order[int(len(order) * 0.55)]]
    back = rgb[order[int(len(order) * 0.03)]]
    out = back + (glow - back) * halo[..., None]
    out = out + (np.minimum(core * 1.08, 255) - out) * sharp[..., None]
    return np.dstack([out, np.full((h, w, 1), 255, np.float32)])


def handset(draw, cx, cy, size, turn, fill):
    """a telephone receiver: two round ends on a bent handle, size wide, turned by turn degrees"""
    r = size * 0.19
    points = []
    for i in range(13):  # the handle, a shallow arc
        t = -1 + i / 6
        points.append((t * size * 0.38, -size * 0.12 * (1 - t * t)))
    c, s_ = np.cos(np.radians(turn)), np.sin(np.radians(turn))
    at = [(cx + x * c - y * s_, cy + x * s_ + y * c) for x, y in points]
    draw.line(at, fill=fill, width=int(r * 1.1), joint="curve")
    for x, y in (points[0], points[-1]):
        ex, ey = x, y + r * 0.55
        px, py = cx + ex * c - ey * s_, cy + ex * s_ + ey * c
        draw.ellipse((px - r, py - r * 0.8, px + r, py + r * 0.8), fill=fill)


def shape(size, box, scale, radius):
    """a key's face as a mask at scale: a rounded box in game texels"""
    w, h = size
    mask = Image.new("L", (w * FINE, h * FINE))
    left, top, right, bottom = (v * scale for v in box)
    ImageDraw.Draw(mask).rounded_rectangle((left, top, right, bottom), radius * scale, fill=255)
    return mask


def blurred(mask, size, spread):
    small = mask.resize(size, Image.BOX)
    return np.array(small.filter(ImageFilter.GaussianBlur(spread)) if spread else small).astype(np.float32) / 255


def lit(small, size):
    """the call keys lit: a big green receiver and a red one, glowing"""
    w, h = size
    texel = w / small.shape[1]
    scale = texel * FINE
    rgb = small[..., :3].astype(np.float32)
    out = np.zeros((h, w, 3), np.float32) + np.percentile(rgb.reshape(-1, 3), 2, 0)
    for middle, part, turn in (((10.8, 8.6), (slice(4, 16), slice(0, 22)), 0),
                               ((53.0, 8.6), (slice(4, 16), slice(42, 64)), 0)):
        own = rgb[part].reshape(-1, 3)
        order = np.argsort(own.sum(1))
        bright, mid = own[order[int(len(order) * 0.97)]], own[order[int(len(order) * 0.7)]]
        icon = Image.new("L", (w * FINE, h * FINE))
        handset(ImageDraw.Draw(icon), middle[0] * scale, middle[1] * scale, 17 * scale, turn, 255)
        face = blurred(icon, size, 0.3 * texel)[..., None]
        halo = np.clip(blurred(icon, size, 1.0 * texel) * 1.6 + blurred(icon, size, 3.0 * texel) * 2.0, 0, 1)[..., None]
        out = out + (mid - out) * halo
        # light strongest along the receiver's middle
        core = blurred(icon, size, 0.9 * texel)[..., None]
        colour = mid + (np.minimum(bright * 1.1, 255) - mid) * np.clip(core * 1.4 - 0.2, 0, 1)
        out = out * (1 - face) + colour * face
    return np.dstack([np.clip(out, 0, 255), np.full((h, w, 1), 255, np.float32)])


def unlit(small, size):
    """the call keys not lit: silver keys on the phone's grey, darker to the right"""
    w, h = size
    texel = w / small.shape[1]
    scale = texel * FINE
    rgb = small[..., :3].astype(np.float32)
    # the body: the game's own shading across, smoothed
    across = np.median(rgb[9:16], 0)
    across = np.array([np.array(Image.fromarray(across[:, c][None].astype(np.float32), "F").resize((w, 1), Image.BICUBIC))[0]
                       for c in range(3)]).T
    across = np.stack([np.convolve(np.pad(across[:, c], 2 * int(texel), mode="edge"), np.ones(int(texel) * 4) / (int(texel) * 4),
                                   "same")[2 * int(texel):-2 * int(texel)] for c in range(3)], -1)
    out = np.repeat(across[None], h, 0)
    yy = np.mgrid[0:h, 0:w][0].astype(np.float32) / texel
    for box, part in (((0.8, 1.2, 20.4, 7.6), (slice(2, 7), slice(1, 20))), ((44.0, 0.6, 62.4, 7.4), (slice(1, 7), slice(45, 62)))):
        own = rgb[part].reshape(-1, 3)
        body = np.percentile(own, 75, 0)
        mask = shape(size, box, scale, 2.6)
        face = blurred(mask, size, 0)[..., None]
        shadow = blurred(mask, size, 0.8 * texel)[..., None]
        out = out * (1 - 0.45 * shadow * (1 - face))
        # rounded: light along the top, darker toward the bottom edge
        t = np.clip((yy - box[1]) / (box[3] - box[1]), 0, 1)[..., None]
        shade = 1.18 - 0.42 * t + 0.25 * np.exp(-((t - 0.18) / 0.09) ** 2)
        out = out * (1 - face) + np.clip(body * shade, 0, 255) * face
        rim = np.clip(blurred(mask, size, 0)[..., None] - blurred(mask, size, 0.45 * texel)[..., None], 0, 1) * 2
        out = out * (1 - 0.35 * rim)
    return np.dstack([np.clip(out, 0, 255), np.full((h, w, 1), 255, np.float32)])


def redraw(stem, small, big):
    """big, drawn again if it is one of the phone's; small is the game's own."""
    size = big.shape[1], big.shape[0]
    if stem in ROWS:
        return keys(stem, small, size)
    if stem == LIT:
        return lit(small, size)
    if stem == UNLIT:
        return unlit(small, size)
    return big
