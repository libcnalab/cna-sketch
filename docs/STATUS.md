# Status

State of 2026-12-27. The scope of version 1.0 (milestones M0 to M4) and M5 are written, and the window is laid out in the manner of
SketchUp 8; the lists below say what is missing.

| Milestone | Content | State |
|---|---|---|
| M0 | window, 3D view, axes, orbit, pan, zoom | done |
| M1 | line, rectangle, push/pull, select, eraser, inference, exact dimensions, undo, `.csk` | done |
| M2 | circle, arc, polygon, freehand, move, rotate, scale, offset, follow me, tape measure, protractor | done |
| M3 | groups, components, materials, textures, layers, outliner, entity info | done, but for what is listed below |
| M4 | styles, shadows, fog, sections, scenes, animation, dimensions, text, walk | done, but for what is listed below |
| M5 | openings of doors and windows, export to PNG, PDF, OBJ and glTF, printing, Intersect Faces, solid tools, axes; 3D text, terrain, import of OBJ | done |

## How it was tested

- 339 tests of geometry, tools, commands and files, without a window, with AddressSanitizer and UndefinedBehaviorSanitizer.
- By eye, in a private X server with software OpenGL (`tools/run_in_window.sh`): drawing and typed dimensions, most tools, all panels, styles,
  shadows, fog, sections, scenes and their animation, components, opening and saving.
- By eye, for Materials, Components and Styles: choosing and applying from the library, the color wheel, tinted textures, opacity, both ways of
  matching a color, collections of the user, textures with holes, the pins of a texture, placing a component, statistics, mixing styles, watermarks.
- By eye, the dialogs for files of these windows: a picture of one's own as a texture, a watermark, Save As, opening a collection.
- By eye: placing doors and windows, sliding them, push/pull of the wall with them; the exports from the menu; union, subtract, Intersect Faces,
  the axes. Exported OBJ and glTF files were read by Assimp and Blender, with the right size, materials and textures.
- By eye: menus, tool bars, preferences, what a new drawing begins with; placing 3D text, importing an OBJ file with a texture and glass, making
  a grid, Smoove, Stamp, a material for one face only.
- Side by side with SketchUp 8: how a new drawing looks, the light, edges and selected faces, tool bars, the menus Camera and File, what a right
  click offers for faces, edges and curves; two-point perspective, areas, templates, section planes on a face,
  the pages of Model Info, choosing shortcuts.
- By eye: writing and changing texts in the view, dimensions of edges and circles, their following a push/pull, places of their numbers,
  Entity Info of a circle, turning a group with the crosses of Move, moving tool bars.
- By eye: export of a PDF; printing, with a program in the place of `lp` that only keeps the file. A box of 2000 mm printed 1 : 20 measures
  100 mm on the page. Nothing was sent to a real printer.
- A user who tries everything in no order (`tests/RandomTests.cpp`): after each step the meshes are sound, at the end the model is read as it was saved and everything can be undone. `SKETCH_RANDOM="first,count,steps"` tries other
  seeds; more than 2000 of them have been tried. What takes longer than two seconds is told then: that happens after Add Detail was used several times over.
- By eye: Scenes with its row of icons, going to a scene with a double-click, the ways of listing, hiding the details and the menu; a scene without a picture gets one when it is shown; the Outliner with its icons. Updating several scenes at once asks what they shall take over. Not tried: Sort by Name in the Outliner.
- By eye: Layers: adding, choosing and deleting an empty one, the menu, Sort by Name, Purge and taking that back.
- By eye: Shadows: the time from sunrise to sunset, the date, the night, a low sun (no hidden edges shine through), the brightness of faces and of shadows as measured. Choosing a time zone, also with the arrow keys in the open list, Light and Dark, a low sun in parallel projection.
- By eye: Entity Info with the material of faces, edges, components and of several things, chosen from a list; a box that is neither on nor off, painting a component, a tree that casts no shadow.
- By eye and by tests: pushing a face stops at the first face in its way, a sloped one, too; a face beside which another goes back below it cannot be pushed in.
- By eye and by tests: dragging from the center of Rotate gives its axis; at a corner it takes the edges that meet there. The same for the Protractor is not tried in the window.
- By eye and by tests: a guide point keeps a dashed line to where it was measured from. By eye: a right-click beside everything selects nothing.
- By eye: a dimension shows itself while its place is looked for, the edge under the mouse is marked; a click beside a text that is written only ends it.
- By eye: export of the animation as a film, read with `ffprobe` (99 pictures of 640 x 352, 25 a second); giving it up leaves nothing behind.
- By eye and by tests: the horizon stays level on the way from one level view to another.
- By eye and by tests: Eraser with Ctrl+Shift finds soft edges and shows them again.
- By eye: the menu of a scene tab, Delete Scene and Settings of the animation; the window Scenes follows the scene that is shown.
- By tests and by eye: from a point that the mouse has visited, or an end of the edge it crossed last, dotted lines lead along the axes, also over a face and in the air once a line has begun; along an axis one stops level with such a point. By tests only: where the lines from two points meet. Circles, polygons and rectangles take their size from such lines, too, but stay in their plane.
- By eye: Styles disables what says nothing at the moment.
- By eye and by tests: dragging in the Outliner puts a group or component into another one, where it stays in its place.
- By tests: Position Camera puts the eye exactly where dragging begins.
- By eye and by tests: a double-click with Orbit, Pan, Zoom or the wheel brings a place to the middle. By eye: the menu Camera follows every movement.
- By tests: Section Plane and Axes give the tool before back; what was pasted or put down is selected and in the hand of Move.
- By eye and by tests: Move keeps the faces around flat where it can; Alt or an arrow key lets them fold.
- By eye and by tests: the grips of Scale follow what is typed, and a second factor is meant for the first size; Offset marks its face and shows from where it measures.
- By eye and by tests: Soften Edges shows at once what it does, as one step for Undo, also inside of groups; Undo leaves selected what is still there.
- By tests: Scale Definition. By eye: Save As and Reload in the menu of a component.
- By eye and by tests: Layers: several at once with Ctrl or Shift, shown, hidden and deleted together; a new one is given its name at once.
- By eye and by tests: Scenes: several at once with Ctrl or Shift, changed, updated and deleted together; what they take over is asked for.
- By eye: the Outliner: several entries at once with Ctrl or Shift, its menu, Rename.
- By tests and by eye: texts and dimensions can each have their own font, size, color and ends; by tests only: dimensions too short or too flat to be read are hidden.
- By eye: Preferences > Files, folders where the choosing of files begins (tried with Models only).
- By tests and by eye: radius and diameter dimensions go with a circle or an arc that gets another shape; freehand, polygons, arcs and their ends moved in the window.
- By tests and by eye: COLLADA is written and read. SketchUp 8 takes a file of this program without complaint and shows the same model with the same textures, and its own export comes in as one group with
  its component; the files are valid by the schema of COLLADA 1.4.1. Not tried: files of other programs than SketchUp and Assimp, large models.
- By tests and by eye: 3DS is read. A house written by Assimp looks the same here and in SketchUp 8, where its colors are missing. By eye: the scene of Blender written by Assimp, with "Y is up". Not tried: files of 3ds Max itself.
- By tests and by eye: Generate Report, a table of components, groups and materials with sizes, areas and volumes. Its columns are fixed.
- By tests and by eye: DXF. The example house comes back whole, and Assimp reads the same size out of it. Not tried: files of CAD programs, AutoCAD itself.
- By tests and by eye: ground from heights. A hill written for the test has the same shape here and in SketchUp 8; 1201 x 1201 heights take a few seconds. Not tried: files of a surveying office.
- By tests and by eye: while a menu is open, also one of a window, the status line tells what the entry under the mouse does.
- By eye: renaming a scene from its menu, deleting two at once, a dimension that changes from radius to diameter.
- By tests and by eye: File > Import takes pictures, as a picture that lies on a face or the ground and goes with it, or as the texture of a face; by eye alone: as a photograph, the menu of a picture, exporting and reloading it, Ctrl while placing; not tried in the window: the arrow keys while placing.
- By eye: the grips of Scale, of which those behind the model are hidden.
- By eye: Move takes a corner of a box by itself, an edge, and a circle at its quarter. Only by tests: the end and the middle of an arc. Not tried: the corners of a polygon.
- Speed is measured with `tools/measure_speed.cpp` (target `measure_speed`). With 19600 loose boxes in one mesh a line takes 0.16 s, each movement of Push/Pull 0.06 s; drawing the view is not measured.
- By eye: the menu of a section plane and Create Group from Slice.
- By eye: fog hides the sky and what is far of the axes.
- By eye: Model Info's pages; with a component open, others of its kind are paler than it and the rest paler still; the axes of components.
- By eye: the ground from above and from below, with and without "Ground also from below"; an axis that goes past the eye is hidden only by what is before it.
- By eye: a file with a face that is not flat opens without that face, and the program says so.
- By eye: a rectangle drawn by hand has rounded sides, the page Units. Rounding of the other tools: Push/Pull and Line by tests; circles, arcs, offset, moving and measuring not tried one by one.
- By eye: two scenes, one of which hides a face; the windows beside the model open again where they were, and not exactly over one another.
- By eye: Make Component for an outline on a face: what it suggests, the axes it shows, choosing other ones. The component without replacing the selection only by tests.
- By eye: the Instructor following the tool in hand. Its texts were compared with the code, not each tried by hand.
- By eye: the pages of Preferences, a copy made by itself and offered after the program was ended by force, crosshairs, large buttons. Only by tests: backups, drawing lines by dragging or clicking only, Push/Pull of the selected face. By eye, too: exporting shortcuts and importing them again, putting the workspace back. Not tried: another program for pictures.
- By eye: Follow Me ending on an edge and around a corner, with what it shows before; guides from Tape Measure and Protractor as far as the horizon, their dashes from near and from below; a section plane.
- By eye: texts on both sides of what they point at, the line of a dimension moved by itself, the menus for arrow, leader and place of a text.
- Side by side with SketchUp 8, Match Photo: the places where the lines meet can be dragged, the axes turned by 90°, the match given up; a click beside the photo ends it. By tests alone: dragging the horizon. The Match Photo window of SketchUp could not be opened under Wine, so its content was not compared.
- By eye: a photo of a box matched with the mouse, the box drawn over it, and the photo projected onto its faces.
- By eye: a font for dimensions; a picture that another program (a stand-in) changes comes back into the material.
- By eye: a texture laid in perspective and projected onto other faces, what Rotate, Offset, Push/Pull and Arc show, the grips of Scale, pictures of scenes, shadows of the figure and of a single line, the Shadows window, the menu of the Outliner, the File page of Model Info.
- By eye: dividing a circle, what Move shows under the mouse, the lines of a selected component, the shadow of the figure from two sides.
- Only by tests: Create Group from Slice, dividing edges, Reset Scale, Reset Skew, another radius or number of segments for a curve,
  dimensions of arcs,
  hiding guides and section planes.
- By eye: a scene of Blender 4.3 (a textured box, a smooth cylinder, two heads, one of them mirrored) as OBJ, and written on as COLLADA by Assimp, looks right.
- By eye: ground from contours with a bay in them.
- Side by side with SketchUp 8: while one works with Soften Edges, what is selected is not marked, so that its look can be judged; the slider is as wide as the panel.
- Side by side with SketchUp 8: after Intersect Faces nothing is selected; the last entry of the Edit menu and Entity Info name what is selected in the same words, with how many copies there are; the key Delete stands beside its entry.
- Side by side with SketchUp 8: Enter begins a new line in a text, and ends it in an empty one; the line of a text is seen while one writes and goes to the first line; a text to the left of what it is about is aligned to the right.
- Side by side with SketchUp 8: faces that one can see through (X-ray, glass) are drawn one by one, the farthest first, up to 5000 of them; edges, axes and what is selected are paler behind them.
- Side by side with SketchUp 8: the sky changes evenly from the horizon to the top of the picture; Look Around turns by 0.002 for a pixel. How fast one walks there could not be told: it depends on
  how many pictures a second there are.
- Side by side with SketchUp 8: what is locked is neither hidden nor made a part of a group or a component.
- Side by side with SketchUp 8: Entity Info gives a free edge another length and an arc another radius between its ends; arcs and circles are as long as what they stand for.
- Side by side with SketchUp 8: an open group has a frame that is as far around it on the screen however large it is, and what lies outside fades into the background.
- Side by side with SketchUp 8: dimensions go where the mouse goes from the second point, onto the ground or upright. Unlike there never behind a face, nor in a plane that is
  seen from the side.
- Side by side with SketchUp 8: guides by the Tape Measure and the Protractor, texts, a section plane on a side and the look of its cut.
- Side by side with SketchUp 8: a box, a border made by Offset and pushed in, both repeated on the next side by a double-click. Follow Me along an edge, Scale by a
  grip and by a typed factor, arcs with typed bulge and segments. A step of the wheel, the protractor and the grips of Scale, the nearer ones larger, are as in the original.
- Side by side with SketchUp 8: a cylinder in each face style and with its shadow; without Profiles it has no outline at its sides. Soft edges that are selected are dashed.
- Only by tests: replacing components, `.cskm` and `.csks`, unique textures, Outer Shell, Trim, Split, Intersect (of solids), the axes of a group.
- By eye: Smoove along selected edges, Drape, Add Detail and Flip Edge.
- By eye: Hide Rest Of Model, Hide Similar Components. Undo with Alt+Backspace, Cut with Shift+Delete, hiding a text and a dimension, Expand All in the Outliner. The look of a single dimension, the protractor by dragging, ground that receives no shadows, the `.backup.csk`, a corner of a polygon with Move.
- Not tested at all: Windows and macOS, other renderers of CNA than OpenGL ES 3, graphics tablets, very large models, speed.

## Missing compared with SketchUp 8

- DWG and the other formats of SketchUp Pro but for DXF

Left out on purpose: `.skp`, Google Earth, 3D Warehouse, Building Maker, places on a map and Photo Textures, LayOut, Ruby, dynamic components,
the pages Credits, Rendering, Compatibility and OpenGL.

Known limits of what is new:

- Solid tools need groups without groups inside. Where the result would touch itself along an edge only, they say so and change nothing.
- An opening is cut where the component lies in the plane of the face; a far side of the wall is opened, too, if the component reaches it.
- A texture in perspective is right in the view and in pictures of it. OBJ and glTF only know places at the corners, so there it is bent along the triangles.
- Exports have no texts, dimensions, shadows or section cuts, but for the picture, which shows what the view shows.
- Printing puts one page on paper, as a picture of 200 dots per inch; there is no printing over several sheets. It needs CUPS, so not on Windows,
  where a PDF can be exported and printed by another program.
- Match Photo: a photo has to show two directions that run away from the viewer; if only one does, a usual lens is assumed. It must not be
  cropped from one side, as its middle is taken for that of the lens. A photo that lies on its side has to be turned beforehand. "Project
  Textures" paints the whole of each face, also what something else hides in the photo.
- Two-point perspective ends when the view is turned.
- 3D text uses the fonts that are installed. Fonts are not kept in the file: the letters are faces like others.
- Import reads faces, lines, materials, textures, groups and smooth edges of OBJ. Curved surfaces (`curv`, `surf`) are left out.
- DXF is read and written as text. Left out when reading: texts, dimensions, hatches, bodies of ACIS, binary files; lines lose their own colors. Written are faces and lines with the nearest of 255 colors, no textures, texts or dimensions.
- Ground is read from digital elevation models of the USGS in their old form (`.dem`) and from Esri ASCII grids (`.asc`), not from SDTS (`.ddf`) or GeoTIFF.
- Of 3DS files the meshes and materials are read; no cameras, lights, movement or hierarchy. A texture is repeated, moved and turned as the material says, which SketchUp 8 does not do; where one lies that is both moved and turned was not confirmed by another program.
- COLLADA says nothing of layers, guides, texts and scenes, so they are not written. Read are polygons, lines, places, materials and textures; no cameras, lights, animation, skins or splines.
- Ground is worked on along the blue axis. Smoove, Add Detail and Flip Edge work in the group that is open, Stamp and Drape also from outside.
- A stamp has to lie wholly over the ground. Holes in what is stamped are filled.

Not planned, because it needs services or programs of others or makes no sense here: `.skp` files, 3D Warehouse, Preview in Google Earth,
Geo-location, Building Maker, Photo Textures, LayOut, Ruby scripts, dynamic components.

## Before a release

- `CnaView` comes from the branch `cna-view` of cna-ui, which is merged into `claude/cnaui-2d-parity` but not into `develop`. Built from `../cna-ui`, whatever is checked out there.
- There is no installer or package; what has to go with a binary is in `THIRD_PARTY_NOTICES.md`.
