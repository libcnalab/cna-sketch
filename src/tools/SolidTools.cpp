// SPDX-License-Identifier: MIT
#include "tools/SolidTools.hpp"

#include <array>
#include <utility>

#include "core/Commands.hpp"
#include "tools/DrawTools.hpp"
#include "tools/Editor.hpp"

namespace sketch
{
    std::optional<solids::Operation> operationOf(ToolKind kind)
    {
        using solids::Operation;
        switch (kind)
        {
        case ToolKind::OuterShell: return Operation::OuterShell;
        case ToolKind::Union: return Operation::Union;
        case ToolKind::Intersect: return Operation::Intersect;
        case ToolKind::Subtract: return Operation::Subtract;
        case ToolKind::Trim: return Operation::Trim;
        case ToolKind::Split: return Operation::Split;
        default: return std::nullopt;
        }
    }

    // ---- solid bodies ------------------------------------------------------------------------------

    SolidTool::SolidTool(Editor& editor, solids::Operation operation) : Tool(editor), operation_(operation)
    {
        const auto chosen = editor.document.selected(Entity::Kind::Instance);
        if (chosen.size() == 1 && commands::isSolid(editor.document, *chosen.begin()))
            first_ = *chosen.begin();
    }

    void SolidTool::move(Vec2 pixel, Modifiers)
    {
        pixel_ = pixel;
        const auto entity = editor_.view().pick(pixel);
        under_ = entity && entity->kind == Entity::Kind::Instance && entity->id != first_ ? entity->id : NONE;
        fits_ = under_ != NONE && commands::isSolid(editor_.document, under_);
    }

    void SolidTool::refresh()
    {
        if (first_ != NONE && !editor_.document.activeContent().instances.has(first_))
            first_ = NONE;
        move(pixel_, {});
    }

    void SolidTool::down(Vec2 pixel, Modifiers modifiers)
    {
        move(pixel, modifiers);
        if (!fits_)
        {
            if (under_ != NONE)
                editor_.tell("This is no solid group: every edge has to have two faces, and nothing else may be in it.");
            return;
        }
        if (first_ == NONE)
        {
            first_ = std::exchange(under_, NONE);
            editor_.document.select({{Entity::Kind::Instance, first_}});
            return;
        }
        const Id cutter = first_;
        if (const std::string why = commands::combine(editor_.document, operation_, {first_, under_}); !why.empty())
        {
            editor_.tell(why);
            return;
        }
        // One can go on with what has come out, or with the same cutter.
        first_ = !solids::isOrdered(operation_) ? editor_.document.selection().begin()->id : operation_ == solids::Operation::Trim ? cutter : NONE;
        under_ = NONE;
    }

    bool SolidTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || key != Key::Escape || first_ == NONE)
            return false;
        cancel();
        editor_.document.select({});
        return true;
    }

    std::string SolidTool::status() const
    {
        using solids::Operation;
        const bool second = first_ != NONE;
        switch (operation_)
        {
        case Operation::Subtract: return second ? "Click the solid group from which it is taken away." : "Click the solid group that is taken away from another.";
        case Operation::Trim: return second ? "Click the solid group that is trimmed." : "Click the solid group that trims another and stays.";
        case Operation::Intersect: return second ? "Click the second solid group. What both have in common stays." : "Click the first solid group.";
        case Operation::Split: return second ? "Click the second solid group." : "Click the first of two solid groups that are divided where they meet.";
        default: return second ? "Click the solid group that is joined to it. Esc = begin again." : "Click the first solid group.";
        }
    }

    void SolidTool::draw(Overlay& overlay) const
    {
        const Model& model = editor_.document.model();
        const auto& instances = editor_.document.activeContent().instances;
        const auto frame = [&](Id id, Color color) {
            if (!instances.has(id))
                return;
            const Box box = model.bounds(instances[id].definition);
            const Transform at = editor_.document.activeTransform() * instances[id].at;
            const auto corner = [&](int i) { return at.point({(i & 1) != 0 ? box.high.x : box.low.x, (i & 2) != 0 ? box.high.y : box.low.y, (i & 4) != 0 ? box.high.z : box.low.z}); };
            for (int i = 0; i < 8; ++i)
                for (const int bit : {1, 2, 4})
                    if ((i & bit) == 0)
                        overlay.lines.push_back({corner(i), corner(i | bit), color, 2, false});
        };
        frame(first_, colors::BLUE);
        if (under_ == NONE)
            return;
        frame(under_, fits_ ? colors::ORANGE : colors::RED);
        overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, !fits_ ? "Not a solid group" : first_ == NONE ? "Solid group 1" : "Solid group 2"};
    }

    // ---- Axes --------------------------------------------------------------------------------------

    void drawAxes(Overlay& overlay, const Transform& axes, double size)
    {
        const std::array<std::pair<Vec3, Color>, 3> all{{{axes.x, colors::RED}, {axes.y, colors::GREEN}, {axes.z, colors::BLUE}}};
        for (const auto& [direction, color] : all)
        {
            overlay.lines.push_back({axes.t, axes.t + direction * size, color, 3, false});
            overlay.lines.push_back({axes.t, axes.t - direction * (size * 0.5), color, 1, true});
        }
    }

    Transform AxesTool::present() const
    {
        if (from_)
            return *from_;
        if (instance_ == NONE || !editor_.document.activeContent().instances.has(instance_))
            return editor_.axes();
        return rigid(editor_.document.activeTransform() * editor_.document.activeContent().instances[instance_].at);
    }

    Transform AxesTool::preview(Vec3 point) const
    {
        Transform axes = present();
        axes.t = origin_.value_or(point);
        if (!origin_)
            return axes;
        if (!red_)
        {
            // Blue stays as near to where it was as it can.
            const Vec3 to = normalized(point - axes.t);
            if (to == Vec3{})
                return axes;
            Vec3 y = cross(axes.z, to);
            if (length(y) < 1e-6)
                y = axes.y;
            axes.x = to;
            axes.y = normalized(y);
        }
        else
        {
            axes.x = *red_;
            const Vec3 y = point - axes.t - axes.x * dot(point - axes.t, axes.x);
            if (length(y) <= TOLERANCE)
                return shown_;
            axes.y = normalized(y);
        }
        axes.z = cross(axes.x, axes.y);
        return axes;
    }

    void AxesTool::moved() { shown_ = preview(snap_.point); }
    void AxesTool::clicked() { take(snap_.point); }

    void AxesTool::take(Vec3 point)
    {
        if (!origin_)
        {
            origin_ = point;
            shown_ = preview(point);
            releaseLock();
            return;
        }
        if (distance(point, *origin_) <= TOLERANCE)
            return;
        if (!red_)
        {
            shown_ = preview(point);
            red_ = shown_.x;
            releaseLock();
            return;
        }
        if (length(cross(point - *origin_, *red_)) > TOLERANCE)
            finish(preview(point));
    }

    void AxesTool::multiClick(Vec2, int clicks, Modifiers)
    {
        if (clicks != 2 || !origin_ || red_)
            return;
        Transform axes = present();
        axes.t = *origin_;
        finish(axes);
    }

    void AxesTool::finish(const Transform& axes)
    {
        const Id instance = instance_;
        cancel();
        if (done_)
        {
            const auto done = std::move(done_);
            editor_.use(ToolKind::Select);
            done(axes);
            return;
        }
        commands::setAxes(editor_.document, axes, instance);
        editor_.use(ToolKind::Select);
    }

    bool AxesTool::enter(const std::string& text)
    {
        const auto point = parsePoint(text, editor_.axes(), origin_.value_or(editor_.axes().t), editor_.units());
        if (!point)
            return false;
        take(*point);
        editor_.changed();
        return true;
    }

    bool AxesTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (pressed && key == Key::Escape && !isBusy() && !lock_)
        {
            const auto done = std::move(done_);
            editor_.use(ToolKind::Select);
            if (done)
                done(std::nullopt);
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    void AxesTool::cancel()
    {
        origin_.reset();
        red_.reset();
        PointTool::cancel();
    }

    std::string AxesTool::status() const
    {
        return !origin_ ? "Click where the axes begin." : !red_ ? "Click where the red axis goes. Double-click = keep the directions." : "Click to which side the green axis goes.";
    }

    void AxesTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!hasSnap_)
            return;
        drawAxes(overlay, shown_, 90 * editor_.projection().pixelSize(shown_.t));
    }
}
