// SPDX-License-Identifier: MIT
#pragma once

#include "app/Ui.hpp"
#include "tools/Tool.hpp"

namespace sketch::app
{
    enum class Icon { New, Open, Save, Undo, Redo, Cut, Copy, Paste, Delete, ZoomExtents, Previous, Next, Top, Front, Right, Back, Left, Iso, Component, Group, List, Wireframe, HiddenLine, Shaded, Textured, Monochrome, XRay, Shadows, Backward, Forward, Home, Details, SecondPane, Create, Default, Eyedropper, Screen, Link, Update, EdgePart, FacePart, BackgroundPart, WatermarkPart, ModelingPart, Add, Remove, Edit, Up, Down, TurnTexture, Text3D, BackEdges, SectionPlanes, SectionCuts, Contours };
    /// A picture of 24 by 24, drawn for this program, times @p size / 24.
    [[nodiscard]] std::shared_ptr<Node> iconFor(ToolKind tool, double size = 24);
    [[nodiscard]] std::shared_ptr<Node> iconFor(Icon icon, double size = 24);
    /// What the mouse looks like with a tool in hand.
    [[nodiscard]] scene::Cursor cursorFor(sketch::Cursor cursor);
    /// The icon of the program itself.
    [[nodiscard]] std::shared_ptr<image::Image> programIcon(double size);
}
