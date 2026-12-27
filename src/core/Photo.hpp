// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string>

#include "core/Camera.hpp"
#include "core/Placement.hpp"

namespace sketch
{
    /// A photograph behind the model, with what the user has shown on it: lines that run along the red axis and lines that
    /// run along the green one. They say from where it was taken. Places on it are given from its middle, to the right and
    /// up, in heights of the photograph.
    struct PhotoMatch
    {
        using Line = std::array<Vec2, 2>;
        std::string texture;               ///< a name in Model::textures
        double aspect = 1.5;               ///< its width in heights
        std::array<Line, 2> red{}, green{}; ///< two each
        Vec2 origin{0, -0.25};             ///< where the origin of the axes is
        double distance = 8000;            ///< of the origin from the eye, in millimetres: this is the scale
        double spacing = 1000;             ///< of the lines of the grid, in millimetres
        bool grid = true;
        bool turned = false; ///< the green axis runs towards the viewer, not away
        int cover = 100; ///< how much of it lies over the faces of the model, 0 to 100
        friend bool operator==(const PhotoMatch&, const PhotoMatch&) = default;

        /// With lines that wait for the user.
        [[nodiscard]] static PhotoMatch fresh(const std::string& texture, double aspect);
        /// The camera that sees the axes as the lines say; nothing if no camera can.
        [[nodiscard]] std::optional<Camera> camera(const Transform& axes) const;
        /// Where the two green or the two red lines meet, on or beside the photograph; nothing if they hardly do.
        [[nodiscard]] std::optional<Vec2> vanishing(bool ofGreen) const;
        /// Lets them meet elsewhere: the end of each line that is farther from there stays.
        void moveVanishing(bool ofGreen, Vec2 to);
        /// Turns the axes, and the model with them, by a right angle about the blue one; to the right is counter-clockwise from above.
        void turn(bool right);
    };

    /// How the photograph that a camera shows lies on a plane as if it was thrown there from the eye, for a texture of
    /// aspect · 1000 by 1000 millimetres. @param place of the plane in the model, @param at a point of the plane before the eye
    [[nodiscard]] Placement thrownFrom(const Camera& camera, const Plane& plane, const Transform& place, Vec3 at);
}
