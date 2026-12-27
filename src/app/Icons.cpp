// SPDX-License-Identifier: MIT
#include "app/Icons.hpp"

#include <map>
#include <variant>

#include "CNAUI/scene/Group.hpp"
#include "CNAUI/scene/ImageCursor.hpp"
#include "CNAUI/scene/SnapshotParameters.hpp"
#include "CNAUI/scene/image/WritableImage.hpp"
#include "CNAUI/scene/shape/SVGPath.hpp"
#include "CNAUI/scene/shape/StrokeLineCap.hpp"
#include "CNAUI/scene/shape/StrokeLineJoin.hpp"
#include "CNAUI/scene/transform/Scale.hpp"

namespace sketch::app
{
    namespace
    {
        constexpr const char *INK = "#2b3440", *RED = "#d23c32", *BLUE = "#2f6fd0", *GREEN = "#2f9a48", *PAPER = "#ffffff", *SIDE = "#c3cfdb", *TOP = "#e6ecf2", *WOOD = "#e8b04c", *PINK = "#f0a0a8",
                              *GLASS = "#bcd8f2";
        struct Stroke
        {
            const char* path;
            const char* fill = nullptr;
            const char* line = nullptr;
            double width = 1.5;
        };
        using Drawing = std::vector<Stroke>;

        const Drawing& drawingOf(ToolKind tool)
        {
            static const std::map<ToolKind, Drawing> all{
                {ToolKind::Select, {{"M6 3 L6 19 L10 15 L12.8 21 L15.4 19.8 L12.7 14 L18 13.6 Z", INK, PAPER, 1}}},
                {ToolKind::Eraser, {{"M9 19 L3.5 13.5 L13 4 L20 11 L12 19 Z", PINK, INK, 1.3}, {"M8 9 L15 16", nullptr, INK, 1.3}, {"M7 20.5 L21 20.5", nullptr, INK, 1.3}}},
                {ToolKind::Line, {{"M4 20 L6 14 L17 3 L21 7 L10 18 Z", WOOD, INK, 1.3}, {"M4 20 L6 14 L10 18 Z", PAPER, INK, 1}, {"M14.5 5.5 L18.5 9.5", nullptr, INK, 1.2}}},
                {ToolKind::Rectangle, {{"M3.5 7.5 L20.5 5.5 L20.5 17.5 L3.5 19.5 Z", GLASS, INK, 1.4}, {"M2 6 h3 v3 h-3 Z", RED}, {"M19 16 h3 v3 h-3 Z", RED}}},
                {ToolKind::Circle, {{"M12 4 a8 8 0 1 0 0.01 0 Z", GLASS, INK, 1.4}, {"M12 12 L19 9", nullptr, RED, 1.4}, {"M10.5 10.5 h3 v3 h-3 Z", RED}}},
                {ToolKind::Polygon, {{"M12 3.5 L19.6 8 L19.6 16.5 L12 20.8 L4.4 16.5 L4.4 8 Z", GLASS, INK, 1.4}, {"M10.5 10.5 h3 v3 h-3 Z", RED}}},
                {ToolKind::Arc, {{"M4 18 A9.5 9.5 0 0 1 20 18", nullptr, INK, 1.8}, {"M4 18 L20 18", nullptr, SIDE, 1.2}, {"M2.5 16.5 h3 v3 h-3 Z", RED}, {"M18.5 16.5 h3 v3 h-3 Z", RED}}},
                {ToolKind::Freehand, {{"M3 16 C6 6 9 6 10 12 S14 20 16 13 S19 6 21 8", nullptr, INK, 1.8}}},
                {ToolKind::PushPull, {{"M3 14 L12 18 L21 14 L21 18 L12 22 L3 18 Z", SIDE, INK, 1.1}, {"M3 14 L12 10 L21 14 L12 18 Z", TOP, INK, 1.1}, {"M12 14 L12 3 M8.8 6.2 L12 2.6 L15.2 6.2", nullptr, RED, 2}}},
                {ToolKind::Move, {{"M12 2 L15 6 L13 6 L13 11 L18 11 L18 9 L22 12 L18 15 L18 13 L13 13 L13 18 L15 18 L12 22 L9 18 L11 18 L11 13 L6 13 L6 15 L2 12 L6 9 L6 11 L11 11 L11 6 L9 6 Z", RED, INK, 0.7}}},
                {ToolKind::Rotate, {{"M19.5 9 A8 8 0 1 0 20 13.5", nullptr, RED, 2.2}, {"M21.5 4.5 L20.8 11 L15 8.6 Z", RED}, {"M10.7 10.7 h2.6 v2.6 h-2.6 Z", INK}}},
                {ToolKind::Scale, {{"M4 10 h10 v10 h-10 Z", GLASS, INK, 1.3}, {"M4 4 h16 v16", nullptr, INK, 1.1}, {"M13 11 L18.5 5.5 M14.5 5 L19 5 L19 9.5", nullptr, RED, 2}}},
                {ToolKind::Offset, {{"M4 20 A16 16 0 0 1 20 4", nullptr, INK, 1.8}, {"M11 20 A9 9 0 0 1 20 11", nullptr, RED, 1.8}, {"M8 8.5 L13 13.5 M13 10 L13 13.5 L9.5 13.5", nullptr, INK, 1.3}}},
                {ToolKind::FollowMe, {{"M4 20 C4 10 9 8 20 8", nullptr, INK, 1.6}, {"M1.5 18 L6.5 18 L6.5 22 L1.5 22 Z", RED, INK, 0.9}, {"M15.5 4 L20.5 8 L15.5 12", nullptr, INK, 1.8}}},
                {ToolKind::TapeMeasure, {{"M4 6 h10 a2 2 0 0 1 2 2 v8 h-12 a1 1 0 0 1 -1 -1 v-8 a1 1 0 0 1 1 -1 Z", WOOD, INK, 1.2}, {"M9.5 8.5 a2.7 2.7 0 1 0 0.01 0 Z", PAPER, INK, 1.1}, {"M16 13 L22 13 L22 18 M18 16 v-2.6 M20 16 v-2.6", nullptr, INK, 1.2}}},
                {ToolKind::Protractor, {{"M3 17 A9 9 0 0 1 21 17 Z", GLASS, INK, 1.3}, {"M12 17 L17 8.5", nullptr, RED, 1.6}, {"M5 14 l1.8 0.6 M7.4 10.6 l1.3 1.4 M12 8 v2", nullptr, INK, 1}}},
                {ToolKind::PaintBucket, {{"M4 11 L12 4 L19 12 L11 19 Z", SIDE, INK, 1.3}, {"M5.5 11 L18 12 L11 18.6 Z", RED}, {"M8 8 C6 2 12 1 13 6", nullptr, INK, 1.2}, {"M20.5 14 C22.5 17.5 21.8 19.5 20.5 19.5 S18.5 17.5 20.5 14 Z", RED}}},
                {ToolKind::Dimension, {{"M3 6 v12 M21 6 v12", nullptr, INK, 1.4}, {"M4 12 h16 M7 9.5 L4 12 L7 14.5 M17 9.5 L20 12 L17 14.5", nullptr, RED, 1.5}}},
                {ToolKind::Text, {{"M4 5 h12 v3 h-1.4 l-0.6 -1.3 h-2.6 v10 l1.6 0.6 v1.2 h-6 v-1.2 l1.6 -0.6 v-10 h-2.6 l-0.6 1.3 h-1.4 Z", INK}, {"M17 21 L21 14", nullptr, RED, 1.5}}},
                {ToolKind::SectionPlane, {{"M4 6 L15 3 L15 18 L4 21 Z", GLASS, INK, 1.3}, {"M15 6 L21 5.5 M18.5 3.4 L21.4 5.5 L19 8.2 M15 15 L21 14.5 M18.5 12.4 L21.4 14.5 L19 17.2", nullptr, RED, 1.5}}},
                {ToolKind::Axes, {{"M11 13 L21 17 M18 13.8 L21.4 17.2 L16.8 18", nullptr, RED, 1.7}, {"M11 13 L3 18.5 M4 14.6 L2.6 18.8 L7 18.8", nullptr, GREEN, 1.7}, {"M11 13 L11 3 M8 6 L11 2.6 L14 6", nullptr, BLUE, 1.7}}},
                {ToolKind::OuterShell, {{"M10 4 h11 v11 h-7 v5 h-11 v-11 h7 Z", BLUE, INK, 1.4}, {"M12.5 7 h5 v5 h-3", nullptr, PAPER, 1.2}}},
                {ToolKind::Union, {{"M10 4 h11 v11 h-7 v5 h-11 v-11 h7 Z", RED, INK, 1.4}}},
                {ToolKind::Intersect, {{"M3 9 h11 v11 h-11 Z", PAPER, INK, 1.1}, {"M10 4 h11 v11 h-11 Z", nullptr, INK, 1.1}, {"M10 9 h4 v6 h-4 Z", RED, INK, 1.4}}},
                {ToolKind::Subtract, {{"M3 9 h11 v11 h-11 Z", nullptr, SIDE, 1.3}, {"M10 4 h11 v11 h-7 v-6 h-4 Z", RED, INK, 1.4}}},
                {ToolKind::Trim, {{"M3 9 h11 v11 h-11 Z", GLASS, INK, 1.2}, {"M10 4 h11 v11 h-7 v-6 h-4 Z", RED, INK, 1.4}}},
                {ToolKind::Split, {{"M2 10 h6.5 v6.5 h4 v4.5 h-10.5 Z", RED, INK, 1.2}, {"M10.5 10 h3.5 v4.5 h-3.5 Z", WOOD, INK, 1.2}, {"M11 3 h11 v10.5 h-6 v-5.5 h-5 Z", GLASS, INK, 1.2}}},
                {ToolKind::FromScratch, {{"M2 14 L9 8 L22 11 L15 19 Z", GLASS, INK, 1.2}, {"M4.3 12 L17.3 16.4 M6.7 10 L19.6 13.7 M6.3 15.6 L13.3 9 M10.7 17.3 L17.7 10", nullptr, INK, 0.9}, {"M0.8 12.6 h2.8 v2.8 h-2.8 Z", RED}}},
                {ToolKind::Smoove, {{"M2 20 C7 20 8 11 12 11 S17 20 22 20 Z", GREEN, INK, 1.2}, {"M12 9.5 V3 M9 5.6 L12 2.4 L15 5.6", nullptr, RED, 1.9}}},
                {ToolKind::Stamp, {{"M2 21 C5 21 6 18 7.5 18 H16.5 C18 18 19 21 22 21", GREEN, INK, 1.3}, {"M7.5 8 L12 4.5 L16.5 8 V13 H7.5 Z", TOP, INK, 1.2}, {"M12 13.5 V17 M10.2 15.4 L12 17.3 L13.8 15.4", nullptr, RED, 1.5}}},
                {ToolKind::Drape, {{"M2 20 C7 21 9 13 13 14 S19 20 22 18 V22 H2 Z", GREEN, INK, 1.1}, {"M6 3 H18 V7.5 H6 Z", nullptr, BLUE, 1.5}, {"M6 8.5 V16.5 M18 8.5 V16", nullptr, RED, 1.2}, {"M6 18.6 C8.4 17 9.6 13.4 13 14 C15 14.4 16.4 16.6 18 17.8", nullptr, BLUE, 1.9}}},
                {ToolKind::AddDetail, {{"M3 19 L12 3.5 L21 19 Z", GLASS, INK, 1.3}, {"M3 19 L12 13.5 L21 19 M12 13.5 V3.5", nullptr, INK, 1}, {"M12 11.2 a2.3 2.3 0 1 0 0.01 0 Z", RED}}},
                {ToolKind::FlipEdge, {{"M4 12 L12 3.5 L20 12 L12 20.5 Z", GLASS, INK, 1.3}, {"M12 4 V20", nullptr, SIDE, 1.6}, {"M4.5 12 H19.5", nullptr, RED, 2}}},
                {ToolKind::Orbit, {{"M12 3 C6 3 6 21 12 21 C18 21 18 3 12 3 Z", nullptr, GREEN, 1.7}, {"M3 12 C3 7 21 7 21 12 C21 17 3 17 3 12", nullptr, RED, 1.7}, {"M8 18.8 L12.2 20.8 L8.6 23 Z", GREEN}, {"M5.6 15.5 L3 11 L1.4 15 Z", RED}}},
                {ToolKind::Pan, {{"M7 13 L7 6.5 a1.3 1.3 0 0 1 2.6 0 L9.6 4.3 a1.3 1.3 0 0 1 2.6 0 L12.2 3.8 a1.3 1.3 0 0 1 2.6 0.2 L14.8 5.6 a1.3 1.3 0 0 1 2.6 0 L17.4 15 C17.4 19 15.5 21 12.5 21 C9 21 7.6 19 5.8 16 L3.6 12.6 C3 11.2 4.8 10.4 5.8 11.6 Z", PAPER, INK, 1.3}, {"M9.6 6.5 v5 M12.2 5.5 v6 M14.8 6 v5.6", nullptr, INK, 1}}},
                {ToolKind::Zoom, {{"M10 3.5 a6.5 6.5 0 1 0 0.01 0 Z", GLASS, INK, 1.6}, {"M14.8 14.8 L21 21", nullptr, INK, 2.6}, {"M10 7 v6 M7 10 h6", nullptr, RED, 1.5}}},
                {ToolKind::ZoomWindow, {{"M3 3.5 h13 v10 h-13 Z", nullptr, BLUE, 1.2}, {"M12 7 a4.8 4.8 0 1 0 0.01 0 Z", GLASS, INK, 1.5}, {"M15.6 15.4 L21 21", nullptr, INK, 2.4}}},
                {ToolKind::Walk, {{"M4 14 C3 9 5 6 7 6 S10 9 9 14 Z M4.3 15.4 h4.6 C9 18 8 19.4 6.6 19.4 S4.4 18 4.3 15.4 Z", INK}, {"M14 10 C13 5 15 2.5 17 2.5 S20 5 19 10 Z M14.3 11.4 h4.6 C19 14 18 15.4 16.6 15.4 S14.4 14 14.3 11.4 Z", INK}}},
                {ToolKind::LookAround, {{"M2.5 12 C6 5.5 18 5.5 21.5 12 C18 18.5 6 18.5 2.5 12 Z", PAPER, INK, 1.5}, {"M12 8.3 a3.7 3.7 0 1 0 0.01 0 Z", BLUE, INK, 1}}},
                {ToolKind::PositionCamera, {{"M12 2.5 a3 3 0 1 0 0.01 0 Z M8 21 L8 12 a4 4 0 0 1 8 0 L16 21 Z", SIDE, INK, 1.3}, {"M5 19 L11 23 M11 19 L5 23", nullptr, RED, 1.8}}},
            };
            return all.at(tool);
        }

        const Drawing& drawingOf(Icon icon)
        {
            // The same small house in all the views and styles.
            static const char *front = "M4 12 L4 20 L13 20 L13 12 L8.5 7 Z", *side = "M13 12 L13 20 L20.5 17 L20.5 9.5 Z", *roof = "M8.5 7 L16 4.5 L20.5 9.5 L13 12 Z", *lines = "M4 12 L4 20 L13 20 L20.5 17 L20.5 9.5 L16 4.5 L8.5 7 Z M8.5 7 L13 12 L20.5 9.5 M13 12 L13 20";
            static const std::map<Icon, Drawing> all{
                {Icon::New, {{"M5 2.5 h9 l5 5 v14 h-14 Z", PAPER, INK, 1.3}, {"M14 2.5 v5 h5", nullptr, INK, 1.2}}},
                {Icon::Open, {{"M2.5 19 V5 h6.5 l2 2.5 h8 V10", WOOD, INK, 1.2}, {"M2.5 19.5 L6 10 H22 L18.5 19.5 Z", "#f6d38b", INK, 1.2}}},
                {Icon::Save, {{"M3.5 3.5 h14 l3 3 v14 h-17 Z", BLUE, INK, 1.2}, {"M7 3.5 h9 v6 h-9 Z", PAPER}, {"M6.5 13 h11 v7.5 h-11 Z", PAPER}, {"M13 4.5 h2 v4 h-2 Z", INK}}},
                {Icon::Undo, {{"M8.5 4 L3.5 9 L8.5 14", nullptr, BLUE, 2.2}, {"M4 9 H14 A5.5 5.5 0 0 1 14 20 H9", nullptr, BLUE, 2.2}}},
                {Icon::Redo, {{"M15.5 4 L20.5 9 L15.5 14", nullptr, BLUE, 2.2}, {"M20 9 H10 A5.5 5.5 0 0 0 10 20 H15", nullptr, BLUE, 2.2}}},
                {Icon::Cut, {{"M7 3 L15.5 16 M17 3 L8.5 16", nullptr, INK, 1.6}, {"M6.5 15 a2.8 2.8 0 1 0 0.01 0 Z M17.5 15 a2.8 2.8 0 1 0 0.01 0 Z", nullptr, RED, 1.7}}},
                {Icon::Copy, {{"M4 3.5 h9 v12 h-9 Z", PAPER, INK, 1.2}, {"M10 8.5 h9.5 v12 h-9.5 Z", PAPER, INK, 1.2}, {"M12 12 h5.5 M12 14.5 h5.5 M12 17 h4", nullptr, BLUE, 1}}},
                {Icon::Paste, {{"M4 4.5 h14 v17 h-14 Z", WOOD, INK, 1.2}, {"M8 2.5 h6 v4 h-6 Z", SIDE, INK, 1.1}, {"M9.5 9.5 h11 v12 h-11 Z", PAPER, INK, 1.2}}},
                {Icon::Delete, {{"M5 5 L19 19 M19 5 L5 19", nullptr, RED, 3}}},
                {Icon::ZoomExtents, {{"M10 5.5 a5.5 5.5 0 1 0 0.01 0 Z", GLASS, INK, 1.5}, {"M14 15 L18 19", nullptr, INK, 2.4}, {"M2.5 7 V2.5 H7 M17 2.5 H21.5 V7 M21.5 17 V21.5 H17 M7 21.5 H2.5 V17", nullptr, RED, 1.7}}},
                {Icon::Previous, {{"M10 5.5 a5.5 5.5 0 1 0 0.01 0 Z", GLASS, INK, 1.4}, {"M14 15 L17 18", nullptr, INK, 2.2}, {"M22 6 H15 M18 3 L15 6 L18 9", nullptr, BLUE, 1.7}}},
                {Icon::Next, {{"M10 5.5 a5.5 5.5 0 1 0 0.01 0 Z", GLASS, INK, 1.4}, {"M14 15 L17 18", nullptr, INK, 2.2}, {"M15 6 H22 M19 3 L22 6 L19 9", nullptr, BLUE, 1.7}}},
                {Icon::Top, {{"M4 5 H20 V19 H4 Z", RED, INK, 1.3}, {"M4 12 H20", nullptr, INK, 1.3}}},
                {Icon::Front, {{"M4 11 L12 4 L20 11 V20 H4 Z", TOP, INK, 1.4}, {"M10 20 V14 H14 V20", BLUE, INK, 1.1}}},
                {Icon::Back, {{"M4 11 L12 4 L20 11 V20 H4 Z", SIDE, INK, 1.4}}},
                {Icon::Right, {{"M3 11 H21 V20 H3 Z", TOP, INK, 1.4}, {"M3 11 L3 5 H21 V11 Z", RED, INK, 1.4}, {"M13 14 h4 v3 h-4 Z", BLUE, INK, 1}}},
                {Icon::Left, {{"M3 11 H21 V20 H3 Z", SIDE, INK, 1.4}, {"M3 11 L3 5 H21 V11 Z", RED, INK, 1.4}, {"M7 14 h4 v3 h-4 Z", BLUE, INK, 1}}},
                {Icon::Iso, {{front, TOP}, {side, SIDE}, {roof, RED}, {lines, nullptr, INK, 1.2}}},
                {Icon::Component, {{"M12 2.5 L21 7 V17 L12 21.5 L3 17 V7 Z", GLASS, INK, 1.3}, {"M3 7 L12 11.5 L21 7 M12 11.5 V21.5", nullptr, INK, 1.2}, {"M7.5 4.8 L16.5 9.2 V13", nullptr, BLUE, 1.4}}},
                {Icon::Group, {{"M12 3 L20.5 7 V17 L12 21 L3.5 17 V7 Z", PAPER, INK, 1.3}, {"M3.5 7 L12 11 L20.5 7 M12 11 V21", nullptr, INK, 1.3}}},
                {Icon::List, {{"M3.5 4 h6 v6 h-6 Z M3.5 14 h6 v6 h-6 Z", GLASS, INK, 1.2}, {"M12.5 5.5 H21 M12.5 8.5 H18 M12.5 15.5 H21 M12.5 18.5 H18", nullptr, INK, 1.6}}},
                {Icon::Wireframe, {{lines, nullptr, INK, 1.2}}},
                {Icon::HiddenLine, {{front, PAPER}, {side, PAPER}, {roof, PAPER}, {lines, nullptr, INK, 1.2}}},
                {Icon::Shaded, {{front, "#f3e2c0"}, {side, "#d2bd92"}, {roof, "#c8503f"}, {lines, nullptr, INK, 1.2}}},
                {Icon::Textured, {{front, "#f3e2c0"}, {side, "#d2bd92"}, {roof, "#c8503f"}, {"M4 14.7 H13 M4 17.4 H13 M7 12 v2.7 M10 14.7 v2.7 M7 17.4 V20 M13 14.7 L20.5 12 M13 17.4 L20.5 14.6 M11 6.2 L15.5 11.2 M13.5 5.4 L18 10.4", nullptr, "#8d6b45", 0.8}, {lines, nullptr, INK, 1.2}}},
                {Icon::Monochrome, {{front, TOP}, {side, SIDE}, {roof, "#d5dde5"}, {lines, nullptr, INK, 1.2}}},
                {Icon::XRay, {{front, "#7fb0e855"}, {side, "#7fb0e877"}, {roof, "#7fb0e899"}, {lines, nullptr, INK, 1.2}, {"M4 20 L11.5 17 L20.5 17 M11.5 17 V9.5", nullptr, BLUE, 0.9}}},
                {Icon::Backward, {{"M14.5 5 L7 12 L14.5 19 M7.5 12 H20", nullptr, BLUE, 2.4}}},
                {Icon::Forward, {{"M9.5 5 L17 12 L9.5 19 M16.5 12 H4", nullptr, BLUE, 2.4}}},
                {Icon::Home, {{"M5 11.5 V20.5 H19 V11.5 L12 5 Z", PAPER, INK, 1.3}, {"M2.5 12.5 L12 3.5 L21.5 12.5", nullptr, RED, 2.2}, {"M10 20.5 V14.5 H14 V20.5", BLUE, INK, 1}}},
                {Icon::Details, {{"M4 7 H20 M4 12 H20 M4 17 H20", nullptr, INK, 2}}},
                {Icon::SecondPane, {{"M4 3.5 H20 V20.5 H4 Z", PAPER, INK, 1.4}, {"M4 13 H20", nullptr, INK, 1.4}, {"M7 6.5 h3 v3 h-3 Z M12.5 6.5 h3 v3 h-3 Z M7 15.5 h3 v3 h-3 Z M12.5 15.5 h3 v3 h-3 Z", BLUE}}},
                {Icon::Create, {{"M4 7.5 L12 3.5 L20 7.5 V16.5 L12 20.5 L4 16.5 Z", GLASS, INK, 1.3}, {"M17 13 V22 M12.5 17.5 H21.5", nullptr, GREEN, 3}}},
                {Icon::Default, {{"M4 4 H20 V20 H4 Z", PAPER, INK, 1.3}, {"M4 20 L20 4 V20 Z", SIDE, INK, 1.1}}},
                {Icon::Eyedropper, {{"M13 6.5 L17.5 11 L8.5 20 L4 20.8 L4.5 16 Z", GLASS, INK, 1.3}, {"M11.5 5.5 L18.5 12.5 M15 9 L18.5 5.5 A2.4 2.4 0 0 0 15 3 Z", RED, INK, 2.2}}},
                {Icon::Screen, {{"M3 4 H21 V16 H3 Z", GLASS, INK, 1.4}, {"M8 20.5 H16 M12 16 V20.5", nullptr, INK, 1.6}, {"M12 7.2 a2.8 2.8 0 1 0 0.01 0 Z", RED, INK, 1}}},
                {Icon::Link, {{"M10 14 L14 10", nullptr, INK, 2}, {"M11 7.5 L13.5 5 A4 4 0 0 1 19 10.5 L16.5 13", nullptr, INK, 2}, {"M13 16.5 L10.5 19 A4 4 0 0 1 5 13.5 L7.5 11", nullptr, INK, 2}}},
                {Icon::Update, {{"M19 9 A7.5 7.5 0 0 0 5.4 8", nullptr, GREEN, 2.2}, {"M5 15 A7.5 7.5 0 0 0 18.6 16", nullptr, GREEN, 2.2}, {"M20.8 4.5 V10.5 H14.8 Z M3.2 19.5 V13.5 H9.2 Z", GREEN}}},
                {Icon::EdgePart, {{lines, nullptr, INK, 1.5}}},
                {Icon::FacePart, {{front, "#f3e2c0"}, {side, "#d2bd92"}, {roof, "#c8503f"}, {lines, nullptr, SIDE, 0.8}}},
                {Icon::BackgroundPart, {{"M3 4 H21 V13 H3 Z", "#8fbfe8"}, {"M3 13 H21 V20 H3 Z", "#9db48a"}, {"M3 4 H21 V20 H3 Z", nullptr, INK, 1.2}}},
                {Icon::WatermarkPart, {{"M4 3.5 H20 V20.5 H4 Z", PAPER, INK, 1.3}, {"M12 7 C15 11 16.5 12.8 16.5 14.6 A4.5 4.5 0 0 1 7.5 14.6 C7.5 12.8 9 11 12 7 Z", GLASS, BLUE, 1.3}}},
                {Icon::ModelingPart, {{"M4 8 L12 4 L20 8 V16 L12 20 L4 16 Z", nullptr, BLUE, 2}, {"M4 8 L12 12 L20 8 M12 12 V20", nullptr, BLUE, 1.4}}},
                {Icon::Add, {{"M12 4 V20 M4 12 H20", nullptr, GREEN, 3.4}}},
                {Icon::Remove, {{"M4 12 H20", nullptr, RED, 3.4}}},
                {Icon::Edit, {{"M4 20 L6 14 L16 4 L20 8 L10 18 Z", WOOD, INK, 1.3}, {"M4 20 L6 14 L10 18 Z", PAPER, INK, 1}}},
                {Icon::Up, {{"M5 14.5 L12 7 L19 14.5", nullptr, BLUE, 2.6}}},
                {Icon::Down, {{"M5 9.5 L12 17 L19 9.5", nullptr, BLUE, 2.6}}},
                {Icon::Text3D, {{"M8 21 L14 5 L19 3.5 L13.5 19.6 Z", SIDE, INK, 1}, {"M2 21 L8.5 4.5 H14 L19 21 H15 L13.8 17 H7.6 L6 21 Z", RED, INK, 1.2}, {"M8.9 13.6 H12.8 L11.2 8.2 Z", PAPER, INK, 1}}},
                {Icon::BackEdges, {{lines, nullptr, INK, 1.2}, {"M4 20 L11.5 17 M13.5 17 L20.5 17 M11.5 15 V13 M11.5 11 V8", nullptr, BLUE, 1.4}}},
                {Icon::SectionPlanes, {{"M5 6 L18 3 V18 L5 21 Z", GLASS, RED, 1.7}, {"M9.5 9 v8 M13.5 8 v8", nullptr, RED, 0.9}}},
                {Icon::SectionCuts, {{"M4 10 L12 6 V20 L4 21 Z", SIDE, INK, 1.1}, {"M12 6 L20 4 V18 L12 20 Z", nullptr, INK, 1}, {"M12 6 V20", nullptr, RED, 2.6}}},
                {Icon::Contours, {{"M12 4 C20 4 22 9 21 14 S15 21 10 20 S2 15 3 10 S7 4 12 4 Z", GREEN, INK, 1.2}, {"M12.5 7.5 C17 7.5 18 10 17 13 S13 17 10.5 16.5 S6.5 13.5 7 11 S9.5 7.5 12.5 7.5 Z", TOP, INK, 1.1}, {"M12.3 10.6 a1.8 1.5 0 1 0 0.01 0 Z", RED, INK, 0.9}}},
                {Icon::TurnTexture, {{"M4 6 H16 V18 H4 Z", GLASS, INK, 1.2}, {"M4 10 H16 M4 14 H16 M10 6 V10 M7 10 V14 M13 10 V14 M10 14 V18", nullptr, INK, 0.9}, {"M4 16.5 a1.8 1.8 0 1 0 0.01 0 Z", RED}, {"M16 16.5 a1.8 1.8 0 1 0 0.01 0 Z", GREEN}, {"M4 4.5 a1.8 1.8 0 1 0 0.01 0 Z", BLUE}}},
                {Icon::Shadows, {{"M8 19 L16 22 L23 18 L15 15.5 Z", "#8a929b"}, {"M4 10 L11 13 V21 L4 18 Z", TOP, INK, 1.1}, {"M11 13 L17 10.5 V18 L11 21 Z", SIDE, INK, 1.1}, {"M4 10 L10 7.5 L17 10.5 L11 13 Z", PAPER, INK, 1.1}, {"M19 2 a3 3 0 1 0 0.01 0 Z", WOOD, INK, 0.8}}},
            };
            return all.at(icon);
        }

        std::shared_ptr<Group> draw(const Drawing& drawing, double size)
        {
            auto group = std::make_shared<Group>();
            for (const Stroke& stroke : drawing)
            {
                auto path = std::make_shared<shape::SVGPath>();
                path->setContent(stroke.path);
                path->setFill(stroke.fill != nullptr ? paint::Color::web(stroke.fill) : paint::Color::TRANSPARENT);
                if (stroke.line != nullptr)
                {
                    path->setStroke(paint::Color::web(stroke.line));
                    path->setStrokeWidth(stroke.width);
                    path->setStrokeLineJoin(shape::StrokeLineJoin::ROUND);
                    path->setStrokeLineCap(shape::StrokeLineCap::ROUND);
                }
                group->getChildren().add(path);
            }
            if (size != 24)
                group->getTransforms().add(std::make_shared<transform::Scale>(size / 24, size / 24));
            return group;
        }

        std::shared_ptr<Node> boxed(const Drawing& drawing, double size)
        {
            auto pane = std::make_shared<Pane>();
            pane->setMinSize(size, size);
            pane->setPrefSize(size, size);
            pane->setMaxSize(size, size);
            pane->setMouseTransparent(true);
            auto group = draw(drawing, size);
            group->setManaged(false);
            pane->getChildren().add(group);
            return pane;
        }

        std::shared_ptr<image::WritableImage> pictureOf(const std::shared_ptr<Node>& node, int width, int height)
        {
            SnapshotParameters parameters;
            parameters.setFill(paint::Color::TRANSPARENT);
            parameters.setViewport(geometry::Rectangle2D(0, 0, width, height));
            return node->snapshot(parameters);
        }
    }

    std::shared_ptr<Node> iconFor(ToolKind tool, double size) { return boxed(drawingOf(tool), size); }
    std::shared_ptr<Node> iconFor(Icon icon, double size) { return boxed(drawingOf(icon), size); }

    std::shared_ptr<image::Image> programIcon(double size) { return pictureOf(draw(drawingOf(Icon::Iso), size), static_cast<int>(size), static_cast<int>(size)); }

    scene::Cursor cursorFor(sketch::Cursor cursor)
    {
        if (cursor == sketch::Cursor::Arrow)
            return scene::Cursor::DEFAULT;
        if (cursor == sketch::Cursor::Cross)
            return scene::Cursor::CROSSHAIR;
        static std::map<sketch::Cursor, scene::Cursor> made;
        if (const auto known = made.find(cursor); known != made.end())
            return known->second;
        struct Shape
        {
            std::variant<ToolKind, Icon> picture;
            double x, y; ///< the point of the picture that points
        };
        static const std::map<sketch::Cursor, Shape> shapes{
            {sketch::Cursor::Pencil, {ToolKind::Line, 4, 20}},       {sketch::Cursor::Eraser, {ToolKind::Eraser, 8, 18}},       {sketch::Cursor::Move, {ToolKind::Move, 12, 12}},
            {sketch::Cursor::Rotate, {ToolKind::Rotate, 12, 12}},    {sketch::Cursor::Scale, {ToolKind::Scale, 4, 4}},          {sketch::Cursor::PushPull, {ToolKind::PushPull, 12, 14}},
            {sketch::Cursor::Offset, {ToolKind::Offset, 8, 8}},      {sketch::Cursor::Follow, {ToolKind::FollowMe, 4, 20}},     {sketch::Cursor::Tape, {ToolKind::TapeMeasure, 22, 18}},
            {sketch::Cursor::Protractor, {ToolKind::Protractor, 12, 17}}, {sketch::Cursor::Paint, {ToolKind::PaintBucket, 20, 19}}, {sketch::Cursor::Orbit, {ToolKind::Orbit, 12, 12}},
            {sketch::Cursor::Pan, {ToolKind::Pan, 12, 12}},          {sketch::Cursor::Zoom, {ToolKind::Zoom, 10, 10}},          {sketch::Cursor::Walk, {ToolKind::Walk, 12, 12}},
            {sketch::Cursor::Look, {ToolKind::LookAround, 12, 12}},  {sketch::Cursor::Text, {ToolKind::Text, 21, 14}},          {sketch::Cursor::Section, {ToolKind::SectionPlane, 12, 12}},
            {sketch::Cursor::Sample, {Icon::Eyedropper, 4, 20.5}},   {sketch::Cursor::Texture, {Icon::TurnTexture, 10, 12}},
        };
        const Shape& shape = shapes.at(cursor);
        const Drawing& drawing = std::visit([](auto one) -> const Drawing& { return drawingOf(one); }, shape.picture);
        // A light border, so that it is seen before dark faces, too.
        auto both = std::make_shared<Group>();
        for (const Stroke& stroke : drawing)
        {
            auto halo = std::make_shared<shape::SVGPath>();
            halo->setContent(stroke.path);
            halo->setFill(stroke.fill != nullptr ? paint::Color::WHITE : paint::Color::TRANSPARENT);
            halo->setStroke(paint::Color::rgb(255, 255, 255, 0.85));
            halo->setStrokeWidth((stroke.line != nullptr ? stroke.width : 0) + 2);
            both->getChildren().add(halo);
        }
        both->getChildren().add(draw(drawing, 24));
        const auto picture = pictureOf(both, 26, 26);
        const scene::Cursor result = picture ? static_cast<const scene::Cursor&>(ImageCursor(picture, shape.x, shape.y)) : scene::Cursor(scene::Cursor::CROSSHAIR);
        made.emplace(cursor, result);
        return result;
    }
}
