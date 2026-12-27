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

TEST(Math, APlaneThroughANarrowTwistedLoop)
{
    // Its diagonals run beside each other and make a plane that goes between the corners. They are nearly in another one.
    const std::vector<Vec3> sliver{{0, 0, 0.12}, {10, 0, -0.12}, {20, 0.01, 0.12}, {11, 0.04, -0.12}};
    const Plane across = Plane::through((sliver[0] + sliver[1] + sliver[2] + sliver[3]) / 4, loopNormal(sliver)), plane = planeOf(sliver);
    double far = 0;
    for (const Vec3 p : sliver)
    {
        EXPECT_TRUE(plane.contains(p, 4 * TOLERANCE)) << plane.distance(p);
        far = std::max(far, std::abs(across.distance(p)));
    }
    EXPECT_GT(far, 4 * TOLERANCE);
    EXPECT_GE(dot(plane.normal, loopNormal(sliver)), 0) << "the same side is the front";
    const Plane flat = planeOf({{0, 0, 5}, {10, 0, 5}, {10, 10, 5}, {0, 10, 5}});
    EXPECT_NEAR(flat.normal.z, 1, 1e-12);
    EXPECT_NEAR(flat.offset, 5, 1e-12);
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

TEST(Math, OutlinesAroundAPointAreFoundAsByLookingAtAll)
{
    std::vector<std::vector<Vec2>> outlines;
    for (int x = 0; x < 12; ++x)
        for (int y = 0; y < 7; ++y)
            outlines.push_back({{x * 10.0, y * 10.0}, {x * 10.0 + 8, y * 10.0}, {x * 10.0 + 4, y * 10.0 + 9}});
    outlines.push_back({{-50, -50}, {300, -50}, {300, 200}, {-50, 200}}); // around them all
    outlines.push_back({{20, 5}, {90, 5}, {90, 6}, {20, 6}});
    std::vector<const std::vector<Vec2>*> some;
    for (const auto& outline : outlines)
        some.push_back(&outline);
    const OutlineFinder finder(some);
    for (double x = -60; x < 310; x += 3.7)
        for (double y = -60; y < 210; y += 2.9)
        {
            std::vector<std::size_t> all, found;
            for (std::size_t i = 0; i < outlines.size(); ++i)
                if (isInside(outlines[i], {x, y}))
                    all.push_back(i);
            for (const std::size_t i : finder.around({x, y}))
                if (isInside(outlines[i], {x, y}))
                    found.push_back(i);
            ASSERT_EQ(all, found) << x << ", " << y;
        }
    EXPECT_TRUE(OutlineFinder({}).around({0, 0}).empty());
    const std::vector<Vec2> flat{{5, 5}, {5, 5}, {5, 5}};
    EXPECT_EQ(OutlineFinder({&flat}).around({5, 5}).size(), 1U);
}
