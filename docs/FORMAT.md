# The file format `.csk`, version 4

A ZIP archive, so that any tool can look inside:

| Entry | Content |
|---|---|
| `manifest.json` | `format` (`"csk"`), `version` (3, or 4 where it is needed), `generator`, `lengthUnit` (`"mm"`) |
| `model.json` | the model |
| `textures/<name>` | pictures of materials and watermarks, PNG or JPEG among others, as they were imported |
| `scenes/<number>.png` | small pictures of the scenes; may be missing |
| `thumbnail.png` | a small picture of the model; may be missing |

A reader refuses a `version` larger than its own and ignores members it does not know. Members with their usual value are left out.
The JSON is UTF-8. Lengths are millimetres, whatever units the user sees; z points up. Points and vectors are `[x, y, z]`, colours are
`"#rrggbbaa"`. Definitions, materials, layers, vertices and curves are referred to by their index in their list, from 0.

## `model.json`

| Member | |
|---|---|
| `title`, `description` | |
| `units` | what the user sees: `length` (`"mm"`, `"cm"`, `"m"`, `"in"`, `"ft"`, `"ft-in"`), `decimals` (for feet and inches: the fraction as a power of 1/2), `angleDecimals`, `lengthStep` (what is drawn by hand has multiples of it as lengths; usually 0: any), `angleStep` (degrees that catch when turning by hand, usually 15), `showsUnit` (usually true) |
| `notation` | how texts and dimensions look: `dimensionEnd` and `textEnd` (`"none"`, `"slash"`, `"dot"`, `"arrow"`, `"openArrow"`), `place` of the numbers (`"level"` as the screen, or along the line `"above"`, `"within"` or `"beyond"` it), `dimensionSize`, `textSize`, `screenSize` in pixels, `dimensionColor`, `textColor`, `screenColor`, `dimensionFont`, `textFont`, `screenFont` (names of families; without one, that of the program); dimensions whose line looks shorter than `shortest` pixels or is seen at less than `flattest` degrees are not shown |
| `camera` | `eye`, `target`, `up`, `perspective`, and `fieldOfView` in degrees or, without perspective, the `height` that is seen. With two-point perspective `shift`: how far the middle of the picture is above the horizon, in heights of the picture; programs that do not know it show the same place with a level view |
| `style`, `shadows`, `fog` | see below |
| `styles`, `activeStyle` | the styles of the model: `name`, `description`, `style`; and the index of the one that `style` began as |
| `axes` | where red, green and blue are, 12 numbers as `at` of an instance has them, turned and moved only; missing where they are those of the coordinates |
| `layers` | `name`, `color`, `visible` (usually true); the first one always exists |
| `activeLayer` | usually 0 |
| `materials` | `name`, `color`; with a picture `texture` (a name in `textures/`), `width` and `height` of one tile; the alpha of `color` holds for the picture, too. A picture that is shown in another color has `textureColor`, its own mean color: `color` differs from it by what every pixel is shifted in hue, lightness and saturation. With `colorize` all pixels get the hue of `color` |
| `definitions` | the first is the model itself, the others are groups and components |
| `scenes`, `animation` | see below |

### Definitions

`kind` is `"model"`, `"group"` or `"component"`; `name`, `description`; `facesCamera`: turned to the viewer about the vertical axis, `shadowsFaceSun`: but
turned to the sun for its shadow, usually `true`; `glue`: the faces to which it sticks with
its x-y plane (`"any"`, `"horizontal"`, `"vertical"`, `"sloped"`; usually none), `cutsOpening`: its outline in that plane is an opening in the face. The
mesh with the face stays whole; whoever shows it computes the opening. `picture` (usually `false`): it is one face with a texture, which is seen
before other faces in its plane. A definition must not contain itself, at any depth. Its content:

- `mesh`
  - `vertices`: points
  - `edges`: `[a, b]` or `[a, b, {...}]` with `soft`, `smooth`, `hidden`, `curve`, `material`, `layer`
  - `faces`: `loops` (lists of vertices; the first is the outer one, counter-clockwise seen from the front, the others are holes), `front` and
    `back` (materials), `layer`, `hidden`, `castsShadows` and `receivesShadows` (usually `true`), `frontPlacement` and `backPlacement`,
    `frontProjected` and `backProjected` (whoever takes the texture from here paints others as if it was projected from here). Between neighbouring vertices of a loop there is an edge in `edges`.
  - `curves`: edges that are one thing to the user: `kind` (`"freehand"`, `"arc"`, `"circle"`, `"polygon"`), and but for the first `center`, `normal`,
    `radius`, `segments`
- `instances`: `definition`, `at`, `name`, `material` (for faces without one), `layer`, `hidden`, `locked`, `castsShadows`, `receivesShadows`, `glued` (it sticks to the face it lies on). `at` has 12 numbers: the images of the
  x, y and z axes and of the origin.
- `guides`: `point`, for a line `direction`, and for a point `from` if a dashed line is to come from where it was measured; guides, texts, dimensions and sections can be `hidden`, too
- `texts`: `text` with `anchor` and `offset`, or with `place` on the screen, from 0 to 1; `layer`; `end` of the line if it is not that of `notation`;
  `leader`: `"view"` if the text stays `beside` the anchor as it is seen, by so many pixels right and down, or `"none"` if there is no line
- `dimensions`: `from`, `to`, `offset` of the line from the measured points, `text` instead of the length (`<>` in it stands for the length), `layer`, and `kind`
  (`"radius"`, `"diameter"`) for one of a circle or an arc: `to` is on the circle, `from` its center or the point opposite, `offset` leads from `to` to the text;
  `textAt` (`"start"`, `"end"`) if the text of a straight one is beyond an end of the line; `end` and `place` if they are not those of `notation`
- texts and dimensions can have a `font`, `size` and `color` of their own instead of those of `notation`
- `sections`: `normal` (what is on its side is cut away), `center`, `size`, `name`, `active`, `layer`

A placement is six numbers `[a, b, c, d, e, f]` that take a point (u, v) of the face's plane, in millimetres from the origin, to
(a·u + b·v + c, d·u + e·v + f), of which the size of the tile gives the place in the picture. Without one u and v are used as they are.
A texture in perspective has nine, `[..., g, h, i]`: both are divided by g·u + h·v + i, which is more than 0 on all of the face.
The directions of u and v follow from the normal n: u is z × n made one long, or where n is vertical x (n up) or -x (n down); v is n × u.

### Style, shadows, fog

`style`: `faces` (`"wireframe"`, `"hiddenLine"`, `"shaded"`, `"textured"`, `"monochrome"`), `edgeColors` (`"same"`, `"byMaterial"`, `"byAxis"`), the flags `xray`, `edges`, `backEdges`, `profiles`,
`depthCue`, `extension`, `endpoints`, `jitter`, `sky`, `ground`, `axes`, `guides`, `hiddenGeometry`, `sectionPlanes`, `sectionCuts`, `colorByLayer`,
`transparency`, `showWatermarks`, `groundFromBelow` (always there with `ground`: files without it are from when the ground was only painted behind the model, and
are read as if that were their background), the pixels `profileWidth`, `extensionLength`, `depthCueWidth`, `endpointLength`, `sectionCutWidth`, and `colors` (`edge`, `front`,
`back`, `background`, `sky`, `ground`, `selected`, `locked`, `guides`, `inactiveSection`, `activeSection`, `sectionCut`; without the last one a cut has the color of
the edges).

`watermarks` of a style, the farthest first: `name`, `texture` (a name in `textures/`), `inFront` of the model, `opacity` (0 to 100), `fit` (`"stretch"`, `"whole"`,
`"tile"`, `"place"`), for the last two `scale` (part of the height of the view), and for the last one `place`: `[x, y]`, from `[0, 0]` left and top to `[1, 1]`.

`shadows`: `shown`, `onFaces`, `onGround`, `fromEdges` (from lines without faces, too), `useSunForShading`, `month`, `day`, `minute` (after midnight), `latitude`, `longitude`, `zone` (hours to the east of
UTC), `north` (degrees from the y axis, clockwise), `light`, `dark` (0 to 100).

`fog`: `shown`, `from` and `to` (parts of the depth of the model), `useBackground`, `color`.

### Scenes

`name`, `description`, `inAnimation` (usually true), `picture` (a file in `scenes/`), `photo` (see below), and what the scene keeps: `camera`, `style`, `shadows` with `fog`, `hiddenLayers`, `activeSection` (an
index into the sections of the model itself, or null), `axes`, and with `keepsHidden` what is hidden: that has the numbers of these scenes
in its `hiddenIn`, whether it is `hidden` now or not (at most 64 scenes can do so). What is missing stays as it is when the scene is shown. `animation` has
`sceneSeconds` for the way to a scene and `sceneDelay` for staying there.

The `photo` of a scene is a photograph that its camera is matched to. Places on it are pairs of numbers: from its middle to the right and up, in
heights of the photograph. `texture` (a file in `textures/`), `aspect` (width by height), `red` and `green` (two lines each, given by their ends,
that run along these axes), `origin` (where the origin of the axes is), `distance` (of the origin from the eye), `grid`, `spacing` (of the grid),
`cover` (how much of the photograph is seen over the faces, 0 to 100), `turned` (the green axis runs towards the viewer; usually false). `camera` is what follows from it. A camera that shows a photograph has a
`photo`, too: `aspect`, `enlarged` (1: all of it is seen) and `middle` (which place of it is in the middle of the view); its `fieldOfView` is
from the lower to the upper edge of the photograph. Programs that do not know photographs show the model from the same place.

## `.cskm` and `.csks`

One material or one style by itself, as it lies in a collection of the user. They are built like `.csk`: a `manifest.json` whose `format` is `"cskm"`
or `"csks"`, then `material.json` (a member of `materials`) or `style.json` (a member of `styles`), and the pictures in `textures/`. A component by
itself is an ordinary `.csk`.

## Versions

- 4: textures in perspective. Files without them are still written as version 3.
- 3: components that stick to faces and open them, the axes of the model. An older program would show walls without their openings.
- 2: watermarks, styles of the model, more colors and lengths of a style, pictures in other colors, `.cskm`, `.csks`. Files of version 1 are read; their
  style becomes the only one of the model.
- 1: the first.
