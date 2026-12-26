# Status

State of 2026-12-26. The scope of version 1.0 (milestones M0 to M4) is written, and of M5 the openings, the exports, the solid tools
and the axes; the lists below say what is missing.

| Milestone | Content | State |
|---|---|---|
| M0 | window, 3D view, axes, orbit, pan, zoom | done |
| M1 | line, rectangle, push/pull, select, eraser, inference, exact dimensions, undo, `.csk` | done |
| M2 | circle, arc, polygon, freehand, move, rotate, scale, offset, follow me, tape measure, protractor | done |
| M3 | groups, components, materials, textures, layers, outliner, entity info | done, but for what is listed below |
| M4 | styles, shadows, fog, sections, scenes, animation, dimensions, text, walk | done, but for what is listed below |
| M5 | openings of doors and windows, export to PNG, OBJ and glTF, Intersect Faces, solid tools, axes; 3D text, terrain, import of OBJ | the last three are missing |

## How it was tested

- 162 tests of geometry, tools, commands and files, without a window, with AddressSanitizer and UndefinedBehaviorSanitizer.
- By eye, in a private X server with software OpenGL (`tools/run_in_window.sh`): drawing and typed dimensions, most tools, all panels, styles,
  shadows, fog, sections, scenes and their animation, components, opening and saving.
- By eye, for Materials, Components and Styles: choosing and applying from the library, the color wheel, tinted textures, opacity, both ways of
  matching a color, collections of the user, textures with holes, the pins of a texture, placing a component, statistics, mixing styles, watermarks.
- By eye, the dialogs for files of these windows: a picture of one's own as a texture, a watermark, Save As, opening a collection.
- By eye: placing doors and windows, sliding them, push/pull of the wall with them; the exports from the menu; union, subtract, Intersect Faces,
  the axes. Exported OBJ and glTF files were read by Assimp and Blender, with the right size, materials and textures.
- Only by tests: replacing components, `.cskm` and `.csks`, unique textures, Outer Shell, Trim, Split, Intersect (of solids), the axes of a group.
- Only by tests, not in the window: Follow Me, Protractor, freehand and arcs, Hide Rest of Model, Hide Similar Components.
- Not tested at all: Windows and macOS, other renderers of CNA than OpenGL ES 3, graphics tablets, very large models, speed.

## Missing compared with SketchUp 8

Left out of 1.0 although it belongs to its subjects:

- two-point perspective
- textures that are projected, the pins that bend a texture into perspective, and editing a picture in another program
- shadows of components that face the camera as if they faced the sun
- a window with preferences; choosing the shortcuts

First after 1.0, as the owner has asked: bring the layout of the user interface (menus, tool bars, windows, their places) and the way the tools
behave nearer to SketchUp 8, compared side by side with the original, in icons and texts of our own.

Planned for later (the rest of M5): 3D text, terrain, import of OBJ.

Known limits of what is new:

- Solid tools need groups without groups inside. Where the result would touch itself along an edge only, they say so and change nothing.
- An opening is cut where the component lies in the plane of the face; a far side of the wall is opened, too, if the component reaches it.
- Exports have no texts, dimensions, shadows or section cuts, but for the picture, which shows what the view shows.

Later still: Match Photo, dynamic components, printing.

Not planned: `.skp` files, 3D Warehouse, Google Earth, Building Maker, LayOut, Ruby scripts.

## Before a release

- `CnaView` is on the branch `cna-view` of cna-ui, not in its main line. `SKETCH_CNAUI_ROOT` points to a worktree of it until it is merged.
- There is no installer or package; what has to go with a binary is in `THIRD_PARTY_NOTICES.md`.
