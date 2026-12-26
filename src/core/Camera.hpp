// SPDX-License-Identifier: MIT
#pragma once

#include "core/Math.hpp"

namespace sketch
{
    /// Where the model is seen from. Pixels count from the upper left corner of the view.
    struct Camera
    {
        Vec3 eye{-5000, -8000, 5000}, target, up = Z_AXIS;
        bool perspective = true;
        double fieldOfView = 35; ///< in degrees, from the top to the bottom of the view
        double height = 5000;    ///< of what a parallel projection shows, in millimetres
        /// Upright lines stay upright: the view direction is level, and the picture is moved up or down instead.
        bool twoPoint = false;
        double shift = 0; ///< how far the middle of the picture is above the horizon then, in heights of the picture
        friend bool operator==(const Camera&, const Camera&) = default;

        /// The same view with upright lines, or the one it comes nearest to. Not from straight above or below.
        [[nodiscard]] std::optional<Camera> withTwoPoints() const;
        /// The same view with a view direction that goes through the middle of the picture.
        [[nodiscard]] Camera withThreePoints() const;

        [[nodiscard]] Vec3 forward() const { return normalized(target - eye); }
        [[nodiscard]] Vec3 right() const;
        [[nodiscard]] Vec3 upward() const { return cross(right(), forward()); }
    };

    /// A view on the way from one to another, @p part from 0 to 1. A perspective and a parallel view meet at the end.
    [[nodiscard]] Camera between(const Camera& a, const Camera& b, double part);

    /// A camera with the size of the view: from the model to pixels and back.
    class Projection
    {
    public:
        Projection() = default;
        Projection(const Camera& camera, double width, double height);

        [[nodiscard]] const Camera& camera() const { return camera_; }
        [[nodiscard]] double width() const { return width_; }
        [[nodiscard]] double height() const { return height_; }
        /// The line of sight through a pixel.
        [[nodiscard]] Ray ray(Vec2 pixel) const;
        /// Nothing for points beside or behind the eye.
        [[nodiscard]] std::optional<Vec2> toPixel(Vec3 p) const;
        /// Distance from the eye along the view direction.
        [[nodiscard]] double depth(Vec3 p) const { return dot(p - camera_.eye, forward_); }
        /// How large a pixel is at a point of the model, in millimetres.
        [[nodiscard]] double pixelSize(Vec3 at) const;
        /// Cuts off the part of a segment that is beside or behind the eye. False if nothing is left.
        [[nodiscard]] bool clip(Vec3& a, Vec3& b) const;
        /// Row by row for row vectors as XNA has them, depth from 0 to 1 between the two distances from the eye.
        [[nodiscard]] std::array<double, 16> viewMatrix() const;
        [[nodiscard]] std::array<double, 16> projectionMatrix(double nearest, double farthest) const;

    private:
        Camera camera_;
        double width_ = 1, height_ = 1;
        Vec3 forward_ = Y_AXIS, right_ = X_AXIS, up_ = Z_AXIS;
        double focal_ = 1; ///< the distance at which a pixel is one millimetre, or pixels per millimetre in a parallel projection
        double lift_ = 0;  ///< pixels from the horizon up to the middle of the picture, with two points
    };
}
