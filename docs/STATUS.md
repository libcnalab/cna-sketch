# Status

State of 2026-12-26. The scope of version 1.0 (milestones M0 to M4) is written; the list below says what of it is missing.

| Milestone | Content | State |
|---|---|---|
| M0 | window, 3D view, axes, orbit, pan, zoom | done |
| M1 | line, rectangle, push/pull, select, eraser, inference, exact dimensions, undo, `.csk` | done |
| M2 | circle, arc, polygon, freehand, move, rotate, scale, offset, follow me, tape measure, protractor | done |
| M3 | groups, components, materials, textures, layers, outliner, entity info | done, but for what is listed below |
| M4 | styles, shadows, fog, sections, scenes, animation, dimensions, text, walk | done, but for what is listed below |

## How it was tested

- 125 tests of geometry, tools, commands and files, without a window, with AddressSanitizer and UndefinedBehaviorSanitizer.
- By eye, in a private X server with software OpenGL (`tools/run_in_window.sh`): drawing and typed dimensions, most tools, all panels, styles,
  shadows, fog, sections, scenes and their animation, components, opening and saving.
- By eye, for Materials, Components and Styles: choosing and applying from the library, the color wheel, tinted textures, opacity, both ways of
  matching a color, collections of the user, textures with holes, the pins of a texture, placing a component, statistics, mixing styles, watermarks.
- Only by tests: replacing components, `.cskm` and `.csks`, unique textures. Not tried: whatever opens a file dialog of the system in these three
  windows (own pictures, watermarks, Save As), as the private X server has none.
- Only by tests, not in the window: Follow Me, Protractor, freehand and arcs, Hide Rest of Model, Hide Similar Components.
- Not tested at all: Windows and macOS, other renderers of CNA than OpenGL ES 3, graphics tablets, very large models, speed.

## Missing compared with SketchUp 8

Left out of 1.0 although it belongs to its subjects:

- moving the axes of the model (Tools > Axes)
- components that cut an opening into the face they lie on, or stick to it
- two-point perspective
- textures that are projected, the pins that bend a texture into perspective, and editing a picture in another program
- shadows of components that face the camera as if they faced the sun
- a window with preferences; choosing the shortcuts

Planned for later (M5): Intersect Faces, Outer Shell and other solid tools, 3D text, terrain, export to PNG, OBJ and glTF, import of OBJ.
Later still: Match Photo, dynamic components, printing.

Not planned: `.skp` files, 3D Warehouse, Google Earth, Building Maker, LayOut, Ruby scripts.

## Before a release

- `CnaView` is on the branch `cna-view` of cna-ui, not in its main line. `SKETCH_CNAUI_ROOT` points to a worktree of it until it is merged.
- There is no installer or package; what has to go with a binary is in `THIRD_PARTY_NOTICES.md`.
