// SPDX-License-Identifier: MIT
#include <stdexcept>

#include "tools/DrawTools.hpp"
#include "tools/MarkTools.hpp"
#include "tools/PushPullTool.hpp"
#include "tools/SandboxTools.hpp"
#include "tools/SelectTools.hpp"
#include "tools/ShapeTools.hpp"
#include "tools/SolidTools.hpp"
#include "tools/TransformTools.hpp"
#include "tools/ViewTools.hpp"

namespace sketch
{
    std::unique_ptr<Tool> makeTool(ToolKind kind, Editor& editor)
    {
        switch (kind)
        {
        case ToolKind::Select: return std::make_unique<SelectTool>(editor);
        case ToolKind::Eraser: return std::make_unique<EraserTool>(editor);
        case ToolKind::Line: return std::make_unique<LineTool>(editor);
        case ToolKind::Rectangle: return std::make_unique<RectangleTool>(editor);
        case ToolKind::PushPull: return std::make_unique<PushPullTool>(editor);
        case ToolKind::Orbit: return std::make_unique<OrbitTool>(editor);
        case ToolKind::Pan: return std::make_unique<PanTool>(editor);
        case ToolKind::Zoom: return std::make_unique<ZoomTool>(editor);
        case ToolKind::ZoomWindow: return std::make_unique<ZoomWindowTool>(editor);
        case ToolKind::Circle: return std::make_unique<CircleTool>(editor, false);
        case ToolKind::Polygon: return std::make_unique<CircleTool>(editor, true);
        case ToolKind::Arc: return std::make_unique<ArcTool>(editor);
        case ToolKind::Freehand: return std::make_unique<FreehandTool>(editor);
        case ToolKind::Move: return std::make_unique<MoveTool>(editor);
        case ToolKind::Rotate: return std::make_unique<RotateTool>(editor, false);
        case ToolKind::Protractor: return std::make_unique<RotateTool>(editor, true);
        case ToolKind::Scale: return std::make_unique<ScaleTool>(editor);
        case ToolKind::Offset: return std::make_unique<OffsetTool>(editor);
        case ToolKind::FollowMe: return std::make_unique<FollowMeTool>(editor);
        case ToolKind::TapeMeasure: return std::make_unique<TapeMeasureTool>(editor);
        case ToolKind::Walk: return std::make_unique<WalkTool>(editor);
        case ToolKind::LookAround: return std::make_unique<LookAroundTool>(editor);
        case ToolKind::PositionCamera: return std::make_unique<PositionCameraTool>(editor);
        case ToolKind::PaintBucket: return std::make_unique<PaintTool>(editor);
        case ToolKind::Dimension: return std::make_unique<DimensionTool>(editor);
        case ToolKind::Text: return std::make_unique<TextTool>(editor);
        case ToolKind::SectionPlane: return std::make_unique<SectionTool>(editor);
        case ToolKind::Axes: return std::make_unique<AxesTool>(editor);
        case ToolKind::OuterShell:
        case ToolKind::Intersect:
        case ToolKind::Union:
        case ToolKind::Subtract:
        case ToolKind::Trim:
        case ToolKind::Split: return std::make_unique<SolidTool>(editor, *operationOf(kind));
        case ToolKind::FromScratch: return std::make_unique<GridTool>(editor);
        case ToolKind::Smoove: return std::make_unique<SmooveTool>(editor);
        case ToolKind::Stamp: return std::make_unique<StampTool>(editor);
        case ToolKind::Drape: return std::make_unique<DrapeTool>(editor);
        case ToolKind::AddDetail: return std::make_unique<AddDetailTool>(editor);
        case ToolKind::FlipEdge: return std::make_unique<FlipEdgeTool>(editor);
        case ToolKind::Divide: return std::make_unique<DivideTool>(editor);
        }
        throw std::logic_error("There is no such tool");
    }
}
