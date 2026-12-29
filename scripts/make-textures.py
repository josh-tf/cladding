"""Makes assets/T_*.png for the looks in assets/finishes.json (run with ../.toolchains/py/bin/python). Most are photo scans from ambientCG and
Poly Haven, both CC0, fetched into scans/ the first time; carbon, camo, stealth, the stripes and the flat and brushed ones are drawn here. For each look, tiling both ways:
T_<Look>_BC: colour. T_<Look>_N: relief, green down as Unreal wants it. T_<Look>_M: red = metal, green = roughness (as the game packs them),
blue = shade in the gaps.

All are held to what the game's own building textures measure (TX2D_FactoryBase, the concrete, asphalt and grip metal foundations; CL 520140
export, 2026-12-29), or they stand out beside them: 1024 pixels, colour 35 to 247, roughness .26 to .79 (.32 up on metal), slopes to .35."""
import io
import json
import math
import urllib.request
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw

root = Path(__file__).resolve().parents[1]
out, scans = root / "assets", root / "scans"
N = 1024
rng = np.random.default_rng(11)
Y, X = np.meshgrid(np.arange(N), np.arange(N), indexing="ij")

# look: scan, tint, contrast about the scan's own average, turn a quarter so that the grain runs up, how much of the colour to take out,
# what is under the paint. Such paint is made as white as the game's own and marked in the alpha, to take the building's colours in the game
SCANS = {
    "Oak": ("WoodFloor040", (1, 1, 1), 1, False),
    "SmokedOak": ("WoodFloor005", (1, 1, 1), 1, False),
    "Walnut": ("WoodFloor008", (1, 1, 1), 1, True),
    "Maple": ("WoodFloor039", (.94, .92, .9), 1.1, False),
    "Concrete": ("Concrete042A", (1.18, 1.19, 1.2), 1.1, False),
    "DarkConcrete": ("Concrete030", (.62, .63, .65), 1.15, False),
    "Brick": ("red_brick", (.84, .62, .56), 1.15, False),
    "WhiteMarble": ("Marble012", (1.14, 1.13, 1.09), 1.2, False),
    "BlackMarble": ("Marble016", (.9, .9, .9), 1, False),
    "Weathered": ("PaintedMetal010", (.9, .9, .88), 1, False, 0, "rust"),
    "Rust": ("Rust009", (.82, .8, .8), 1, False),
    "WornPaint": ("PaintedMetal008", (1, 1, 1), 1, False, 0, "steel"),
    "DarkSteel": ("Metal046B", (1, 1, 1), 1, False),
    "Riveted": ("MetalPlates002", (1, 1, 1), 1, False),
    "Corrugated": ("CorrugatedSteel005", (1, 1, 1), 1, False),
    "Patina": ("Metal058C", (1, 1, 1), 1, False),
    "Copper": ("Metal047A", (1, 1, 1), 1, False),
    "Sandstone": ("sandstone_blocks_08", (1.1, 1.05, .95), 1.15, False),
    "Bronze": ("Metal047B", (1, 1, 1), 1, False),
    "MossyStone": ("mossy_cobblestone", (1.15, 1.2, 1.1), 1.1, False),
    "Leather": ("fabric_leather_02", (1, 1, 1), 1, False),
}


def fetch(name):
    folder = scans / name
    if folder.exists():
        return folder
    get = lambda url: urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "texture-fetch/1.0"}), timeout=120).read()
    if name[0].isupper():
        with zipfile.ZipFile(io.BytesIO(get(f"https://ambientcg.com/get?file={name}_2K-JPG.zip"))) as pack:
            files = {Path(each).name: pack.read(each) for each in pack.namelist() if each.endswith(".jpg")}
    else:
        base = f"https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/{name}/{name}_%s_2k.jpg"
        files = {mine + ".jpg": get(base % theirs) for mine, theirs in (("Diffuse", "diff"), ("Rough", "rough"), ("nor_dx", "nor_dx"), ("AO", "ao"))}
    folder.mkdir(parents=True)
    for file, data in files.items():
        (folder / file).write_bytes(data)
    return folder


def write(look, colour, relief, rough, metal, shade, paint=None):
    colour = np.clip(colour, 0, 247)
    brightest = colour.max(axis=2, keepdims=True)
    colour = np.where(brightest < 35, colour + 35 - brightest, colour)  # only what is nearly black: strong colours keep their low channels
    rough = np.maximum(np.clip(rough, .26, .79), .32 * np.asarray(metal))
    relief = relief / np.maximum(relief[..., 2:], .2)
    steep = np.percentile(np.abs(relief[..., :2]), 95)
    relief = np.dstack([relief[..., :2] * min(1, .35 / max(steep, 1e-6)), np.ones((N, N))])
    whole = lambda v: (np.clip(np.broadcast_to(v, (N, N)), 0, 1) * 255).astype(np.uint8)
    if paint is not None:
        colour = np.dstack([colour, paint * 255])
    Image.fromarray(np.clip(colour, 0, 255).astype(np.uint8)).save(out / f"T_{look}_BC.png")
    relief = relief / np.linalg.norm(relief, axis=2, keepdims=True)
    Image.fromarray(np.clip(relief * 127.5 + 127.5, 0, 255).round().astype(np.uint8)).save(out / f"T_{look}_N.png")
    Image.fromarray(np.dstack([whole(metal), whole(rough), whole(shade)])).save(out / f"T_{look}_M.png")


# What M_CladdingBaked shows of a building's own texture that is missing: no paint and full light, no relief, half rough and no metal.
for name, plain in {"White": (255, 255, 255), "Flat": (128, 128, 255), "Matt": (0, 128, 0)}.items():
    Image.new("RGB", (4, 4), plain).save(out / f"T_Stock_{name}.png")


def scan(look, name, tint, contrast, turned, greyed=0, under=None):
    folder = fetch(name)

    def read(mode, size, *endings):
        for ending in endings:
            for file in folder.glob("*" + ending + ".jpg"):
                picture = np.asarray(Image.open(file).convert(mode).resize((size, size), Image.LANCZOS), float)
                return np.rot90(picture) if turned else picture
        return None

    colour = read("RGB", N, "_Color", "Diffuse")
    paint, bare = None, 0
    if under:  # the scans' paint is far brighter than what is under it
        paint = np.clip((colour[..., 0] - 130) / 60, 0, 1)
        grey = colour @ [.299, .587, .114]
        white = np.clip(grey / np.median(grey[paint == 1]), .6, 1.05) * 235
        if under == "steel":
            bare, colour = 1 - paint, np.dstack([np.clip(grey * 1.5 + 30, 70, 170)] * 3)
        colour = blend(colour, np.dstack([white] * 3), paint)
    colour = colour * (1 - greyed) + (colour @ [.299, .587, .114])[..., None] * greyed
    middle = colour.mean(axis=(0, 1))
    colour = ((colour - middle) * contrast + middle) * tint
    relief = read("RGB", N, "_NormalDX", "nor_dx") / 127.5 - 1
    if turned:  # the slopes turn with the picture
        relief = np.dstack([relief[..., 1], -relief[..., 0], relief[..., 2]])
    metal, shade = read("L", N, "_Metalness"), read("L", N, "_AmbientOcclusion", "AO")
    write(look, colour, relief, read("L", N, "_Roughness", "Rough") / 255, np.maximum(0 if metal is None else metal / 255, .8 * bare), 1 if shade is None else shade / 255, paint)


def noise(cells_x, cells_y):
    """Smooth value noise that tiles, 0 to 1."""
    grid = rng.random((cells_y, cells_x))
    y, x = Y * cells_y / N, X * cells_x / N
    x0, y0 = x.astype(int), y.astype(int)
    fx, fy = x - x0, y - y0
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    at = lambda i, j: grid[(y0 + j) % cells_y, (x0 + i) % cells_x]
    return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy


def slopes(height):
    """Relief of a height map, in pixels."""
    across = np.roll(height, 1, 1) - np.roll(height, -1, 1)
    down = np.roll(height, 1, 0) - np.roll(height, -1, 0)
    return np.dstack([across / 2, down / 2, np.ones((N, N))])


def blend(first, second, amount):
    return np.asarray(first, float) * (1 - amount[..., None]) + np.asarray(second, float) * amount[..., None]


def carbon():
    """2x2 twill: each thread goes over two and under two, one along per row. 32 threads across, 5 cm each: finer ones blur away in the game."""
    size = N // 32
    over = (X // size + Y // size) % 4 < 2
    across = np.where(over, Y % size + .5, X % size + .5) / size * 2 - 1
    rounded = np.sqrt(np.clip(1 - across**2, 0, 1))
    fibre = np.where(over, noise(8, 512), noise(512, 8))
    shade = np.where(over, 1.0, .3) * (.55 + .45 * rounded) * (.75 + .5 * fibre)
    write("Carbon", blend([10, 11, 12], [86, 90, 97], np.clip(shade, 0, 1)), slopes(3 * rounded + .5 * fibre), .16 + .1 * (1 - rounded), .3, 1)


def cloud(cells):
    return .6 * noise(cells, cells) + .28 * noise(cells * 2, cells * 2) + .12 * noise(cells * 5, cells * 5)


def picture(name, end, mode):
    return np.asarray(Image.open(next(fetch(name).glob("*" + end + ".jpg"))).convert(mode).resize((N, N), Image.LANCZOS), float)


def drawn():
    carbon()
    write("FlatBlack", blend([34, 34, 35], [39, 39, 40], noise(256, 256)), slopes(.3 * noise(256, 256)), .8, 0, 1)
    brushed = .65 * noise(8, 512) + .35 * noise(3, 256)
    write("Gold", blend([226, 192, 128], [248, 222, 168], brushed), slopes(.35 * brushed), .3 + .14 * brushed, 1, 1)
    fine = noise(256, 256)
    camo = np.full((N, N, 3), (104., 108., 72.))
    for tone, cells, share in (((62, 74, 48), 6, .42), ((128, 112, 82), 7, .27), ((42, 42, 38), 8, .17)):
        patch = cloud(cells)
        camo[patch > np.quantile(patch, 1 - share)] = tone
    write("Camo", camo * (.94 + .12 * fine[..., None]), slopes(.4 * fine), .72, 0, 1)
    # Hazard: the seams and scratches of a scanned blue plate, in yellow, and stripes with chips down to the steel.
    grey = picture("blue_metal_plate", "Diffuse", "L")
    grey = np.clip(grey / np.median(grey), .55, 1.25)[..., None] ** .6
    grain = cloud(24)
    worn = np.clip((grain - np.quantile(grain, .955)) * 25, 0, 1)
    yellow, black = np.array((232., 172., 34.)), np.array((38., 38., 40.))
    write("SafetyYellow", yellow * grey, picture("blue_metal_plate", "nor_dx", "RGB") / 127.5 - 1, .5 + .08 * fine, 0, 1)
    striped = np.where(((X + Y) % 512 < 256)[..., None], yellow, black)
    write("Stripes", blend(striped * grey, np.full((N, N, 3), (92., 92., 94.)), worn), slopes(-1.5 * worn), .5 + .08 * fine, .8 * worn, 1)
    # Stealth: flat triangles that each catch the light a little differently, as on a stealth plane, with thin seams.
    cells = 4; size = N // cells
    i, j = X // size, Y // size
    u, v = (X % size + .5) / size, (Y % size + .5) / size
    down = (i + j) % 2 == 0
    cross = np.where(down, u - v, u + v - 1)
    half = (cross > 0).astype(int)
    pick = rng.permutation(cells * cells * 2).reshape(cells, cells, 2)[j, i, half] / (cells * cells * 2 - 1)
    edge = np.minimum.reduce([u, 1 - u, v, 1 - v, np.abs(cross) / 2 ** .5]) * size
    seam = np.clip(1 - edge / 2.5, 0, 1)
    tone = (46 + 34 * pick) * (.97 + .06 * fine) * (1 - .35 * seam)
    lean = rng.uniform(-.16, .16, (cells, cells, 2, 2))[j, i, half]
    write("Stealth", tone[..., None] * np.array((.97, 1, 1.05)), np.dstack([lean, np.ones((N, N))]) + slopes(-1.2 * seam) * (1, 1, 0), .5 + .14 * pick, .25, 1 - .4 * seam)
    # Blush: quilted leather in pink.
    grey = picture("Leather034C", "_Color", "L")
    grey = np.clip(grey / np.median(grey), .5, 1.5)[..., None] ** .3
    shade = picture("Leather034C", "_AmbientOcclusion", "L") / 255
    relief = picture("Leather034C", "_NormalDX", "RGB") / 127.5 - 1
    puff = np.clip(np.abs(relief[..., :2]).max(axis=2) / .35, 0, 1)[..., None]  # darker towards the seams, or the quilting is lost from a few steps away
    write("Blush", np.array((240., 142., 176.)) * grey * (1 - .38 * puff), relief, picture("Leather034C", "_Roughness", "L") / 255, 0, shade)


finishes = json.loads((out / "finishes.json").read_text())
for look, (name, *rest) in SCANS.items():
    scan(look, name, *rest)
drawn()

corner = Image.fromarray(((np.add.outer(np.arange(640), np.arange(640)) > 860) * 255).astype(np.uint8))
disc = Image.new("L", (640, 640))
ImageDraw.Draw(disc).ellipse((0, 0, 639, 639), fill=255)
for finish, about in finishes.items():  # the Customizer's picture: the main look, with the second across the corner, round as the plate it is shown on
    main, second = (Image.open(out / f"T_{about[which][0]}_BC.png").crop((0, 0, 640, 640)) for which in ("main", "second"))
    if "swatch" in about:  # in two colours, as it takes any
        main, second = (Image.composite(ImageChops.multiply(each.convert("RGB"), Image.new("RGB", each.size, tuple(paint))), each.convert("RGB"), each.getchannel("A"))
                        for each, paint in zip((main, second), about["swatch"]))
    main.paste(second, (0, 0), corner)
    main.putalpha(disc)
    for size in (256, 512):
        main.resize((size, size), Image.LANCZOS).save(out / f"T_Icon{finish}_{size}.png")

# The Skins tab's picture: sample chips on a pin, solid white as the game's other tabs. Drawn 16 times as large.
tab = Image.new("L", (1024, 1024))
pen, pin = ImageDraw.Draw(tab), (15, 51)
for angle in (76, 38, 0):
    for wide, tall, tone in ((12.5, 48, 0), (9.5, 45, 255)):  # a gap around each, then the chip
        c, s = math.cos(math.radians(angle)), math.sin(math.radians(angle))
        pen.polygon([((pin[0] + x * c - y * s) * 16, (pin[1] + x * s + y * c) * 16) for x, y in ((-wide, 0), (-wide, -tall), (wide, -tall), (wide, 0))], fill=tone)
        pen.ellipse([(at + way * wide) * 16 for way in (-1, 1) for at in pin], fill=tone)
pen.ellipse([(at + way * 3.6) * 16 for way in (-1, 1) for at in pin], fill=0)
chips = Image.new("RGBA", (64, 64), "white")
chips.putalpha(tab.resize((64, 64), Image.LANCZOS))
chips.save(out / "T_SkinsTab.png")
