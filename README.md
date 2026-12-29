# Cladding

![Cladding](docs/media/banner.png)

An unofficial [Satisfactory](https://www.satisfactorygame.com/) mod: nineteen finishes, from wood, stone and metal to leather and camo, for the buildings you already have. Paint them on in the game's own Customizer.

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers. In beta.

## Get started

1. Take out the build gun and open the **Customizer**.
2. Open **Skins** and pick a finish. They are free and unlocked from the start.
3. Paint a building. **Reset**, in the same place, takes the finish off again.

## The finishes

Each finish is a pair. The main look goes on the panels, and the second on the frame and on the parts that take your second colour.

Weathered and Worn Paint wear your own swatch colours, so theirs below are only examples.

| Preview | Finish | Panels | Frame |
| --- | --- | --- | --- |
| <img src="docs/media/finish-Oak.webp" width="180" alt="A storage container in Oak"> | **Oak** | Light oak planks | Dark smoked oak |
| <img src="docs/media/finish-Walnut.webp" width="180" alt="A storage container in Walnut"> | **Walnut** | Walnut planks | Pale maple |
| <img src="docs/media/finish-Carbon.webp" width="180" alt="A storage container in Carbon"> | **Carbon** | Carbon fibre weave | Flat black |
| <img src="docs/media/finish-Concrete.webp" width="180" alt="A storage container in Concrete"> | **Concrete** | Smooth concrete | Dark concrete |
| <img src="docs/media/finish-Brick.webp" width="180" alt="A storage container in Brick"> | **Brick** | Red brick | Concrete |
| <img src="docs/media/finish-WhiteMarble.webp" width="180" alt="A storage container in White Marble"> | **White Marble** | Polished white marble | Brushed gold |
| <img src="docs/media/finish-BlackMarble.webp" width="180" alt="A storage container in Black Marble"> | **Black Marble** | Polished black marble | Brushed gold |
| <img src="docs/media/finish-Weathered.webp" width="180" alt="A storage container in Weathered, with example swatch colours"> | **Weathered** | Your main colour, chipped down to rust | Your second colour, chipped down to rust |
| <img src="docs/media/finish-WornOrange.webp" width="180" alt="A storage container in Worn Paint, with example swatch colours"> | **Worn Paint** | Your main colour, chipped down to steel | Your second colour, chipped down to steel |
| <img src="docs/media/finish-Riveted.webp" width="180" alt="A storage container in Riveted"> | **Riveted** | Riveted plates | Dark steel |
| <img src="docs/media/finish-Corrugated.webp" width="180" alt="A storage container in Corrugated"> | **Corrugated** | Weathered corrugated steel | Bare rust |
| <img src="docs/media/finish-Patina.webp" width="180" alt="A storage container in Patina"> | **Patina** | Green aged copper | Copper |
| <img src="docs/media/finish-Sandstone.webp" width="180" alt="A storage container in Sandstone"> | **Sandstone** | Pale sandstone blocks | Dark bronze |
| <img src="docs/media/finish-MossyStone.webp" width="180" alt="A storage container in Mossy Stone"> | **Mossy Stone** | Cobbles with moss in the gaps | Dark concrete |
| <img src="docs/media/finish-Leather.webp" width="180" alt="A storage container in Leather"> | **Leather** | Worn tan leather | Dark steel |
| <img src="docs/media/finish-Camo.webp" width="180" alt="A storage container in Camo"> | **Camo** | Green, tan and black camouflage | Flat black |
| <img src="docs/media/finish-Hazard.webp" width="180" alt="A storage container in Hazard"> | **Hazard** | Yellow metal plates | Black and yellow stripes |
| <img src="docs/media/finish-Stealth.webp" width="180" alt="A storage container in Stealth"> | **Stealth** | Dark angled facets | Flat black |
| <img src="docs/media/finish-Blush.webp" width="180" alt="A storage container in Blush"> | **Blush** | Quilted pink leather | White marble |

## What it works on

- The game's machines, generators, containers, power poles, splitters, foundations, walls and most other buildings.
- The game's conveyor belts, lifts and pipes, in every tier.
- My other mods, if you have them. You don't need any of them:
  - [Hyperbelt](https://github.com/josh-tf/hyperbelt): belts and lifts.
  - [Hyperpipes](https://github.com/josh-tf/hyperpipes): pipes.
  - [Hyperstorage](https://github.com/josh-tf/hyperstorage): containers and tanks.
  - [Hypermachines](https://github.com/josh-tf/hypermachines): Awesome Sinks.

These keep the game's look:

- Decals, glass, screens, lights and bare steel, such as rails and ladders.
- The moving parts inside some machines.
- Machines far away, where the game shows a flat picture instead.
- The moving surface of conveyor belts, and the lights on belts and lifts.
- Hypertubes, railway tracks and signals, sign poles and ladders.

## Good to know

- A finish covers your swatch colours, except Weathered and Worn Paint, which wear them. Reset it and they are back.
- On foundations, walls, poles and splitters, the finish may only show once you've painted it, not while you aim.
- Going from a FICSMAS skin to a finish, reset the building first, or parts of the old skin can stay on.
- Building a higher tier over a belt, lift or pipe gives you a plain one: the game drops its paint, swatches included. Paint it again.
- Everyone on a server needs the mod, and so does the server. Use the same version everywhere.
- Beta: the finishes are checked on a dedicated server by the mod's own tests, but playing on one with other players hasn't been tried yet.
- Keep a backup of saves you test with, and reset your finishes before you uninstall.

[Report a problem](https://github.com/josh-tf/cladding/issues)

## Help translate

Cladding follows your game's language: English and 12 more. They are machine translations, so corrections are welcome. See [translations](translations/README.md).

## See also

More of my mods, for bigger and faster factories: **[the Hyper series](https://github.com/josh-tf/hyper-series)**.

## Development

```sh
bash scripts/build.sh
```

It needs the Satisfactory modding toolchain and makes the release zips in `dist/`.

- `assets/finishes.json` lists the finishes. A new one also goes in `Finishes` in `Cladding.cpp`, with its name and description in `Label` there.
- `scripts/make-textures.py` makes the textures, held to the ranges of the game's own. `scripts/make-assets.py` makes the materials and skins during a build.
- `scripts/make-media.py` makes the pictures of the banner and of each finish. It needs the game's models, which are not in this repo.
- `scripts/self-test.sh` builds a version for the Linux dedicated server that checks the mod in the game. Never ship that build, and never run it on a save you care about.

## Credits

The wood, stone, brick, rust and metal are photo scans from [ambientCG](https://ambientcg.com) and [Poly Haven](https://polyhaven.com), all CC0. Satisfactory and FICSIT belong to Coffee Stain.

[MIT](LICENSE)
