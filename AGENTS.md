# Notes for working in this repository

- **Clean room.** Nothing may come from SketchUp: no code (nor decompiling), icons, cursors, textures, components, templates or help texts.
  What it does may be described and done again. Icons are drawn in `src/app/Icons.cpp`, textures are computed in `src/core/Textures.cpp`.
  No code from `cna-studio` (Ms-PL) either.
- **The 3D view is CNA, everything around it CNAUI.** CNAUI's own 3D (JavaFX's shapes, `SubScene`) is not used.
- The name of the program is CNA Sketch, its user interface is English.
- The sibling repositories are read-only from here; `CnaView` is developed on the branch `cna-view` of cna-ui.
- Modules, from bottom to top: `core`, `tools`, `render`, `app`. A module knows only those below it; `core` and `tools` know neither CNA nor
  CNAUI, so that what the user does can be tested without a window (`tests/Hand.hpp` plays the user).
- Build with at most 3 jobs, in `build` (preset `default`) and `build-asan` (preset `asan`) only; ccache as in the rules of `../CLAUDE.md`.
- Every change of the model goes through `Document::begin()`/`commit()` or `adjust()`. Meshes are to stay sound: `Mesh::problems()` in tests.
- Tests for geometry, tools and files are required. What only the eye can judge is checked with `tools/run_in_window.sh`, which runs the
  program in an X server of its own; never run it on the user's desktop.
- Use the graphics device only while the view is drawn (`CnaView::setOnRender`); between frames CNA drops draw calls silently.
- The format is described in `docs/FORMAT.md`; whoever changes `src/core/File.cpp` changes it, too. What an older program would read
  wrongly needs a new `VERSION`.
- Commit and push only when the owner asks.
