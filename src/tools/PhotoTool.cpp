// SPDX-License-Identifier: MIT
#include "tools/PhotoTool.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "tools/Snap.hpp"

namespace sketch
{
    namespace
    {
        constexpr Color YELLOW{250, 205, 30, 255};
        constexpr std::array<Color, 3> AXIS_COLORS{colors::RED, colors::GREEN, colors::BLUE};
        Color fainter(Color c, std::uint8_t a) { return {c.r, c.g, c.b, a}; }
    }

    PhotoTool::PhotoTool(Editor& editor, std::size_t scene, std::optional<Camera> before)
        : Tool(editor), scene_(scene), seen_(editor.document.model().scenes.at(scene).camera), added_(before), first_(editor.document.model().scenes[scene].photo.value_or(PhotoMatch{}))
    {
    }

    const PhotoMatch* PhotoTool::match() const
    {
        const auto& scenes = editor_.document.model().scenes;
        return scene_ < scenes.size() && scenes[scene_].photo ? &*scenes[scene_].photo : nullptr;
    }

    Vec2& PhotoTool::endOf(PhotoMatch& match, int which)
    {
        const auto i = static_cast<std::size_t>(which);
        return (i < 4 ? match.red : match.green)[i / 2 % 2][i % 2];
    }

    Vec3 PhotoTool::axis(int which) const
    {
        const Transform& axes = editor_.document.model().axes;
        return which == 0 ? axes.x : which == 1 ? axes.y : axes.z;
    }

    std::optional<double> PhotoTool::along(int which, Vec2 pixel) const
    {
        const Ray ray = (dragging_ ? from_ : editor_.projection()).ray(pixel);
        const auto near = nearestOfLines(ray.origin, ray.direction, editor_.document.model().axes.t, axis(which));
        return near && near->first > 0 ? std::optional(near->second) : std::nullopt;
    }

    PhotoTool::Grip PhotoTool::gripAt(Vec2 pixel) const
    {
        if (match() == nullptr)
            return {};
        PhotoMatch now = *match();
        const Projection seen = editor_.projection();
        const auto away = [&](Vec2 place) { return length(seen.fromPhoto(place) - pixel); };
        // Around the end of a line that lies on the origin the origin can still be taken.
        const auto end = [&](double nearest) {
            Grip best;
            for (int i = 0; i < 8; ++i)
                if (const double d = away(endOf(now, i)); d <= nearest)
                {
                    nearest = d;
                    best = {Grip::Kind::End, i};
                }
            return best;
        };
        if (const Grip exact = end(6); exact.kind != Grip::Kind::None)
            return exact;
        if (away(now.origin) <= 12)
            return {Grip::Kind::Origin, 0};
        if (const Grip near = end(11); near.kind != Grip::Kind::None)
            return near;
        const auto red = now.vanishing(false), green = now.vanishing(true);
        for (const bool ofGreen : {false, true})
            if (const auto& at = ofGreen ? green : red; at && away(*at) <= 10)
                return {Grip::Kind::Vanishing, ofGreen ? 1 : 0};
        for (const int i : {2, 0, 1})
            if (const auto t = along(i, pixel))
                if (const auto on = seen.toPixel(editor_.document.model().axes.t + axis(i) * *t); on && length(*on - pixel) <= 6)
                    return {Grip::Kind::Axis, i};
        if (red && green)
        {
            const Vec2 a = seen.fromPhoto(*red), b = seen.fromPhoto(*green), way = b - a;
            const double t = length(way) > 1 ? std::clamp(dot(pixel - a, way) / dot(way, way), 0.0, 1.0) : 0;
            if (length(a + way * t - pixel) <= 5)
                return {Grip::Kind::Horizon, 0};
        }
        return {};
    }

    bool PhotoTool::isOutside(Vec2 pixel) const
    {
        const Vec2 place = editor_.projection().toPhoto(pixel);
        return match() != nullptr && (std::abs(place.x) > match()->aspect / 2 || std::abs(place.y) > 0.5);
    }

    void PhotoTool::apply(Model& model, const PhotoMatch& match)
    {
        Scene& scene = model.scenes[scene_];
        scene.photo = match;
        const auto camera = match.camera(model.axes);
        refused_ = !camera;
        if (camera)
            scene.camera = *camera;
    }

    void PhotoTool::look()
    {
        Camera camera = editor_.document.model().scenes[scene_].camera;
        seen_ = camera;
        camera.enlarged = editor_.camera().enlarged;
        camera.moved = editor_.camera().moved;
        editor_.setCamera(camera);
    }

    void PhotoTool::move(Vec2 pixel, Modifiers)
    {
        if (!dragging_)
        {
            hovered_ = gripAt(pixel);
            outside_ = hovered_.kind == Grip::Kind::None && isOutside(pixel);
            return;
        }
        if (match() == nullptr)
            return;
        PhotoMatch now = before_;
        const Vec2 place = from_.toPhoto(pixel);
        if (grip_.kind == Grip::Kind::End)
            endOf(now, grip_.which) = place;
        else if (grip_.kind == Grip::Kind::Origin)
            now.origin = place;
        else if (grip_.kind == Grip::Kind::Vanishing)
            now.moveVanishing(grip_.which == 1, place);
        else if (grip_.kind == Grip::Kind::Horizon)
        {
            // Up and down only, the whole of it.
            for (const bool ofGreen : {false, true})
                if (const auto at = before_.vanishing(ofGreen))
                    now.moveVanishing(ofGreen, *at + Vec2{0, place.y - grabbed_});
        }
        else
        {
            const auto to = along(grip_.which, pixel);
            mark_ = {grip_.which, place};
            // What was taken goes with the mouse, so that all of the model is larger or smaller.
            if (!to || std::abs(*to) < 1e-6 || std::abs(grabbed_) < 1e-6 || (*to > 0) != (grabbed_ > 0))
                return;
            now.distance = std::clamp(before_.distance * grabbed_ / *to, 1.0, 1e9);
        }
        if (!std::exchange(moved_, true))
            editor_.document.begin("Match Photo");
        else
            editor_.document.restart();
        apply(editor_.document.change(), now);
        look();
    }

    void PhotoTool::down(Vec2 pixel, Modifiers)
    {
        if (match() == nullptr)
            return;
        grip_ = gripAt(pixel);
        mark_.reset();
        clicked_ = grip_.kind == Grip::Kind::None && isOutside(pixel);
        if (grip_.kind == Grip::Kind::None)
            return;
        before_ = *match();
        from_ = editor_.projection();
        dragging_ = true;
        moved_ = false;
        if (grip_.kind == Grip::Kind::Horizon)
            grabbed_ = from_.toPhoto(pixel).y;
        if (grip_.kind == Grip::Kind::Axis)
        {
            grabbed_ = along(grip_.which, pixel).value_or(0);
            mark_ = {grip_.which, from_.toPhoto(pixel)};
        }
    }

    void PhotoTool::up(Vec2 pixel, Modifiers)
    {
        dragging_ = false;
        if (std::exchange(moved_, false))
            editor_.document.commit();
        if (std::exchange(clicked_, false) && isOutside(pixel))
            editor_.use(ToolKind::Line);
    }

    bool PhotoTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || (key != Key::Escape && key != Key::Enter))
            return false;
        if (dragging_)
            cancel();
        else if (key == Key::Enter)
            editor_.use(ToolKind::Line);
        return true;
    }

    std::string PhotoTool::measure() const
    {
        if (!mark_ || match() == nullptr)
            return {};
        const Ray ray = editor_.projection().ray(editor_.projection().fromPhoto(mark_->at));
        const auto near = nearestOfLines(ray.origin, ray.direction, editor_.document.model().axes.t, axis(mark_->axis));
        return near ? formatLength(std::abs(near->second), editor_.units()) : std::string{};
    }

    bool PhotoTool::enter(const std::string& text)
    {
        const auto wanted = parseLength(text, editor_.units());
        if (!wanted || !(*wanted > 0) || !mark_ || match() == nullptr)
            return false;
        const auto now = along(mark_->axis, editor_.projection().fromPhoto(mark_->at));
        if (!now || std::abs(*now) < 1e-6)
            return false;
        PhotoMatch next = *match();
        next.distance = std::clamp(next.distance * *wanted / std::abs(*now), 1.0, 1e9);
        commands::change(editor_.document, "Match Photo", [&](Model& m) { apply(m, next); });
        look();
        return true;
    }

    void PhotoTool::startOver()
    {
        if (match() == nullptr)
            return;
        cancel();
        PhotoMatch next = PhotoMatch::fresh(match()->texture, match()->aspect);
        next.spacing = match()->spacing;
        next.grid = match()->grid;
        next.cover = match()->cover;
        mark_.reset();
        commands::change(editor_.document, "Match Photo", [&](Model& m) { apply(m, next); });
        look();
    }

    void PhotoTool::turn(bool right)
    {
        if (match() == nullptr)
            return;
        cancel();
        PhotoMatch next = *match();
        next.turn(right);
        mark_.reset();
        commands::change(editor_.document, "Match Photo", [&](Model& m) { apply(m, next); });
        look();
    }

    void PhotoTool::zoomVanishing()
    {
        if (match() == nullptr)
            return;
        cancel();
        Vec2 low{-match()->aspect / 2, -0.5}, high{match()->aspect / 2, 0.5};
        for (const bool ofGreen : {false, true})
            if (const auto at = match()->vanishing(ofGreen))
            {
                low = {std::min(low.x, at->x), std::min(low.y, at->y)};
                high = {std::max(high.x, at->x), std::max(high.y, at->y)};
            }
        const Projection seen = editor_.projection();
        Camera camera = editor_.camera();
        const double whole = seen.photoHeight() / camera.enlarged;
        camera.moved = (low + high) * 0.5;
        camera.enlarged = std::clamp(0.9 * std::min(seen.width() / (high.x - low.x), seen.height() / (high.y - low.y)) / whole, 0.05, 1.0);
        editor_.setCamera(camera);
    }

    void PhotoTool::giveUp()
    {
        cancel();
        leaving_ = true;
        if (match() != nullptr && added_)
        {
            const Camera back = *added_;
            commands::removeScenes(editor_.document, {scene_});
            editor_.setCamera(back);
        }
        else if (match() != nullptr && !(*match() == first_))
        {
            commands::change(editor_.document, "Cancel Match", [&](Model& m) { apply(m, first_); });
            look();
        }
        editor_.use(ToolKind::Select);
    }

    void PhotoTool::cancel()
    {
        dragging_ = false;
        refused_ = false;
        if (std::exchange(moved_, false))
        {
            editor_.document.abort();
            if (match() != nullptr)
                look();
        }
    }

    void PhotoTool::refresh()
    {
        if (leaving_ || dragging_)
            return;
        const bool there = match() != nullptr;
        // The history may have taken back what was matched.
        if (there && !(editor_.document.model().scenes[scene_].camera == seen_))
            look();
        else if (!there || !editor_.camera().seesLike(seen_))
        {
            leaving_ = true; // the user looks from elsewhere
            editor_.use(ToolKind::Select);
        }
    }

    std::string PhotoTool::status() const
    {
        if (refused_)
            return "No camera can see right angles so. Move the red and the green lines onto edges that meet at one.";
        if (mark_ && !dragging_)
            return "Type how far this place is from the origin.";
        switch ((dragging_ ? grip_ : hovered_).kind)
        {
        case Grip::Kind::End: return (dragging_ ? grip_ : hovered_).which < 4 ? "Move the red lines onto edges that run along the red axis." : "Move the green lines onto edges that run along the green axis.";
        case Grip::Kind::Origin: return "Move the origin to a corner, best on the ground.";
        case Grip::Kind::Axis: return "Drag along the axis to change the scale, or click and type a length.";
        case Grip::Kind::Vanishing: return (dragging_ ? grip_ : hovered_).which == 0 ? "Move the place where all lines along the red axis meet." : "Move the place where all lines along the green axis meet.";
        case Grip::Kind::Horizon: return "Drag the horizon up or down.";
        case Grip::Kind::None: break;
        }
        return "Move the ends of the lines onto edges of the photo. Then set the origin and drag an axis for the scale. Enter = done.";
    }

    Cursor PhotoTool::cursor() const { return (dragging_ ? grip_ : hovered_).kind == Grip::Kind::None ? Cursor::Arrow : Cursor::Move; }

    void PhotoTool::draw(Overlay& overlay) const
    {
        if (match() == nullptr)
            return;
        PhotoMatch now = *match();
        const Projection seen = editor_.projection();
        const Transform& axes = editor_.document.model().axes;
        const Vec3 o = axes.t;
        const double deep = std::max(1.0, seen.depth(o));
        // A place on the photograph, as far away as the origin.
        const auto at = [&](Vec2 place) {
            const Ray ray = seen.ray(seen.fromPhoto(place));
            return ray.at(deep / std::max(1e-6, dot(ray.direction, seen.camera().forward())));
        };
        if (now.grid && now.spacing > 0)
        {
            // On the ground and on the two walls behind the origin.
            constexpr int LINES = 10;
            const Vec3 viewer = axes.inverse().point(seen.camera().eye);
            const Vec3 steps[] = {axes.x * (viewer.x > 0 ? -now.spacing : now.spacing), axes.y * (viewer.y > 0 ? -now.spacing : now.spacing), axes.z * now.spacing};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    if (i != j)
                        for (int n = 1; n <= LINES; ++n)
                        {
                            const Vec3 from = o + steps[j] * n;
                            overlay.lines.push_back({from, from + steps[i] * LINES, fainter(AXIS_COLORS[static_cast<std::size_t>(i)], 110), 1, true});
                        }
        }
        // The edge of the photograph.
        const double side = now.aspect / 2;
        const Vec2 frame[] = {{-side, -0.5}, {side, -0.5}, {side, 0.5}, {-side, 0.5}};
        for (std::size_t i = 0; i < 4; ++i)
            overlay.lines.push_back({at(frame[i]), at(frame[(i + 1) % 4]), {255, 255, 255, 170}, 1, false});
        // The horizon: what is seen level with the eye.
        const Vec3 up = axes.z;
        const Camera& camera = seen.camera();
        const double x = dot(up, camera.right()), y = dot(up, camera.upward()), z = dot(up, camera.forward()), f = 0.5 / std::tan(camera.fieldOfView * std::numbers::pi / 360);
        if (std::abs(y) > 0.05)
        {
            const double left = seen.toPhoto({0, 0}).x, right = seen.toPhoto({seen.width(), 0}).x;
            const auto on = [&](double across) { return at({across, -(x * across + z * f) / y}); };
            overlay.lines.push_back({on(left), on(right), YELLOW, (dragging_ ? grip_ : hovered_).kind == Grip::Kind::Horizon ? 3.0 : 1.5, false});
        }
        const Grip& taken = dragging_ ? grip_ : hovered_;
        for (int i = 0; i < 3; ++i)
        {
            const bool lit = taken == Grip{Grip::Kind::Axis, i};
            const Color color = AXIS_COLORS[static_cast<std::size_t>(i)];
            const double far = deep * 20;
            overlay.lines.push_back({o, o + axis(i) * far, color, lit ? 4.0 : 2.0, false});
            overlay.lines.push_back({o, o - axis(i) * far, color, lit ? 3.0 : 1.0, true});
        }
        for (int i = 0; i < 8; i += 2)
            overlay.lines.push_back({at(endOf(now, i)), at(endOf(now, i + 1)), i < 4 ? colors::RED : colors::GREEN, 2, true});
        overlay.dots.push_back({o, YELLOW, Overlay::Dot::Shape::Square, taken.kind == Grip::Kind::Origin ? 19.0 : 16.0});
        for (int i = 0; i < 8; ++i)
            overlay.dots.push_back({at(endOf(now, i)), i < 4 ? colors::RED : colors::GREEN, Overlay::Dot::Shape::Square, taken == Grip{Grip::Kind::End, i} ? 12.0 : 9.0});
        for (const int i : {0, 1})
            if (const auto place = now.vanishing(i == 1))
                overlay.dots.push_back({at(*place), i == 0 ? colors::RED : colors::GREEN, Overlay::Dot::Shape::Square, taken == Grip{Grip::Kind::Vanishing, i} ? 15.0 : 12.0});
        if (outside_ && !dragging_)
            overlay.tip = {editor_.mouse(), "Click here when done"};
        if (mark_)
        {
            const Ray ray = seen.ray(seen.fromPhoto(mark_->at));
            if (const auto near = nearestOfLines(ray.origin, ray.direction, o, axis(mark_->axis)))
                overlay.dots.push_back({o + axis(mark_->axis) * near->second, AXIS_COLORS[static_cast<std::size_t>(mark_->axis)], Overlay::Dot::Shape::Diamond, 11});
            if (dragging_)
                overlay.tip = {editor_.mouse(), measure()};
        }
    }
}
