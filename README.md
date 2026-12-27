# CNA Sketch

A program for drawing in three dimensions, in the manner of SketchUp 8: draw lines and rectangles, pull faces into bodies, type exact
dimensions. Written in C++23 on [CNA](https://github.com/libcna/cna) (the 3D view) and CNAUI (windows, menus, panels). MIT license.

It is an independent work: no code, icons, textures, components or texts come from SketchUp, and its files (`.skp`) are not read. SketchUp is
a trademark of its owner, who has nothing to do with this program.

![A house with a garden, dimensions, shadows and a section plane](docs/images/house.png)

| | |
|---|---|
| ![A line that ends in line with the corner of a box, to which a dotted line leads](docs/images/line-from-point.png) | ![The windows Components and Materials beside the house](docs/images/library.png) |
| A dotted line shows with which point the end of a line is in line | Components and materials to choose from |
| ![The house cut open by a section plane](docs/images/section.png) | |
| A scene with a section through the house | |

## What it does

- **Drawing**: line, arc, freehand, rectangle, circle, polygon. Lines snap to ends, midpoints, edges, faces, intersections and the directions
  of the axes; a dotted line shows when one is in line or level with a point visited before. Arrow keys and Shift hold a direction. Closed flat loops become faces, lines across faces divide them.
- **Changing**: push/pull, follow me, offset, move, rotate, scale, eraser, copies in rows (`5x`, `/5`), 100 steps of undo.
- **Learning**: Window > Instructor tells how to work with the tool in hand.
- **Keeping**: the file as it was before the last save, and a copy of what is not saved yet, offered after a crash.
- **Exact dimensions**: type a number at any time; it stands in the box at the lower right and Enter takes it. Units per number (`2.5m`,
  `6'4 1/2"`), absolute (`[1,2,3]`) and relative (`<1,2,3>`) points.
- **Solids**: outer shell, union, intersect, subtract, trim and split of solid groups; edges where faces meet; volumes.
- **Terrain**: level ground in squares or ground between contour lines, raised and lowered around a point, pressed flat under a house, lines drawn
  onto it, more detail where it is needed.
- **3D text**: letters of any installed font as faces or bodies.
- **Organising**: groups, components, layers, outliner, hidden and locked parts, entity info.
- **Materials**: more than 500 colors and textures in 19 collections and one's own collections, a color wheel and HLS, HSB, RGB, textures in other colors,
  opacity, taking colors from the model or the view; textures are moved, turned, stretched, fitted on a face, laid in perspective
  and projected onto other faces.
- **Components**: doors, windows, furniture, plants and more to place, one's own collections, statistics, replacing one by another. Doors and windows
  stick to the wall, slide along it and cut their opening into it.
- **Styles**: 40 and more to choose from, all their parts to edit, watermarks, mixing one style out of several.
- **Looking**: shadows of the sun at any place and time, fog,
  section planes, scenes with animated transitions, walking and looking around, perspective with two vanishing points. A camera can be matched to a photo,
  which then is drawn over and projected onto the faces.
- **One's own ways**: keys for every command of the menus, one's own drawings as templates for new ones.
- **Importing**: COLLADA with its components, 3DS and Wavefront OBJ with materials and textures, other `.csk` models as components, ground from heights (`.dem`, `.asc`), drawings (`.dxf`), pictures onto faces, as textures or to match the camera with.
- **Exporting**: pictures (PNG, in any size, also with a transparent background), the scenes as a film (AVI) or as single pictures, PDF, COLLADA, Wavefront OBJ, glTF, DXF, and a table of the parts with their sizes, areas and volumes (CSV).
- **Printing**: on a page of any usual size, without perspective also to a scale such as 1 : 50. It needs CUPS (Linux, macOS).
- **Measuring**: axes that can be placed anywhere, tape measure, protractor, guides, dimensions that follow what they measure, radius and
  diameter, texts.

A new window has one tool bar with what one needs first; the others are in View > Toolbars. At its handle a bar is
dragged to another place at the top, at the left or at the right.

What is missing compared with SketchUp 8 is listed in [docs/STATUS.md](docs/STATUS.md).

## Building

Linux, a C++23 compiler, CMake 3.25, Ninja, zlib, nlohmann_json 3.11, FreeType, HarfBuzz, and the checkouts of CNA and its siblings beside
this one. The 3D view needs `CnaView`, so CNAUI has to be on its branch `cna-view` or on one that this is merged into:

    ../cna  ../sharp-runtime  ../easy-gl  ../meta-gl
    ../cna-ui                 (or set SKETCH_CNAUI_ROOT)

    cmake --preset default
    cmake --build --preset default --target cna-sketch
    build/cna-sketch examples/house.csk

The libraries without the window, with sanitizers, and their tests:

    cmake --preset asan
    cmake --build --preset asan
    ctest --preset asan

## More

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): the parts of the program and why they are as they are
- [docs/FORMAT.md](docs/FORMAT.md): the file formats `.csk`, `.cskm`, `.csks`
- [docs/STATUS.md](docs/STATUS.md): what is done, how it was tested, what is missing
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
