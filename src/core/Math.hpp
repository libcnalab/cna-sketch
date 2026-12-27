// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <vector>

/// Lengths are millimetres in double precision, everywhere. The blue axis (z) points up.
namespace sketch
{
    /// Points nearer to each other than this are one point; a point nearer to a plane or an edge than this is on it.
    inline constexpr double TOLERANCE = 0.01;
    /// Directions whose sine of the angle between them is below this are parallel.
    inline constexpr double PARALLEL = 1e-6;

    struct Vec2
    {
        double x = 0, y = 0;
        friend constexpr Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
        friend constexpr Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
        friend constexpr Vec2 operator*(Vec2 a, double s) { return {a.x * s, a.y * s}; }
        friend constexpr bool operator==(Vec2, Vec2) = default;
    };
    [[nodiscard]] constexpr double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
    [[nodiscard]] constexpr double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
    [[nodiscard]] inline double length(Vec2 a) { return std::hypot(a.x, a.y); }

    struct Vec3
    {
        double x = 0, y = 0, z = 0;
        friend constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
        friend constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
        friend constexpr Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
        friend constexpr Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
        friend constexpr Vec3 operator*(double s, Vec3 a) { return a * s; }
        friend constexpr Vec3 operator/(Vec3 a, double s) { return {a.x / s, a.y / s, a.z / s}; }
        Vec3& operator+=(Vec3 b) { return *this = *this + b; }
        Vec3& operator-=(Vec3 b) { return *this = *this - b; }
        friend constexpr bool operator==(Vec3, Vec3) = default;
    };
    inline constexpr Vec3 X_AXIS{1, 0, 0}, Y_AXIS{0, 1, 0}, Z_AXIS{0, 0, 1};

    [[nodiscard]] constexpr double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    [[nodiscard]] constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    [[nodiscard]] inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
    [[nodiscard]] inline double distance(Vec3 a, Vec3 b) { return length(a - b); }
    /// The zero vector stays zero.
    [[nodiscard]] inline Vec3 normalized(Vec3 a)
    {
        const double l = length(a);
        return l > 0 ? a / l : Vec3{};
    }
    [[nodiscard]] inline bool same(Vec3 a, Vec3 b, double tolerance = TOLERANCE) { return dot(a - b, a - b) <= tolerance * tolerance; }
    [[nodiscard]] inline bool parallel(Vec3 a, Vec3 b, double tolerance = PARALLEL)
    {
        return length(cross(a, b)) <= tolerance * length(a) * length(b);
    }
    [[nodiscard]] constexpr Vec3 lerp(Vec3 a, Vec3 b, double t) { return a + (b - a) * t; }
    /// Some direction at a right angle to @p n, the same for the same n.
    [[nodiscard]] inline Vec3 anyPerpendicular(Vec3 n)
    {
        // Horizontal where that is possible, so that rectangles on walls and textures stand upright.
        if (std::hypot(n.x, n.y) > 1e-9 * length(n))
            return normalized(cross(Z_AXIS, n));
        return n.z >= 0 ? X_AXIS : -X_AXIS;
    }

    struct Ray
    {
        Vec3 origin, direction; ///< the direction has length 1
        [[nodiscard]] Vec3 at(double t) const { return origin + direction * t; }
    };

    /// The points p with normal · p = offset; the normal has length 1.
    struct Plane
    {
        Vec3 normal = Z_AXIS;
        double offset = 0;

        [[nodiscard]] static Plane through(Vec3 point, Vec3 normal)
        {
            const Vec3 n = normalized(normal);
            return {n, dot(n, point)};
        }
        [[nodiscard]] double distance(Vec3 p) const { return dot(normal, p) - offset; }
        [[nodiscard]] bool contains(Vec3 p, double tolerance = TOLERANCE) const { return std::abs(distance(p)) <= tolerance; }
        [[nodiscard]] Vec3 project(Vec3 p) const { return p - normal * distance(p); }
        [[nodiscard]] Plane flipped() const { return {-normal, -offset}; }
        /// How far along the ray, also behind its origin; nothing if the ray runs beside the plane.
        [[nodiscard]] std::optional<double> hit(const Ray& ray) const
        {
            const double slope = dot(normal, ray.direction);
            if (std::abs(slope) < 1e-12)
                return std::nullopt;
            return (offset - dot(normal, ray.origin)) / slope;
        }
        /// Whether both are one plane, whichever way they face, judged at @p at.
        [[nodiscard]] bool coincides(const Plane& other, Vec3 at) const { return parallel(normal, other.normal, 1e-5) && other.contains(at) && contains(at); }
    };

    /// Coordinates in a plane. Counter-clockwise there is counter-clockwise seen from the tip of the normal.
    struct PlaneFrame
    {
        Vec3 origin, u, v;
        explicit PlaneFrame(const Plane& plane) : origin(plane.normal * plane.offset), u(anyPerpendicular(plane.normal)), v(cross(plane.normal, u)) {}
        PlaneFrame(Vec3 from, Vec3 normal, Vec3 along) : origin(from), u(normalized(along)), v(cross(normalized(normal), u)) {}
        [[nodiscard]] Vec2 to2D(Vec3 p) const { return {dot(p - origin, u), dot(p - origin, v)}; }
        [[nodiscard]] Vec3 to3D(Vec2 p) const { return origin + u * p.x + v * p.y; }
    };

    struct Box
    {
        Vec3 low{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
        Vec3 high{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
        [[nodiscard]] bool isEmpty() const { return low.x > high.x; }
        void add(Vec3 p)
        {
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        void add(const Box& other)
        {
            if (other.isEmpty())
                return;
            add(other.low);
            add(other.high);
        }
        [[nodiscard]] Vec3 center() const { return (low + high) * 0.5; }
        [[nodiscard]] Vec3 size() const { return isEmpty() ? Vec3{} : high - low; }
        [[nodiscard]] double diagonal() const { return length(size()); }
        [[nodiscard]] std::array<Vec3, 8> corners() const
        {
            std::array<Vec3, 8> all;
            for (std::size_t i = 0; i < 8; ++i)
                all[i] = {(i & 1) != 0 ? high.x : low.x, (i & 2) != 0 ? high.y : low.y, (i & 4) != 0 ? high.z : low.z};
            return all;
        }
        [[nodiscard]] bool overlaps(const Box& o, double margin = TOLERANCE) const
        {
            return low.x <= o.high.x + margin && o.low.x <= high.x + margin && low.y <= o.high.y + margin && o.low.y <= high.y + margin && low.z <= o.high.z + margin &&
                   o.low.z <= high.z + margin;
        }
        /// Whether the ray passes through the box, made larger by @p margin.
        [[nodiscard]] bool isHit(const Ray& ray, double margin = 0) const;
    };

    /// An affine transformation: p becomes (x, y, z) · p + t, where x, y and z are the images of the axes.
    struct Transform
    {
        Vec3 x = X_AXIS, y = Y_AXIS, z = Z_AXIS, t;

        [[nodiscard]] Vec3 point(Vec3 p) const { return x * p.x + y * p.y + z * p.z + t; }
        [[nodiscard]] Vec3 vector(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
        /// This transformation after @p first.
        [[nodiscard]] Transform operator*(const Transform& first) const { return {vector(first.x), vector(first.y), vector(first.z), point(first.t)}; }
        [[nodiscard]] double determinant() const { return dot(x, cross(y, z)); }
        [[nodiscard]] bool isMirrored() const { return determinant() < 0; }
        /// The identity where there is no inverse.
        [[nodiscard]] Transform inverse() const;
        /// The image of a normal: at a right angle to the image of its plane, length 1.
        [[nodiscard]] Vec3 normal(Vec3 n) const;
        [[nodiscard]] Plane plane(const Plane& p) const { return Plane::through(point(p.normal * p.offset), normal(p.normal)); }
        [[nodiscard]] bool isIdentity() const { return *this == Transform{}; }
        friend bool operator==(const Transform&, const Transform&) = default;

        [[nodiscard]] static Transform translation(Vec3 by) { return {X_AXIS, Y_AXIS, Z_AXIS, by}; }
        [[nodiscard]] static Transform rotation(Vec3 center, Vec3 axis, double radians);
        /// Scales by a factor along each of three directions at right angles to each other.
        [[nodiscard]] static Transform scaling(Vec3 center, Vec3 factors, const std::array<Vec3, 3>& axes = {X_AXIS, Y_AXIS, Z_AXIS});
    };

    /// The same place and directions without scale; mirrored ones stay mirrored.
    [[nodiscard]] Transform rigid(const Transform& t);

    /// Where the infinite lines a + s·u and b + t·v are nearest to each other; nothing for parallel ones.
    [[nodiscard]] std::optional<std::pair<double, double>> nearestOfLines(Vec3 a, Vec3 u, Vec3 b, Vec3 v);
    /// The place on the segment from a to b that is nearest to p, 0 at a and 1 at b.
    [[nodiscard]] double nearestOnSegment(Vec3 a, Vec3 b, Vec3 p);
    [[nodiscard]] double nearestOnSegment(Vec2 a, Vec2 b, Vec2 p);

    /// Twice the signed area; positive for counter-clockwise.
    [[nodiscard]] double doubleArea(const std::vector<Vec2>& loop);
    /// Whether @p p is inside by the even-odd rule. On the border either answer is possible.
    [[nodiscard]] bool isInside(const std::vector<Vec2>& loop, Vec2 p);
    /// Finds quickly which of many outlines may contain a point.
    class OutlineFinder
    {
    public:
        explicit OutlineFinder(const std::vector<const std::vector<Vec2>*>& outlines);
        /// The numbers of the outlines around which a rectangle contains the point, in their order.
        [[nodiscard]] std::vector<std::size_t> around(Vec2 p) const;

    private:
        struct Bounds
        {
            Vec2 min, max;
        };
        [[nodiscard]] std::size_t column(double x) const;
        [[nodiscard]] std::size_t line(double y) const;
        std::vector<Bounds> bounds_;
        Bounds all_{};
        std::size_t side_ = 1;                       ///< of the grid that lies over all of them
        std::vector<std::vector<std::size_t>> grid_; ///< what touches each of its squares
    };
    /// Newell's normal, of the length of twice the area; good for loops that are not quite flat.
    [[nodiscard]] Vec3 loopNormal(const std::vector<Vec3>& loop);
    /// The plane of a loop. If that of its normal misses corners, which happens to narrow twisted ones, the one they are nearest to.
    [[nodiscard]] Plane planeOf(const std::vector<Vec3>& loop);
    /// A point well inside a polygon with holes: not on the border and not next to it.
    [[nodiscard]] std::optional<Vec2> pointInside(const std::vector<Vec2>& outer, const std::vector<std::vector<Vec2>>& holes);
    /// Triangles as indices into the points of @p outer followed by those of the holes, counter-clockwise if the outer loop is.
    [[nodiscard]] std::vector<int> triangulate(const std::vector<Vec2>& outer, const std::vector<std::vector<Vec2>>& holes);
}
