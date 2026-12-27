// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>

#include "core/Math.hpp"

namespace sketch
{
    /// Where a texture lies on one side of a face. Points of the face are given by their distances from the origin along the
    /// directions of the PlaneFrame of its plane, in millimetres; places in the texture in millimetres, too.
    struct Placement
    {
        /// The rows of a matrix that takes (u, v, 1) to (x w, y w, w). Without perspective the last one is 0, 0, 1.
        std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};
        /// Whoever takes the texture from here paints others as if a projector threw it from here.
        bool projected = false;

        [[nodiscard]] bool isBent() const { return m[6] != 0 || m[7] != 0; }
        /// x w, y w and w.
        [[nodiscard]] Vec3 raw(Vec2 p) const { return {m[0] * p.x + m[1] * p.y + m[2], m[3] * p.x + m[4] * p.y + m[5], m[6] * p.x + m[7] * p.y + m[8]}; }
        [[nodiscard]] Vec2 at(Vec2 p) const
        {
            const Vec3 r = raw(p);
            return {r.x / r.z, r.y / r.z};
        }
        /// Where a place of the texture is; nothing if it is behind the horizon.
        [[nodiscard]] std::optional<Vec2> whereIs(Vec2 place) const;
        /// One without perspective that is the same at a point and nearly so around it.
        [[nodiscard]] Placement straight(Vec2 p) const;
        /// What it is after another way was gone before. @param images where that way takes (0, 0), (1000, 0) and (0, 1000)
        [[nodiscard]] Placement after(const std::array<Vec2, 3>& images) const;
        /// The same with what the texture lies on moved. @return nothing if nothing is left of it
        [[nodiscard]] std::optional<Placement> movedBy(const std::array<Vec2, 3>& images) const;
        /// Mirrored from left to right.
        [[nodiscard]] Placement mirrored() const;
        /// The one that shows a rectangle of the texture between four points: the beginning of the rectangle, right of it, the
        /// one across, above it. Nothing if they are no corners of a convex figure.
        [[nodiscard]] static std::optional<Placement> between(const std::array<Vec2, 4>& corners, Vec2 low, Vec2 high);
        friend bool operator==(const Placement&, const Placement&) = default;
    };
}
