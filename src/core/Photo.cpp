// SPDX-License-Identifier: MIT
#include "core/Photo.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sketch
{
    namespace
    {
        /// Where two lines meet: x and y times the last number, which is 0 when they never do.
        Vec3 meeting(const std::array<PhotoMatch::Line, 2>& lines)
        {
            const auto through = [](const PhotoMatch::Line& l) { return normalized(cross(Vec3{l[0].x, l[0].y, 1}, Vec3{l[1].x, l[1].y, 1})); };
            return cross(through(lines[0]), through(lines[1]));
        }
    }

    PhotoMatch PhotoMatch::fresh(const std::string& texture, double aspect)
    {
        PhotoMatch m;
        m.texture = texture;
        m.aspect = aspect;
        m.red = {Line{Vec2{-0.4, 0.13}, Vec2{-0.07, 0.19}}, Line{Vec2{-0.4, -0.13}, Vec2{-0.07, -0.19}}};
        m.green = {Line{Vec2{0.07, 0.19}, Vec2{0.4, 0.13}}, Line{Vec2{0.07, -0.19}, Vec2{0.4, -0.13}}};
        return m;
    }

    std::optional<Camera> PhotoMatch::camera(const Transform& axes) const
    {
        const Vec3 r = meeting(red), g = meeting(green);
        if (length(r) < 1e-9 || length(g) < 1e-9)
            return std::nullopt; // the two are one line
        // The directions to the two places are at a right angle, which only one distance of the picture from the eye allows.
        const auto isFar = [](Vec3 p) { return std::abs(p.z) * 10 < std::hypot(p.x, p.y); };
        const double square = -(r.x * g.x + r.y * g.y) / (r.z * g.z);
        constexpr double SHORTEST = 0.3, LONGEST = 20; // in heights of the picture
        double f = 1 / (2 * std::tan(17.5 * std::numbers::pi / 180));
        if (square > SHORTEST * SHORTEST && square < LONGEST * LONGEST)
            f = std::sqrt(square);
        else if (!isFar(r) && !isFar(g))
            return std::nullopt;
        // Seen from the camera: right, up and back.
        const auto towards = [&](Vec3 p) { return normalized(Vec3{p.x, p.y, -f * p.z}) * (p.z < 0 || (p.z == 0 && p.x < 0) ? -1.0 : 1.0); };
        Vec3 x = towards(r), y = towards(g);
        if (isFar(r) || !isFar(g))
            x = normalized(x - y * dot(x, y));
        else
            y = normalized(y - x * dot(x, y));
        if (length(x) < 0.5 || length(y) < 0.5)
            return std::nullopt; // both run the same way
        // Green runs away from the viewer; red as it has to so that blue is up.
        Vec3 z = cross(x, y);
        if (z.y < 0)
        {
            x = -x;
            z = -z;
        }
        if (turned)
        {
            x = -x;
            y = -y;
        }
        const Vec3 right{x.x, y.x, z.x}, up{x.y, y.y, z.y}, back{x.z, y.z, z.z};
        const Vec3 eye = -normalized(right * origin.x + up * origin.y - back * f) * distance;
        Camera camera;
        camera.eye = axes.point(eye);
        camera.target = axes.point(eye - back * distance);
        camera.up = axes.vector(up);
        camera.fieldOfView = 2 * std::atan(0.5 / f) * 180 / std::numbers::pi;
        camera.aspect = aspect;
        return camera;
    }

    std::optional<Vec2> PhotoMatch::vanishing(bool ofGreen) const
    {
        constexpr double FARTHEST = 50; // in heights of the picture
        const Vec3 p = meeting(ofGreen ? green : red);
        if (length(p) < 1e-9 || std::hypot(p.x, p.y) >= FARTHEST * std::abs(p.z))
            return std::nullopt;
        return Vec2{p.x / p.z, p.y / p.z};
    }

    void PhotoMatch::moveVanishing(bool ofGreen, Vec2 to)
    {
        const auto from = vanishing(ofGreen);
        if (!from)
            return;
        for (Line& line : ofGreen ? green : red)
        {
            const bool first = length(line[0] - *from) > length(line[1] - *from);
            const Vec2 stays = line[first ? 0 : 1], way = to - stays;
            Vec2& goes = line[first ? 1 : 0];
            if (length(way) > 1e-6)
                goes = stays + way * (length(goes - stays) / length(way));
        }
    }

    void PhotoMatch::turn(bool right)
    {
        const auto before = camera({});
        std::swap(red, green);
        if (!before)
            return;
        // The viewer goes around the axes the other way.
        const Vec3 f = before->forward(), wanted = right ? Vec3{f.y, -f.x, f.z} : Vec3{-f.y, f.x, f.z};
        if (const auto now = camera({}); now && dot(now->forward() - Vec3{0, 0, f.z}, wanted - Vec3{0, 0, f.z}) < 0)
            turned = !turned;
    }

    Placement thrownFrom(const Camera& camera, const Plane& plane, const Transform& place, Vec3 at)
    {
        const PlaneFrame frame(plane);
        const Vec3 forward = camera.forward(), right = camera.right(), up = camera.upward();
        const double f = 0.5 / std::tan(camera.fieldOfView * std::numbers::pi / 360);
        const Vec3 parts[] = {place.vector(frame.u), place.vector(frame.v), place.point(frame.origin) - camera.eye};
        const double scale = 1 / dot(place.point(at) - camera.eye, forward);
        Placement thrown;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const double w = dot(parts[i], forward) * scale;
            thrown.m[i] = 1000 * (f * dot(parts[i], right) * scale + camera.aspect / 2 * w);
            thrown.m[3 + i] = 1000 * (f * dot(parts[i], up) * scale + 0.5 * w);
            thrown.m[6 + i] = w;
        }
        return thrown;
    }
}
