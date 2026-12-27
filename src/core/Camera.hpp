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
        /// Width by height of a photograph behind the model, or 0. The field of view is that of the photograph then, which
        /// is shown whole, or a part of it larger.
        double aspect = 0;
        double enlarged = 1; ///< how much larger the photograph is than when all of it is seen
        Vec2 moved;          ///< what of it is in the middle of the view: from its own middle, right and up, in its heights
        friend bool operator==(const Camera&, const Camera&) = default;
        /// Whether both see a photograph from the same place, whatever part of it they show.
        [[nodiscard]] bool seesLike(const Camera& other) const;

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
        /// Places on the photograph, from its middle, right and up, in its heights.
        [[nodiscard]] Vec2 toPhoto(Vec2 pixel) const { return {(pixel.x - width_ / 2 + side_) / photo_, (height_ / 2 - pixel.y + lift_) / photo_}; }
        [[nodiscard]] Vec2 fromPhoto(Vec2 place) const { return {place.x * photo_ + width_ / 2 - side_, height_ / 2 + lift_ - place.y * photo_}; }
        /// The height of all of it, in pixels.
        [[nodiscard]] double photoHeight() const { return photo_; }
        /// A camera that shows about the same and knows of no photograph.
        [[nodiscard]] Camera withoutPhoto() const;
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
        double photo_ = 1; ///< the height of the photograph, or of the view if there is none
        Vec3 forward_ = Y_AXIS, right_ = X_AXIS, up_ = Z_AXIS;
        double focal_ = 1; ///< the distance at which a pixel is one millimetre, or pixels per millimetre in a parallel projection
        double side_ = 0, lift_ = 0; ///< pixels from where the view direction goes through, right and up to the middle of the picture
    };
}
