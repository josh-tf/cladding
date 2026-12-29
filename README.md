# Cladding

Puts new materials in Satisfactory's Customizer, as skins you paint onto buildings. **Test version:** eleven finishes, on
[Hyperstorage](https://github.com/josh-tf/hyperstorage)'s containers and tanks. Each is a pair: one look for the main colour's parts, another for the second's.

In the build gun's Customizer, open Skins, pick one and paint a container. "Reset" there takes it off again. They are free and there from the start.
Everyone on a server needs the mod, and so does the server.

- `assets/finishes.json` lists the finishes. A new one also goes in `Finishes` in `Cladding.cpp`, and its name and description in `Label` there.
- `scripts/make-textures.py` makes the textures, held to the ranges of the game's own; `scripts/make-assets.py` makes the materials and skins during a build.
- `scripts/build.sh` builds it (from the folder above: `flock -o /tmp/build.lock scripts/build cladding`), `scripts/self-test.sh` a build with in-game checks.
- `translations/` holds the text in 12 more languages, machine translated. Corrections are welcome: see [translations](translations/README.md).

The wood, stone, brick, rust and metal are photo scans from [ambientCG](https://ambientcg.com) and [Poly Haven](https://polyhaven.com), all CC0.
