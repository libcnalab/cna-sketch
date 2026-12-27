# Architecture

    app      windows, menus, panels, icons                  CNAUI
    render   the model as a picture                         CNA
    tools    tools, inference, camera moves, editor         -
    core     geometry, model, history, files, commands      zlib, nlohmann_json, stb, FreeType

A module uses only those below it. `core` and `tools` are plain C++ and hold all of the behaviour.

## core

- **`Mesh`** holds vertices, edges and faces of one group and the rules that make them stick: an edge splits what it crosses, a closed flat
  loop gets a face, a line across a face divides it, faces without the edge between them become one. A face is a plane, an outer loop and
  holes. Everything is in millimetres as `double`; points nearer than `TOLERANCE` are one. `problems()` tells what is unsound.
- **`Model`** is a list of *definitions* (the model itself, groups, components), each with a mesh, instances of other definitions, guides,
  texts, dimensions and section planes, and what belongs to all: materials, layers, scenes, style, shadows, fog, units.
- **`Document`** adds the history, the open group and the selection. A step of the history is a copy of the `Model`. That is cheap because
  definitions and textures are shared pointers to constant objects: only the definition that is changed is copied. `restart()` undoes the
  running operation and goes on with it, which is how a preview follows the mouse without its own code.
- **`Commands`** are the menus' operations; those that begin with what is selected (Select, Divide, Explode Curve, another shape for a
  curve, a group from a slice) are in `Selecting.cpp`.
- **`File`** and **`Zip`** read and write `.csk`. **`Library`** has the materials, components and
  styles that come with the program; **`Textures`** computes the pictures from formulas and **`Props`** builds the components from dimensions, each
  when it is first needed. **`Looks`** are the operations of the windows for materials, components and styles, **`Collections`** the directories of
  the user. **`Preview`** draws thumbnails of components and styles with the processor, so that a list of them needs no graphics device. **`Sun`** computes where the sun stands.
- **`Openings`** finds the face on which a component lies and cuts its outline out of it. The mesh is not changed: `Shapes`, previews, areas and
  exports ask for the faces with their openings, so that a window that is moved leaves no hole behind.
- **`Solids`** joins solid bodies: both get edges where they meet, then every face is wholly inside the other body, outside or on it, and is kept
  or not. `Intersect Faces` uses the same lines. **`Export`** writes COLLADA, OBJ, glTF and DXF, **`Film`** the scenes as an AVI of JPEGs, **`Smooth`** has the normals of soft edges for it and for the renderer.
  **`Pdf`** lays a picture out on a page, to a scale if wanted, and writes it as a PDF file.
- **`DxfImport`** reads DXF: blocks become definitions; what has faces goes through the `ImportBuilder`, what has only lines is drawn as if by hand.
- **`GroundImport`** reads heights and puts points where the triangles are farthest from them.
- **`ObjImport`** reads OBJ, **`ThreeDsImport`** 3DS, **`ColladaImport`** COLLADA by way of **`Xml`**. All are an **`ImportBuilder`**: it joins equal points, then the pieces of flat surfaces group by group, so that large files stay quick. **`Lettering`** gets
  outlines of letters from FreeType and makes faces of them.
- **`Terrain`** triangulates between points and given lines (Delaunay), and works on meshes seen from above. `Drape` cuts the ground with upright
  curtains, `Stamp` cuts a piece out and puts the flat place and a ring of triangles into the hole; it works on a copy, so that nothing is half done.

## tools

`Editor` is the document with a camera and the tool in hand. The window passes it mouse, keys and typed text; it answers with an `Overlay` to be
drawn (lines, dots, a tip), a sentence for the status line and the text of the measurement box. `Inference` (`Snap.hpp`) finds the point that
is meant: ends, midpoints, centres, intersections, edges, faces, axes, directions from a point, parallels. Time is passed in from outside
(`advance()`), so that walking and flying can be tested, too.

## render

`SceneRenderer` draws a `Picture` (document, camera, overlay) into whatever target is bound. For each definition it keeps a vertex buffer of
triangles and one of edges; instances are drawn with their transformation. Positions reach the device relative to the eye, because `float`
is too coarse for a large model. Edges are quads of a width in pixels, made in the vertex shader, which also decides whether an edge is an
outline (both faces on one side of it) and lets it run over its ends. Shadows use a depth map of 4096 x 4096 from the sun, written into a
colour target, as CNA cannot sample a depth buffer. Sections discard fragments; the thick line where they cut is computed by the processor.
The shaders are GLSL, so the program needs one of CNA's OpenGL renderers.

## app

`Shortcuts` goes through the menus, so every entry can get another key; only what differs from the usual keys is kept in the settings. Templates are
`.csk` files in the folder of the settings.

Pictures may be larger than a target of CNA (4096 pixels): `SceneRenderer::snapshot` draws them in parts, each with its piece of the projection,
and `Viewport` paints the texts over them in pieces, too. `Printing` hands a PDF to `lp`, without a shell in between.

`Viewport` puts a `CnaView` (a node in which the application draws with CNA) under a `Canvas` for what is flat: numbers, texts, tips. `MainWindow`
has menus, scene tabs, the measurement box and keys; its tool bars are in `Bars.cpp`, commands that ask for something in `Actions.cpp`. What the user
chooses for the program and not for a model is in `settings` (`Configuration`), a file of lines `name=value`. `Panel` is a small window that describes in `state()` what it depends on
and is built anew when that has become different; a change made by one of its own controls does not rebuild it, so that a slider can be dragged. `live()` makes
one step of the history out of a whole drag. `Browser` is the panel with collections, thumbnails, a second pane and pages; Materials, Components and
Styles are made on it. A material of the library is no part of the model until something is painted with it (`Editor::newPaint`).
