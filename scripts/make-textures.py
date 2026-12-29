"""Makes assets/T_*.png for the looks in assets/finishes.json (run with ../.toolchains/py/bin/python). Most are photo scans from ambientCG and
Poly Haven, both CC0, fetched into scans/ the first time; carbon, flat black and gold are drawn here. For each look, tiling both ways:
T_<Look>_BC: colour. T_<Look>_N: relief, green down as Unreal wants it. T_<Look>_M: red = metal, green = roughness (as the game packs them),
blue = shade in the gaps.

All are held to what the game's own building textures measure (TX2D_FactoryBase, the concrete, asphalt and grip metal foundations; CL 520140
export, 2026-12-29), or they stand out beside them: 1024 pixels, colour 35 to 247, roughness .26 to .79 (.32 up on metal), slopes to .35."""
import io
import json
import urllib.request
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image

root = Path(__file__).resolve().parents[1]
out, scans = root / "assets", root / "scans"
N = 1024
rng = np.random.default_rng(11)
Y, X = np.meshgrid(np.arange(N), np.arange(N), indexing="ij")

# look: scan, tint, contrast about the scan's own average, turn a quarter so that the grain runs up, how much of the colour to take out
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
    "Weathered": ("PaintedMetal010", (.9, .9, .88), 1, False),
    "Rust": ("Rust009", (.82, .8, .8), 1, False),
    "WornOrange": ("PaintedMetal008", (.98, .99, 1.25), 1, False, .28),  # to the default FICSIT orange
    "DarkSteel": ("Metal046B", (1, 1, 1), 1, False),
    "Riveted": ("MetalPlates002", (1, 1, 1), 1, False),
    "Corrugated": ("CorrugatedSteel005", (1, 1, 1), 1, False),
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


def write(look, colour, relief, rough, metal, shade):
    colour = np.clip(colour, 0, 247)
    brightest = colour.max(axis=2, keepdims=True)
    colour = np.where(brightest < 35, colour + 35 - brightest, colour)  # only what is nearly black: strong colours keep their low channels
    rough = np.maximum(np.clip(rough, .26, .79), .32 * np.asarray(metal))
    relief = relief / np.maximum(relief[..., 2:], .2)
    steep = np.percentile(np.abs(relief[..., :2]), 95)
    relief = np.dstack([relief[..., :2] * min(1, .35 / max(steep, 1e-6)), np.ones((N, N))])
    whole = lambda v: (np.clip(np.broadcast_to(v, (N, N)), 0, 1) * 255).astype(np.uint8)
    Image.fromarray(np.clip(colour, 0, 255).astype(np.uint8)).save(out / f"T_{look}_BC.png")
    relief = relief / np.linalg.norm(relief, axis=2, keepdims=True)
    Image.fromarray(np.clip(relief * 127.5 + 127.5, 0, 255).round().astype(np.uint8)).save(out / f"T_{look}_N.png")
    Image.fromarray(np.dstack([whole(metal), whole(rough), whole(shade)])).save(out / f"T_{look}_M.png")


def scan(look, name, tint, contrast, turned, greyed=0):
    folder = fetch(name)

    def read(mode, size, *endings):
        for ending in endings:
            for file in folder.glob("*" + ending + ".jpg"):
                picture = np.asarray(Image.open(file).convert(mode).resize((size, size), Image.LANCZOS), float)
                return np.rot90(picture) if turned else picture
        return None

    colour = read("RGB", N, "_Color", "Diffuse")
    colour = colour * (1 - greyed) + (colour @ [.299, .587, .114])[..., None] * greyed
    middle = colour.mean(axis=(0, 1))
    colour = ((colour - middle) * contrast + middle) * tint
    relief = read("RGB", N, "_NormalDX", "nor_dx") / 127.5 - 1
    if turned:  # the slopes turn with the picture
        relief = np.dstack([relief[..., 1], -relief[..., 0], relief[..., 2]])
    metal, shade = read("L", N, "_Metalness"), read("L", N, "_AmbientOcclusion", "AO")
    write(look, colour, relief, read("L", N, "_Roughness", "Rough") / 255, 0 if metal is None else metal / 255, 1 if shade is None else shade / 255)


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


def drawn():
    carbon()
    write("FlatBlack", blend([34, 34, 35], [39, 39, 40], noise(256, 256)), slopes(.3 * noise(256, 256)), .8, 0, 1)
    brushed = .65 * noise(8, 512) + .35 * noise(3, 256)
    write("Gold", blend([226, 192, 128], [248, 222, 168], brushed), slopes(.35 * brushed), .3 + .14 * brushed, 1, 1)


finishes = json.loads((out / "finishes.json").read_text())
for look, (name, *rest) in SCANS.items():
    scan(look, name, *rest)
drawn()

corner = Image.fromarray(((np.add.outer(np.arange(640), np.arange(640)) > 860) * 255).astype(np.uint8))
for finish, about in finishes.items():  # the Customizer's picture: the main look, with the second across the corner
    main, second = (Image.open(out / f"T_{about[which][0]}_BC.png").crop((0, 0, 640, 640)) for which in ("main", "second"))
    main.paste(second, (0, 0), corner)
    for size in (256, 512):
        main.resize((size, size), Image.LANCZOS).save(out / f"T_Icon{finish}_{size}.png")
quarters = Image.new("RGB", (256, 256))
for i, finish in enumerate(("Oak", "WhiteMarble", "Brick", "Carbon")):
    quarters.paste(Image.open(out / f"T_Icon{finish}_256.png").resize((128, 128), Image.LANCZOS), (i % 2 * 128, i // 2 * 128))
quarters.resize((128, 128), Image.LANCZOS).save(root / "Cladding/Resources/Icon128.png")

used = {about[which][0] for about in finishes.values() for which in ("main", "second")}
for look in used:
    for kind in ("BC", "N", "M"):
        picture = np.asarray(Image.open(out / f"T_{look}_{kind}.png"), float)  # a seam is a jump at the edge bigger than any inside
        inside = max(np.abs(np.diff(picture, axis=a)).mean(axis=(1 - a, 2)).max() for a in (0, 1))
        edge = max(np.abs(picture[0] - picture[-1]).mean(), np.abs(picture[:, 0] - picture[:, -1]).mean())
        if edge > inside * 1.5 + 1:
            print(f"T_{look}_{kind} may show a seam: {edge:.1f} at the edge, {inside:.1f} inside")
print(len(finishes), "finishes from", len(used), "looks")
