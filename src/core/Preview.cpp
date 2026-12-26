// SPDX-License-Identifier: MIT
#include "core/Preview.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/Openings.hpp"

namespace sketch
{
    namespace
    {
        /// Looks along a direction, without perspective, at twice the size of the picture.
        class Canvas
        {
        public:
            Canvas(int size, const Box& box, Vec3 towards) : size_(size * 2), color_(static_cast<std::size_t>(size_) * static_cast<std::size_t>(size_)), depth_(color_.size(), -1e300)
            {
                back_ = normalized(-towards);
                right_ = normalized(cross(Z_AXIS, back_));
                up_ = cross(back_, right_);
                double low[2] = {1e300, 1e300}, high[2] = {-1e300, -1e300};
                for (const Vec3 c : box.corners())
                {
                    const double at[2] = {dot(c, right_), dot(c, up_)};
                    for (int i = 0; i < 2; ++i)
                    {
                        low[i] = std::min(low[i], at[i]);
                        high[i] = std::max(high[i], at[i]);
                    }
                }
                scale_ = size_ * 0.9 / std::max({high[0] - low[0], high[1] - low[1], 1e-6});
                middle_ = {(low[0] + high[0]) / 2, (low[1] + high[1]) / 2};
                bias_ = box.diagonal() * 0.004;
            }

            [[nodiscard]] Vec3 place(Vec3 p) const { return {size_ / 2.0 + (dot(p, right_) - middle_.x) * scale_, size_ / 2.0 - (dot(p, up_) - middle_.y) * scale_, dot(p, back_)}; }
            [[nodiscard]] Vec3 back() const { return back_; }

            void put(int x, int y, Color c)
            {
                Color& to = color_[index(x, y)];
                const double a = c.a / 255.0, under = to.a / 255.0, sum = a + under * (1 - a);
                const auto part = [&](std::uint8_t over, std::uint8_t below) { return static_cast<std::uint8_t>((over * a + below * under * (1 - a)) / std::max(sum, 1e-6)); };
                to = {part(c.r, to.r), part(c.g, to.g), part(c.b, to.b), static_cast<std::uint8_t>(sum * 255)};
            }
            void triangle(Vec3 a, Vec3 b, Vec3 c, Color color)
            {
                a = place(a), b = place(b), c = place(c);
                const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                if (std::abs(area) < 1e-9)
                    return;
                const int x0 = std::max(0, static_cast<int>(std::min({a.x, b.x, c.x}))), x1 = std::min(size_ - 1, static_cast<int>(std::max({a.x, b.x, c.x})) + 1);
                const int y0 = std::max(0, static_cast<int>(std::min({a.y, b.y, c.y}))), y1 = std::min(size_ - 1, static_cast<int>(std::max({a.y, b.y, c.y})) + 1);
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                    {
                        const double px = x + 0.5, py = y + 0.5;
                        const double s = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / area, t = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
                        if (s < 0 || t < 0 || s + t > 1)
                            continue;
                        const double z = a.z + s * (b.z - a.z) + t * (c.z - a.z);
                        double& depth = depth_[index(x, y)];
                        if (z < depth)
                            continue;
                        if (color.a > 200)
                            depth = z;
                        put(x, y, color);
                    }
            }
            void line(Vec3 a, Vec3 b, Color color, double width, bool through = false)
            {
                a = place(a), b = place(b);
                const int steps = std::max(1, static_cast<int>(std::max(std::abs(b.x - a.x), std::abs(b.y - a.y))));
                const int half = static_cast<int>(width);
                for (int i = 0; i <= steps; ++i)
                {
                    const Vec3 p = lerp(a, b, static_cast<double>(i) / steps);
                    for (int dy = 0; dy < half; ++dy)
                        for (int dx = 0; dx < half; ++dx)
                        {
                            const int x = static_cast<int>(p.x) + dx - half / 2, y = static_cast<int>(p.y) + dy - half / 2;
                            if (x >= 0 && y >= 0 && x < size_ && y < size_ && (through || p.z + bias_ >= depth_[index(x, y)]))
                                color_[index(x, y)] = {color.r, color.g, color.b, 255};
                        }
                }
            }
            [[nodiscard]] int size() const { return size_; }
            [[nodiscard]] Image image() const
            {
                Image out{size_ / 2, size_ / 2, {}};
                out.rgba.reserve(color_.size());
                for (int y = 0; y < size_; y += 2)
                    for (int x = 0; x < size_; x += 2)
                    {
                        int sum[4]{};
                        for (const Color c : {color_[index(x, y)], color_[index(x + 1, y)], color_[index(x, y + 1)], color_[index(x + 1, y + 1)]})
                            sum[0] += c.r * c.a, sum[1] += c.g * c.a, sum[2] += c.b * c.a, sum[3] += c.a;
                        for (int i = 0; i < 3; ++i)
                            out.rgba.push_back(static_cast<std::uint8_t>(sum[3] > 0 ? sum[i] / sum[3] : 0));
                        out.rgba.push_back(static_cast<std::uint8_t>(sum[3] / 4));
                    }
                return out;
            }

        private:
            [[nodiscard]] std::size_t index(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(size_) + static_cast<std::size_t>(x); }
            int size_;
            std::vector<Color> color_;
            std::vector<double> depth_;
            Vec3 back_, right_, up_;
            Vec2 middle_;
            double scale_ = 1, bias_ = 0;
        };

        Color lit(Color c, double light)
        {
            const auto part = [&](std::uint8_t v) { return static_cast<std::uint8_t>(std::clamp(v * light, 0.0, 255.0)); };
            return {part(c.r), part(c.g), part(c.b), c.a};
        }
        double lightOn(Vec3 normal) { return 0.66 + 0.36 * std::max(0.0, dot(normal, normalized(Vec3{-0.35, -0.55, 0.85}))); }
        constexpr Vec3 LOOK{-0.62, 0.78, -0.46};
    }

    Image previewOf(const Model& model, Id definition, int size)
    {
        const Transform upright = standing(model.definition(definition).glue);
        Box box;
        if (const Box inner = model.bounds(definition); !inner.isEmpty())
            for (const Vec3 corner : inner.corners())
                box.add(upright.point(corner));
        if (box.isEmpty())
            return {size, size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4)};
        Canvas canvas(size, box, LOOK);
        // What one sees through comes last.
        for (int pass = 0; pass < 3; ++pass)
        {
            const auto visit = [&](const auto& self, Id d, const Transform& at, Id around, int deep) -> void {
                const Definition& one = model.definition(d);
                const auto cut = cutFaces(model, one);
                if (pass != 1)
                    for (const Id f : one.mesh.faces.ids())
                    {
                        const Face& face = one.mesh.faces[f];
                        if (face.look.hidden)
                            continue;
                        const Vec3 normal = at.normal(face.plane.normal);
                        const bool front = dot(normal, canvas.back()) >= 0;
                        const Id own = front ? face.look.front : face.look.back, m = own != NONE ? own : around;
                        const Color shade = model.materials.has(m) ? model.materials[m].color : front ? model.style.front : model.style.back;
                        if ((shade.a > 200) != (pass == 0))
                            continue;
                        const auto open = cut.find(f);
                        const auto corners = open == cut.end() ? one.mesh.triangles(f) : trianglesOf(open->second, face.plane);
                        for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                            canvas.triangle(at.point(corners[i]), at.point(corners[i + 1]), at.point(corners[i + 2]), lit(shade, lightOn(front ? normal : -normal)));
                    }
                else
                    for (const Id e : one.mesh.edges.ids())
                        if (const Edge& edge = one.mesh.edges[e]; !edge.soft && !edge.hidden)
                        {
                            const auto [a, b] = one.mesh.ends(e);
                            canvas.line(at.point(a), at.point(b), {40, 40, 44, 255}, 2);
                        }
                if (deep < 12)
                    for (const Id i : one.instances.ids())
                        if (const Instance& inner = one.instances[i]; !inner.hidden)
                            self(self, inner.definition, at * inner.at, inner.material != NONE ? inner.material : around, deep + 1);
            };
            visit(visit, definition, upright, NONE, 0);
        }
        return canvas.image();
    }

    Image previewOf(const Style& style, int size)
    {
        // A house with a red roof and a drum before it.
        struct Side
        {
            std::vector<Vec3> corners;
            Color color;
            bool round = false;
        };
        std::vector<Side> sides;
        const Color wall{226, 206, 168, 255}, roof{190, 84, 62, 255}, drum{104, 148, 188, 255};
        const auto side = [&](std::vector<Vec3> corners, Color color) { sides.push_back({std::move(corners), color}); };
        side({{0, 0, 0}, {5, 0, 0}, {5, 0, 3}, {0, 0, 3}}, wall);
        side({{5, 0, 0}, {5, 4, 0}, {5, 4, 3}, {5, 2, 5}, {5, 0, 3}}, wall);
        side({{0, 0, 3}, {5, 0, 3}, {5, 2, 5}, {0, 2, 5}}, roof);
        side({{0, 2, 5}, {5, 2, 5}, {5, 4, 3}, {0, 4, 3}}, roof);
        side({{0, 4, 0}, {0, 0, 0}, {0, 0, 3}, {0, 2, 5}, {0, 4, 3}}, wall);
        side({{5, 4, 0}, {0, 4, 0}, {0, 4, 3}, {5, 4, 3}}, wall);
        std::vector<Vec3> top;
        constexpr int ROUND = 20;
        const auto rim = [&](int i, double z) { return Vec3{3.4 + 1.2 * std::cos(2 * std::numbers::pi * i / ROUND), -2.6 + 1.2 * std::sin(2 * std::numbers::pi * i / ROUND), z}; };
        for (int i = 0; i < ROUND; ++i)
        {
            sides.push_back({{rim(i, 0), rim(i + 1, 0), rim(i + 1, 2), rim(i, 2)}, drum, true});
            top.push_back(rim(i, 2));
        }
        side(top, drum);

        Box box;
        box.add(Vec3{-0.7, -3.6, 0});
        box.add(Vec3{5.4, 4, 5});
        Canvas canvas(size, box, LOOK);
        const int all = canvas.size(), horizon = all * 45 / 100;
        for (int y = 0; y < all; ++y)
            for (int x = 0; x < all; ++x)
            {
                canvas.put(x, y, {style.background.r, style.background.g, style.background.b, 255});
                if (y < horizon && style.showSky)
                    canvas.put(x, y, {style.sky.r, style.sky.g, style.sky.b, static_cast<std::uint8_t>(255 - 170 * y / horizon)});
                if (y >= horizon && style.showGround)
                    canvas.put(x, y, {style.ground.r, style.ground.g, style.ground.b, style.ground.a});
            }
        if (style.showAxes)
        {
            canvas.line({-9, 0, 0}, {14, 0, 0}, {214, 40, 40, 255}, 2, true);
            canvas.line({0, -9, 0}, {0, 14, 0}, {30, 150, 50, 255}, 2, true);
        }
        if (style.faces != Style::Faces::Wireframe)
            for (const Side& one : sides)
            {
                const Vec3 normal = normalized(loopNormal(one.corners));
                Color shade = style.faces == Style::Faces::HiddenLine ? style.background : style.faces == Style::Faces::Monochrome ? style.front : one.color;
                const double light = style.faces == Style::Faces::HiddenLine ? 1 : lightOn(normal);
                shade.a = style.xray ? 130 : 255;
                for (std::size_t i = 1; i + 1 < one.corners.size(); ++i)
                    canvas.triangle(one.corners[0], one.corners[i], one.corners[i + 1], lit(shade, light));
            }
        if (!style.edges && style.faces != Style::Faces::Wireframe)
            return canvas.image();
        const double pixels = size / 80.0;
        const auto edge = [&](Vec3 a, Vec3 b, bool outline) {
            Color color = style.edge;
            if (style.edgeColors == Style::EdgeColors::ByAxis)
            {
                const Vec3 way = normalized(b - a);
                color = std::abs(way.x) > 0.99 ? Color{214, 40, 40, 255} : std::abs(way.y) > 0.99 ? Color{30, 150, 50, 255} : std::abs(way.z) > 0.99 ? Color{40, 80, 220, 255} : style.edge;
            }
            if (style.extension)
            {
                const Vec3 more = normalized(b - a) * (style.extensionLength * 0.045);
                a -= more;
                b += more;
            }
            const double width = std::max(1.0, 1.4 * pixels) + (outline && style.profiles ? style.profileWidth * 0.55 * pixels : 0);
            const bool through = style.xray || style.faces == Style::Faces::Wireframe || style.backEdges;
            canvas.line(a, b, color, width, through);
            if (style.jitter)
            {
                const Vec3 off{0.05, -0.06, 0.07};
                canvas.line(a + off, b - off, color, std::max(1.0, pixels), through);
            }
            if (style.endpoints)
                for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}})
                    canvas.line(from, from + normalized(to - from) * (style.endpointLength * 0.04), color, width + 2 * pixels, through);
        };
        for (const Side& one : sides)
            if (!one.round)
                for (std::size_t i = 0; i < one.corners.size(); ++i)
                    if (one.corners.size() <= 5)
                    {
                        const Vec3 a = one.corners[i], b = one.corners[(i + 1) % one.corners.size()];
                        const bool front = (a.y == 0 && a.x == 5 && b.x == 5 && b.y == 0) || (a.z == 3 && b.z == 3 && a.y == 0 && b.y == 0);
                        edge(a, b, !front);
                    }
        // The drum has no corners to go beyond.
        for (int i = 0; i < ROUND; ++i)
            for (const double z : {0.0, 2.0})
                canvas.line(rim(i, z), rim(i + 1, z), style.edge, std::max(1.0, 1.4 * pixels) + (style.profiles ? style.profileWidth * 0.55 * pixels : 0), style.xray || style.faces == Style::Faces::Wireframe);
        return canvas.image();
    }
}
