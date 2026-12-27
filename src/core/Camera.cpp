// SPDX-License-Identifier: MIT
#include "core/Camera.hpp"

#include <algorithm>
#include <cmath>

namespace sketch
{
    Vec3 Camera::right() const
    {
        const Vec3 side = cross(forward(), up);
        return length(side) > 1e-9 ? normalized(side) : X_AXIS;
    }

    std::optional<Camera> Camera::withTwoPoints() const
    {
        const Vec3 f = forward();
        if (twoPoint)
            return *this;
        const double level = std::hypot(f.x, f.y);
        if (level < 0.2)
            return std::nullopt;
        Camera next = *this;
        next.perspective = next.twoPoint = true;
        next.up = Z_AXIS;
        next.target = eye + Vec3{f.x, f.y, 0} * (std::max(1.0, distance(eye, target)) / level);
        next.shift = f.z / level / (2 * std::tan(fieldOfView * std::numbers::pi / 360));
        return next;
    }

    Camera Camera::withThreePoints() const
    {
        if (!twoPoint)
            return *this;
        Camera next = *this;
        next.twoPoint = false;
        next.shift = 0;
        const Vec3 way = forward() + upward() * (shift * 2 * std::tan(fieldOfView * std::numbers::pi / 360));
        next.target = eye + normalized(way) * std::max(1.0, distance(eye, target));
        return next;
    }

    Camera between(const Camera& a, const Camera& b, double part)
    {
        if (part <= 0)
            return a;
        if (part >= 1)
            return b;
        // The place looked at moves straight on, and the eye turns around it: a straight way would lead through the model.
        const auto mixed = [&](double x, double y) { return x + (y - x) * part; };
        const auto turned = [&](Vec3 u, Vec3 v) {
            const double angle = std::acos(std::clamp(dot(u, v), -1.0, 1.0));
            if (angle < 1e-6)
                return v;
            const Vec3 axis = cross(u, v);
            const Vec3 around = length(axis) > 1e-6 ? normalized(axis) : normalized(cross(u, std::abs(u.z) < 0.9 ? Z_AXIS : X_AXIS));
            return Transform::rotation({}, around, angle * part).vector(u);
        };
        Camera result = b;
        const double near = distance(a.eye, a.target), far = distance(b.eye, b.target);
        result.target = a.target + (b.target - a.target) * part;
        Vec3 forward, up;
        const auto isLevel = [](const Camera& camera) { return std::abs(camera.right().z) < 1e-6 && camera.upward().z > -1e-6; };
        if (isLevel(a) && isLevel(b))
        {
            // Around and up or down, each by itself: the horizon does not tilt on the way.
            const Vec3 side = a.right(), other = b.right();
            const double around = std::atan2(cross(side, other).z, dot(side, other)) * part;
            const double rise = mixed(std::asin(std::clamp(a.forward().z, -1.0, 1.0)), std::asin(std::clamp(b.forward().z, -1.0, 1.0)));
            const Vec3 heading = cross(Z_AXIS, Transform::rotation({}, Z_AXIS, around).vector(side));
            forward = heading * std::cos(rise) + Z_AXIS * std::sin(rise);
            up = Z_AXIS * std::cos(rise) - heading * std::sin(rise);
        }
        else
        {
            forward = turned(a.forward(), b.forward());
            up = turned(a.upward(), b.upward());
        }
        result.eye = result.target - forward * (near > 0 && far > 0 ? near * std::pow(far / near, part) : mixed(near, far));
        result.up = std::abs(dot(up, forward)) < 0.999 ? up : b.up;
        result.fieldOfView = mixed(a.fieldOfView, b.fieldOfView);
        result.height = mixed(a.height, b.height);
        result.shift = mixed(a.shift, b.shift);
        result.twoPoint = a.twoPoint || b.twoPoint;
        return result;
    }

    Projection::Projection(const Camera& camera, double width, double height)
        : camera_(camera), width_(std::max(1.0, width)), height_(std::max(1.0, height)), forward_(camera.forward()), right_(camera.right()), up_(camera.upward()),
          focal_(camera.perspective ? height_ / 2 / std::tan(camera.fieldOfView * std::numbers::pi / 360) : height_ / std::max(1e-6, camera.height)), lift_(camera.perspective && camera.twoPoint ? camera.shift * height_ : 0)
    {
        photo_ = height_;
        if (!camera.perspective || !(camera.aspect > 0))
            return;
        photo_ = std::min(height_, width_ / camera.aspect) * camera.enlarged;
        focal_ *= photo_ / height_;
        side_ = camera.moved.x * photo_;
        lift_ += camera.moved.y * photo_;
    }

    bool Camera::seesLike(const Camera& other) const
    {
        return perspective == other.perspective && twoPoint == other.twoPoint && std::abs(aspect - other.aspect) < 1e-6 && std::abs(fieldOfView - other.fieldOfView) < 1e-6 && distance(eye, other.eye) < 1e-3 &&
               distance(forward(), other.forward()) < 1e-7 && distance(upward(), other.upward()) < 1e-7;
    }

    Camera Projection::withoutPhoto() const
    {
        if (!(camera_.aspect > 0))
            return camera_;
        Camera next = camera_;
        const Vec3 way = ray({width_ / 2, height_ / 2}).direction;
        next.target = next.eye + way * std::max(1.0, distance(camera_.eye, camera_.target));
        next.fieldOfView = std::clamp(2 * std::atan(height_ / 2 / focal_ * dot(way, forward_)) * 180 / std::numbers::pi, 1.0, 120.0);
        next.aspect = 0;
        next.enlarged = 1;
        next.moved = {};
        return next;
    }

    Ray Projection::ray(Vec2 pixel) const
    {
        const double x = pixel.x - width_ / 2 + side_, y = height_ / 2 - pixel.y + lift_;
        if (camera_.perspective)
            return {camera_.eye, normalized(forward_ * focal_ + right_ * x + up_ * y)};
        return {camera_.eye + right_ * (x / focal_) + up_ * (y / focal_), forward_};
    }

    std::optional<Vec2> Projection::toPixel(Vec3 p) const
    {
        const Vec3 d = p - camera_.eye;
        double scale = focal_;
        if (camera_.perspective)
        {
            const double z = dot(d, forward_);
            if (z <= 1e-6)
                return std::nullopt;
            scale /= z;
        }
        return Vec2{width_ / 2 - side_ + dot(d, right_) * scale, height_ / 2 + lift_ - dot(d, up_) * scale};
    }

    double Projection::pixelSize(Vec3 at) const { return camera_.perspective ? std::max(1e-9, std::abs(depth(at))) / focal_ : 1 / focal_; }

    bool Projection::clip(Vec3& a, Vec3& b) const
    {
        if (!camera_.perspective)
            return true;
        constexpr double nearest = 1e-3;
        const double da = depth(a), db = depth(b);
        if (da < nearest && db < nearest)
            return false;
        if (da < nearest)
            a = lerp(a, b, (nearest - da) / (db - da));
        else if (db < nearest)
            b = lerp(b, a, (nearest - db) / (da - db));
        return true;
    }

    std::array<double, 16> Projection::viewMatrix() const
    {
        const Vec3 r = right_, u = up_, b = -forward_, e = camera_.eye;
        return {r.x, u.x, b.x, 0, r.y, u.y, b.y, 0, r.z, u.z, b.z, 0, -dot(r, e), -dot(u, e), -dot(b, e), 1};
    }

    std::array<double, 16> Projection::projectionMatrix(double nearest, double farthest) const
    {
        const double sx = 2 * focal_ / width_, sy = 2 * focal_ / height_, range = 1 / (nearest - farthest);
        if (camera_.perspective)
            return {sx, 0, 0, 0, 0, sy, 0, 0, 2 * side_ / width_, 2 * lift_ / height_, farthest * range, -1, 0, 0, nearest * farthest * range, 0};
        return {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, range, 0, 0, 0, nearest * range, 1};
    }
}
