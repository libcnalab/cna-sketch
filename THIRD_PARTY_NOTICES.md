# Third-party notices

CNA Sketch itself is under the MIT license (see `LICENSE`). It uses:

| Component | Used for | How | License |
|---|---|---|---|
| stb_image, stb_image_write | reading and writing pictures | bundled in `third_party/stb`, compiled into the program | MIT or public domain, see `third_party/stb/LICENSE` |
| nlohmann/json | the model in files | headers, compiled into the program | MIT |
| zlib | packing files | linked | zlib license |
| FreeType | the outlines of letters for 3D text | linked | FreeType License (BSD-like) |
| CNA | window, input, graphics | linked (`libcna`) | Microsoft Public License (Ms-PL), see `LICENSE`, `NOTICE.md` and `THIRD_PARTY_NOTICES.md` of CNA |
| CNAUI | menus, panels, dialogs | compiled into the program | MIT; it brings DejaVu fonts, FreeType and HarfBuzz, see its `THIRD_PARTY_NOTICES.md` |
| sharp-runtime, easy-gl, meta-gl | below CNA | through CNA | MIT |
| SDL3, SDL3_mixer | below CNA | linked | zlib license |
| GoogleTest | tests only | from CNA's checkout, not distributed | BSD 3-Clause |

Who distributes binaries must pass on the licenses of all of these, Ms-PL among them.

SketchUp is a trademark of its owner. Nothing of SketchUp is contained in this program.
