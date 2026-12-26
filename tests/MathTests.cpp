// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <random>

#include "core/Math.hpp"

using namespace sketch;

namespace
{
    double areaOf(const std::vector<Vec2>& points, const std::vector<int>& triangles)
    {
        double sum = 0;
        for (std::size_t i = 0; i + 2 < triangles.size(); i += 3)
        {
            const auto at = [&](std::size_t k) { return points[static_cast<std::size_t>(triangles[i + k])]; };
            const double part = cross(at(1) - at(0), at(2) - at(0)) / 2;
            EXPECT_GT(part, 0);
            sum += part;
        }
        return sum;
    }
}

TEST(Math, TriangulatesWithHoles)
{
    const std::vector<Vec2> outer{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    const std::vector<std::vector<Vec2>> holes{{{2, 2}, {4, 2}, {4, 4}, {2, 4}}, {{6, 6}, {8, 6}, {8, 8}, {6, 8}}, {{2, 6}, {4, 6}, {4, 8}, {2, 8}}};
    std::vector<Vec2> all = outer;
    for (const auto& h : holes)
        all.insert(all.end(), h.begin(), h.end());
    EXPECT_NEAR(areaOf(all, triangulate(outer, holes)), 100 - 12, 1e-9);
}

TEST(Math, TriangulatesStarsAndPointsOnStraightSides)
{
    const std::vector<Vec2> square{{0, 0}, {5, 0}, {10, 0}, {10, 5}, {10, 10}, {5, 10}, {0, 10}, {0, 5}};
    EXPECT_NEAR(areaOf(square, triangulate(square, {})), 100, 1e-9);
    std::mt19937 random(7);
    std::uniform_real_distribution<double> radius(1, 10);
    for (int round = 0; round < 200; ++round)
    {
        std::vector<Vec2> star;
        const int n = 5 + round % 60;
        for (int i = 0; i < n; ++i)
        {
            const double a = 2 * std::numbers::pi * i / n, r = radius(random);
            star.push_back({r * std::cos(a), r * std::sin(a)});
        }
        EXPECT_NEAR(areaOf(star, triangulate(star, {})), doubleArea(star) / 2, 1e-9) << round;
        const auto inside = pointInside(star, {});
        ASSERT_TRUE(inside);
        EXPECT_TRUE(isInside(star, *inside));
    }
}

TEST(Math, TransformsAndTheirInverse)
{
    const Transform t = Transform::translation({1, 2, 3}) * Transform::rotation({4, 0, 0}, {1, 1, 0}, 0.7) * Transform::scaling({}, {2, 3, -1});
    const Vec3 p{3, -5, 8};
    EXPECT_LT(distance(t.inverse().point(t.point(p)), p), 1e-9);
    EXPECT_TRUE(t.isMirrored());
    const Transform quarter = Transform::rotation({1, 0, 0}, Z_AXIS, std::numbers::pi / 2);
    EXPECT_LT(distance(quarter.point({2, 0, 0}), {1, 1, 0}), 1e-12);
    const Plane plane = Plane::through({1, 2, 3}, {1, 2, 3}), image = t.plane(plane);
    EXPECT_TRUE(image.contains(t.point({1, 2, 3}), 1e-9));
    EXPECT_TRUE(image.contains(t.point(Vec3{1, 2, 3} + cross(plane.normal, X_AXIS) * 5), 1e-9));
}

TEST(Math, NearestOfLines)
{
    const auto near = nearestOfLines({0, 0, 0}, X_AXIS, {5, 5, 1}, Y_AXIS);
    ASSERT_TRUE(near);
    EXPECT_NEAR(near->first, 5, 1e-12);
    EXPECT_NEAR(near->second, -5, 1e-12);
    EXPECT_FALSE(nearestOfLines({}, X_AXIS, {0, 1, 0}, X_AXIS));
}
