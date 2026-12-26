// SPDX-License-Identifier: MIT
#include "tools/TextureTool.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sketch
{
    std::array<Vec3, 3> TextureTool::tile() const
    {
        const TexturePins pins = commands::pinsOf(editor_.document, side_);
        const Material& material = editor_.document.model().materials[commands::texturedMaterial(editor_.document, side_)];
        const Vec3 u = (pins.right - pins.origin) * (material.width / 1000), v = (pins.up - pins.origin) * (material.height / 1000);
        if (!dragging_ && known_ != std::tuple{pins, material.width, material.height})
        {
            // It is new here, or a command has laid it in another way: of all tiles the one in the middle of the face has the pins.
            known_ = std::tuple{pins, material.width, material.height};
            const Mesh& mesh = editor_.document.activeContent().mesh;
            const Loop& corners = mesh.faces[side_.face].outer;
            Vec3 middle{};
            for (const Id corner : corners)
                middle += mesh.position(corner) * (1.0 / static_cast<double>(corners.size()));
            const Vec3 p = middle - pins.origin, n = cross(u, v);
            const double area = dot(n, n);
            across_ = area > 0 ? std::floor(dot(cross(p, v), n) / area) : 0;
            upward_ = area > 0 ? std::floor(dot(cross(u, p), n) / area) : 0;
        }
        const Vec3 origin = pins.origin + u * across_ + v * upward_;
        return {editor_.toWorld(origin), editor_.toWorld(origin + u), editor_.toWorld(origin + v)};
    }

    TextureTool::Pin TextureTool::pinAt(Vec2 pixel) const
    {
        const auto corners = tile();
        Pin best = Pin::None;
        double nearest = 12;
        for (const auto& [pin, at] : {std::pair{Pin::Move, corners[0]}, std::pair{Pin::Turn, corners[1]}, std::pair{Pin::Stretch, corners[2]}})
            if (const auto p = editor_.projection().toPixel(at); p && length(*p - pixel) < nearest)
            {
                nearest = length(*p - pixel);
                best = pin;
            }
        return best;
    }

    std::optional<Vec3> TextureTool::place(Vec2 pixel, bool snaps) const
    {
        const Face& face = editor_.document.activeContent().mesh.faces[side_.face];
        const Projection projection = editor_.projection();
        if (snaps)
        {
            std::optional<Vec3> best;
            double nearest = 10;
            const auto look = [&](const Loop& loop) {
                for (const Id v : loop)
                {
                    const Vec3 p = editor_.toWorld(editor_.document.activeContent().mesh.position(v));
                    if (const auto at = projection.toPixel(p); at && length(*at - pixel) < nearest)
                    {
                        nearest = length(*at - pixel);
                        best = p;
                    }
                }
            };
            look(face.outer);
            std::ranges::for_each(face.holes, look);
            if (best)
                return best;
        }
        const Ray ray = projection.ray(pixel);
        const Plane plane = editor_.document.activeTransform().plane(face.plane);
        const double along = dot(ray.direction, plane.normal);
        if (std::abs(along) < 1e-6)
            return std::nullopt;
        const double t = -plane.distance(ray.origin) / along;
        return t > 0 ? std::optional(ray.origin + ray.direction * t) : std::nullopt;
    }

    void TextureTool::move(Vec2 pixel, Modifiers modifiers)
    {
        if (!isThere())
            return;
        if (!dragging_)
        {
            hovered_ = pinAt(pixel);
            return;
        }
        const auto to = place(pixel, pin_ != Pin::None);
        if (!to)
            return;
        if (!std::exchange(moved_, true))
            editor_.document.begin("Position Texture");
        else
            editor_.document.restart();
        auto [origin, right, up] = before_;
        const Vec3 u = right - origin, v = up - origin;
        if (pin_ == Pin::None || pin_ == Pin::Move)
        {
            const Vec3 by = *to - from_;
            origin += by;
            right += by;
            up += by;
        }
        else if (pin_ == Pin::Turn)
        {
            // What takes the lower edge to the mouse, taken for both edges.
            const Vec3 aim = *to - origin;
            if (length(aim) < TOLERANCE)
                return;
            const Vec3 normal = editor_.document.activeTransform().plane(editor_.document.activeContent().mesh.faces[side_.face].plane).normal;
            const Vec3 side = cross(normal, u) * (1 / dot(u, u));
            const double c = dot(aim, u) / dot(u, u), s = dot(aim, side) / dot(side, side) / dot(u, u);
            const double keep = modifiers.shift ? 1 / std::hypot(c, s) : 1;
            const auto turned = [&](Vec3 p) { return (p * c + cross(normal, p) * s) * keep; };
            right = origin + turned(u);
            up = origin + turned(v);
        }
        else
        {
            const Vec3 aim = *to - origin;
            // With Shift only the height changes.
            up = origin + (modifiers.shift ? v * (dot(aim, v) / dot(v, v)) : aim);
        }
        const Material& material = editor_.document.model().materials[commands::texturedMaterial(editor_.document, side_)];
        const Vec3 o = editor_.toLocal(origin), r = editor_.toLocal(right), t = editor_.toLocal(up);
        const Vec3 first = o - (r - o) * across_ - (t - o) * upward_;
        const TexturePins pins{first, first + (r - o) * (1000 / material.width), first + (t - o) * (1000 / material.height)};
        if (length(cross(r - o, t - o)) > 1e-3)
            (void)commands::setPins(editor_.document, side_, pins);
    }

    void TextureTool::down(Vec2 pixel, Modifiers)
    {
        if (!isThere())
            return;
        pin_ = pinAt(pixel);
        const auto side = editor_.sideAt(pixel);
        if (pin_ == Pin::None && side != side_)
        {
            editor_.use(ToolKind::Select); // a click beside it ends it
            return;
        }
        const auto from = place(pixel, false);
        if (!from)
            return;
        before_ = tile();
        from_ = pin_ == Pin::Move ? before_[0] : *from;
        dragging_ = true;
        moved_ = false;
    }

    void TextureTool::up(Vec2, Modifiers)
    {
        dragging_ = false;
        if (isThere() && known_)
            std::get<0>(*known_) = commands::pinsOf(editor_.document, side_); // the pins stay where they were dragged to
        if (std::exchange(moved_, false))
            editor_.document.commit();
    }

    bool TextureTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || (key != Key::Escape && key != Key::Enter))
            return false;
        if (dragging_)
            cancel();
        else
            editor_.use(ToolKind::Select);
        return true;
    }

    void TextureTool::cancel()
    {
        dragging_ = false;
        if (std::exchange(moved_, false))
            editor_.document.abort();
    }

    void TextureTool::refresh()
    {
        if (!isThere() && !dragging_)
            editor_.use(ToolKind::Select);
    }

    std::string TextureTool::status() const
    {
        const Pin pin = dragging_ ? pin_ : hovered_;
        if (pin == Pin::Turn)
            return "Drag to turn and scale the texture. Shift = turn only.";
        if (pin == Pin::Stretch)
            return "Drag to stretch and slant the texture. Shift = stretch only.";
        return "Drag the texture or one of its pins. Right click = more. Enter or a click beside the face = done.";
    }

    void TextureTool::draw(Overlay& overlay) const
    {
        if (!isThere())
            return;
        const auto [origin, right, up] = tile();
        const Vec3 corner = right + up - origin;
        overlay.lines.push_back({origin, right, colors::GREEN, 1.5, false});
        overlay.lines.push_back({origin, up, colors::BLUE, 1.5, false});
        overlay.lines.push_back({right, corner, colors::BLACK, 1, true});
        overlay.lines.push_back({up, corner, colors::BLACK, 1, true});
        const Pin pin = dragging_ ? pin_ : hovered_;
        const auto dot = [&](Pin which, Vec3 at, Color color, Overlay::Dot::Shape shape) { overlay.dots.push_back({at, color, shape, pin == which ? 15.0 : 11.0}); };
        dot(Pin::Move, origin, colors::RED, Overlay::Dot::Shape::Circle);
        dot(Pin::Turn, right, colors::GREEN, Overlay::Dot::Shape::Circle);
        dot(Pin::Stretch, up, colors::BLUE, Overlay::Dot::Shape::Square);
    }
}
