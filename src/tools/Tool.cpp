// SPDX-License-Identifier: MIT
#include "tools/Tool.hpp"

#include "tools/Editor.hpp"

namespace sketch
{
    namespace
    {
        constexpr double DRAG = 6; ///< pixels that make a drag of a click
    }

    Vec3 PointTool::local(Vec3 world) const { return editor_.toLocal(world); }

    void PointTool::find()
    {
        beforeSnap();
        Inference::Request request;
        request.pixel = pixel_;
        request.base = basePoint();
        request.axes = editor_.axes();
        request.lock = lock_;
        prepare(request);
        snap_ = editor_.inference().find(editor_.view(), request);
        hasSnap_ = true;
        moved();
    }

    void PointTool::move(Vec2 pixel, Modifiers modifiers)
    {
        pixel_ = pixel;
        modifiers_ = modifiers;
        find();
    }

    void PointTool::down(Vec2 pixel, Modifiers modifiers)
    {
        move(pixel, modifiers);
        isDown_ = true;
        pressed_ = pixel;
        const Snap at = snap_;
        clicked();
        begin_ = at;
    }

    void PointTool::up(Vec2 pixel, Modifiers modifiers)
    {
        if (!isDown_)
            return;
        isDown_ = false;
        if (length(pixel - pressed_) < DRAG)
            return;
        // Pressing, dragging and letting go gives two points at once.
        move(pixel, modifiers);
        if (isBusy())
        {
            const Snap at = snap_;
            clicked();
            begin_ = at;
        }
    }

    void PointTool::refresh()
    {
        if (hasSnap_)
            find();
    }

    void PointTool::releaseLock()
    {
        lock_.reset();
        lockedAxis_ = -1;
        shiftLocked_ = false;
    }

    void PointTool::toggleAxis(int axis)
    {
        const bool same = lockedAxis_ == axis;
        releaseLock();
        if (same || !basePoint())
            return;
        const Transform axes = editor_.axes();
        static constexpr const char* names[] = {"On Red Axis", "On Green Axis", "On Blue Axis"};
        static constexpr Color shades[] = {colors::RED, colors::GREEN, colors::BLUE};
        lock_ = Lock{Lock::Kind::Line, *basePoint(), axis == 0 ? axes.x : axis == 1 ? axes.y : axes.z, shades[axis], names[axis]};
        lockedAxis_ = axis;
    }

    bool PointTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        modifiers_ = modifiers;
        if (pressed && (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down))
        {
            if (key == Key::Down)
                releaseLock();
            else
                toggleAxis(key == Key::Right ? 0 : key == Key::Left ? 1 : 2);
            if (hasSnap_)
                find();
            return true;
        }
        if (key == Key::Shift)
        {
            if (!pressed && shiftLocked_)
            {
                releaseLock();
                find();
                return true;
            }
            if (pressed && !lock_ && hasSnap_)
            {
                // Keeps to what is offered at the moment.
                if (snap_.direction != Vec3{} && (snap_.from || snap_.kind == Snap::Kind::Edge || snap_.kind == Snap::Kind::Guide))
                    lock_ = Lock{Lock::Kind::Line, snap_.from.value_or(snap_.point), snap_.direction, snap_.color, snap_.tip};
                else if (snap_.plane && snap_.kind == Snap::Kind::Face)
                    lock_ = Lock{Lock::Kind::Plane, snap_.point, snap_.plane->normal, snap_.color, snap_.tip};
                shiftLocked_ = lock_.has_value();
                if (shiftLocked_)
                    find();
                return shiftLocked_;
            }
        }
        if (pressed && key == Key::Escape && (isBusy() || lock_))
        {
            cancel();
            return true;
        }
        return false;
    }

    void PointTool::cancel()
    {
        releaseLock();
        isDown_ = false;
    }

    void PointTool::draw(Overlay& overlay) const
    {
        if (!hasSnap_)
            return;
        if (editor_.habits.crosshairs && cursor() == Cursor::Pencil)
        {
            const Transform axes = editor_.axes();
            for (const Vec3 way : {axes.x, axes.y, axes.z})
                overlay.lines.push_back({snap_.point, snap_.point + way, colorAlong(axes, way), 1, false, true});
        }
        const auto mark = [&](const Snap& snap) {
            const auto shape = snap.kind == Snap::Kind::Edge || snap.kind == Snap::Kind::Guide ? Overlay::Dot::Shape::Square
                               : snap.kind == Snap::Kind::Face                                 ? Overlay::Dot::Shape::Diamond
                               : snap.kind == Snap::Kind::Intersection                         ? Overlay::Dot::Shape::Cross
                                                                                               : Overlay::Dot::Shape::Circle;
            overlay.dots.push_back({snap.point, snap.color, shape, 9});
        };
        if (const auto base = basePoint(); base && begin_ && !begin_->tip.empty() && same(*base, begin_->point) && !same(*base, snap_.point))
            mark(*begin_);
        if (snap_.from && !same(*snap_.from, snap_.point))
            overlay.lines.push_back({*snap_.from, snap_.point, snap_.color, lock_ ? 3.0 : 1.0, !lock_});
        if (snap_.tip.empty())
            return;
        mark(snap_);
        overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, snap_.tip};
    }

    const char* nameOf(ToolKind kind)
    {
        switch (kind)
        {
        case ToolKind::Select: return "Select";
        case ToolKind::Eraser: return "Eraser";
        case ToolKind::Line: return "Line";
        case ToolKind::Rectangle: return "Rectangle";
        case ToolKind::PushPull: return "Push/Pull";
        case ToolKind::Orbit: return "Orbit";
        case ToolKind::Pan: return "Pan";
        case ToolKind::Zoom: return "Zoom";
        case ToolKind::ZoomWindow: return "Zoom Window";
        case ToolKind::Circle: return "Circle";
        case ToolKind::Arc: return "Arc";
        case ToolKind::Polygon: return "Polygon";
        case ToolKind::Freehand: return "Freehand";
        case ToolKind::Move: return "Move";
        case ToolKind::Rotate: return "Rotate";
        case ToolKind::Scale: return "Scale";
        case ToolKind::Offset: return "Offset";
        case ToolKind::FollowMe: return "Follow Me";
        case ToolKind::TapeMeasure: return "Tape Measure";
        case ToolKind::Protractor: return "Protractor";
        case ToolKind::PaintBucket: return "Paint Bucket";
        case ToolKind::Dimension: return "Dimensions";
        case ToolKind::Text: return "Text";
        case ToolKind::SectionPlane: return "Section Plane";
        case ToolKind::Walk: return "Walk";
        case ToolKind::LookAround: return "Look Around";
        case ToolKind::PositionCamera: return "Position Camera";
        case ToolKind::Axes: return "Axes";
        case ToolKind::OuterShell: return "Outer Shell";
        case ToolKind::Intersect: return "Intersect";
        case ToolKind::Union: return "Union";
        case ToolKind::Subtract: return "Subtract";
        case ToolKind::Trim: return "Trim";
        case ToolKind::Split: return "Split";
        case ToolKind::FromScratch: return "From Scratch";
        case ToolKind::Smoove: return "Smoove";
        case ToolKind::Stamp: return "Stamp";
        case ToolKind::Drape: return "Drape";
        case ToolKind::AddDetail: return "Add Detail";
        case ToolKind::FlipEdge: return "Flip Edge";
        case ToolKind::Divide: return "Divide";
        }
        return "";
    }
}
