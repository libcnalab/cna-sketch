// SPDX-License-Identifier: MIT
// The components that come with the program. Each is made of a few bodies, every one a group of its own.
#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

#include "core/Library.hpp"

#include "core/Commands.hpp"
#include "core/Openings.hpp"

namespace sketch::library
{
    namespace
    {
        constexpr double PI = std::numbers::pi;

        class Maker
        {
        public:
            Maker(const char* name, const char* description)
            {
                model_.title = name;
                model_.description = description;
                root_.kind = Definition::Kind::Model;
            }
            Maker& paint(const char* material)
            {
                material_ = model_.findMaterial(material);
                if (material_ != NONE)
                    return *this;
                const auto& all = materials();
                const auto at = std::ranges::find_if(all, [&](const Entry& entry) { return entry.material.name == material; });
                if (at == all.end())
                    return *this;
                if (!at->material.texture.empty())
                    model_.textures[at->material.texture] = std::make_shared<const Bytes>(pictureOf(at->material));
                material_ = model_.materials.add(at->material);
                return *this;
            }

            /// A body of revolution or a prism: rings of corners, one over the other. A ring of radius 0 is a point.
            /// @param soft whether the corners between the sides are to be seen
            Id rings(const std::vector<std::pair<double, double>>& profile, int sides, bool soft, double turn = 0)
            {
                Mesh mesh;
                std::vector<std::vector<Id>> loops;
                for (const auto& [radius, z] : profile)
                {
                    auto& loop = loops.emplace_back();
                    if (radius < TOLERANCE)
                        loop.push_back(mesh.addVertex({0, 0, z}));
                    else
                        for (int i = 0; i < sides; ++i)
                        {
                            const double a = turn + 2 * PI * i / sides;
                            loop.push_back(mesh.addVertex({radius * std::cos(a), radius * std::sin(a), z}));
                        }
                }
                const auto at = [&](std::size_t ring, int i) { return loops[ring][static_cast<std::size_t>(i % static_cast<int>(loops[ring].size()))]; };
                for (std::size_t r = 0; r + 1 < loops.size(); ++r)
                    for (int i = 0; i < sides; ++i)
                    {
                        Loop loop{at(r, i)};
                        for (const Id v : {at(r, i + 1), at(r + 1, i + 1), at(r + 1, i)})
                            if (std::ranges::find(loop, v) == loop.end())
                                loop.push_back(v);
                        face(mesh, loop);
                    }
                if (loops.front().size() > 1)
                    face(mesh, Loop(loops.front().rbegin(), loops.front().rend()));
                if (loops.back().size() > 1)
                    face(mesh, loops.back());
                if (soft)
                    for (const Id e : mesh.edges.ids())
                    {
                        Edge& edge = mesh.edges[e];
                        const double a = mesh.position(edge.a).z, b = mesh.position(edge.b).z;
                        const bool rim = std::abs(a - b) < TOLERANCE && (std::abs(a - profile.front().second) < TOLERANCE || std::abs(a - profile.back().second) < TOLERANCE) && loops.front().size() > 1 && loops.back().size() > 1;
                        edge.soft = edge.smooth = !rim;
                    }
                return define(std::move(mesh));
            }
            /// A flat outline in the plane of y and z (seen from the right), made as wide as @p width along x.
            Id outline(const std::vector<Vec2>& points, double width)
            {
                Mesh mesh;
                Loop near, far;
                for (const Vec2 p : points)
                {
                    near.push_back(mesh.addVertex({0, p.x, p.y}));
                    far.push_back(mesh.addVertex({width, p.x, p.y}));
                }
                face(mesh, far);
                face(mesh, Loop(near.rbegin(), near.rend()));
                for (std::size_t i = 0; i < points.size(); ++i)
                {
                    const std::size_t k = (i + 1) % points.size();
                    face(mesh, {near[i], near[k], far[k], far[i]});
                }
                return define(std::move(mesh));
            }
            /// A step around a pole: from one radius to another, over an angle in degrees.
            Id wedge(double inner, double outer, double degrees, double thick)
            {
                Mesh mesh;
                Loop low, high;
                const double a = degrees * PI / 180;
                for (const Vec2 p : {Vec2{inner, 0}, Vec2{outer, 0}, Vec2{outer * std::cos(a), outer * std::sin(a)}, Vec2{inner * std::cos(a), inner * std::sin(a)}})
                {
                    low.push_back(mesh.addVertex({p.x, p.y, 0}));
                    high.push_back(mesh.addVertex({p.x, p.y, thick}));
                }
                face(mesh, high);
                face(mesh, Loop(low.rbegin(), low.rend()));
                for (std::size_t i = 0; i < 4; ++i)
                    face(mesh, {low[i], low[(i + 1) % 4], high[(i + 1) % 4], high[i]});
                return define(std::move(mesh));
            }
            Id cuboid(double w, double d, double h) { return outline({{0, 0}, {d, 0}, {d, h}, {0, h}}, w); }

            Maker& box(Vec3 at, double w, double d, double h) { return put(cuboid(w, d, h), at); }
            Maker& set(Id definition, const Transform& at)
            {
                Instance instance;
                instance.definition = definition;
                instance.at = at;
                root_.instances.add(std::move(instance));
                return *this;
            }
            Maker& put(Id definition, Vec3 at) { return set(definition, Transform::translation(at)); }
            /// The same body at several places, each a component's instance of one definition.
            Maker& each(Id definition, std::initializer_list<Vec3> places)
            {
                for (const Vec3 at : places)
                    put(definition, at);
                return *this;
            }
            /// Made to be put into a wall, of which it opens the rectangle from the origin: red is to the right, green
            /// is up, and blue points out of the wall. What was put here so far stood with its front to the green axis.
            Maker& opening(double w, double h)
            {
                root_.glue = Definition::Glue::Vertical;
                root_.cutsOpening = true;
                const Transform turn = standing(root_.glue).inverse();
                for (const Id i : root_.instances.ids())
                    root_.instances[i].at = turn * root_.instances[i].at;
                root_.mesh.addPath({{0, 0, 0}, {w, 0, 0}, {w, h, 0}, {0, h, 0}}, true);
                for (const Id f : root_.mesh.faces.ids().list())
                    root_.mesh.removeFace(f);
                for (const Id e : root_.mesh.edges.ids())
                    root_.mesh.edges[e].hidden = true;
                return *this;
            }
            /// Always turned to the viewer.
            Maker& flat() { return root_.facesCamera = true, *this; }
            [[nodiscard]] Model done()
            {
                root_.name = model_.title;
                root_.description = model_.description;
                model_.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root_));
                return std::move(model_);
            }
            /// A flat figure in the plane of x and z.
            Id figure(const std::vector<Vec2>& points)
            {
                Mesh mesh;
                Loop loop;
                for (const Vec2 p : points)
                    loop.push_back(mesh.addVertex({p.x, 0, p.y}));
                face(mesh, loop);
                for (const Id f : mesh.faces.ids())
                    mesh.faces[f].look.back = material_;
                return define(std::move(mesh));
            }

        private:
            void face(Mesh& mesh, Loop loop) const
            {
                FaceLook look;
                look.front = material_;
                (void)mesh.addFace(std::move(loop), {}, look);
            }
            Id define(Mesh mesh)
            {
                Definition d;
                d.kind = Definition::Kind::Group;
                d.mesh = std::move(mesh);
                return model_.definitions.add(std::make_shared<const Definition>(std::move(d)));
            }
            Model model_;
            Definition root_;
            Id material_ = NONE;
        };

        Transform turned(Vec3 at, double degrees, Vec3 axis = Z_AXIS) { return Transform::translation(at) * Transform::rotation({}, axis, degrees * PI / 180); }

        void frame(Maker& m, double x, double y, double z, double w, double h, double thick, double depth)
        {
            m.box({x, y, z}, thick, depth, h).box({x + w - thick, y, z}, thick, depth, h).box({x + thick, y, z}, w - 2 * thick, depth, thick).box({x + thick, y, z + h - thick}, w - 2 * thick, depth, thick);
        }
        Model door(bool twice)
        {
            const double w = twice ? 1600 : 900;
            Maker m(twice ? "Double Door" : "Door", twice ? "1600 x 2100 mm, with glass" : "900 x 2100 mm");
            m.paint("White").box({0, 0, 0}, 60, 100, 2100).box({w - 60, 0, 0}, 60, 100, 2100).box({60, 0, 2040}, w - 120, 100, 60);
            for (int i = 0; i < (twice ? 2 : 1); ++i)
            {
                const double leaf = twice ? (w - 120) / 2 - 2 : w - 120, x = 60 + i * (leaf + 4);
                if (twice)
                {
                    m.paint("Oak Boards").box({x, 30, 10}, 110, 45, 2028).box({x + leaf - 110, 30, 10}, 110, 45, 2028).box({x + 110, 30, 10}, leaf - 220, 45, 300).box({x + 110, 30, 1928}, leaf - 220, 45, 110);
                    m.paint("Blue Glass").box({x + 110, 48, 310}, leaf - 220, 8, 1618);
                }
                else
                {
                    m.paint("Oak Boards").box({x, 30, 10}, leaf, 45, 2028);
                    for (const double z : {200.0, 1150.0})
                        m.box({x + 120, 22, z}, leaf - 240, 7, z < 500 ? 750 : 700);
                }
                m.paint("Brushed Steel").box({x + (twice && i == 1 ? 35 : leaf - 155), 0, 1030}, 120, 14, 18).box({x + (twice && i == 1 ? 35 : leaf - 55), 14, 1030}, 18, 15, 18);
            }
            return m.opening(w, 2100).done();
        }
        Model window(int across, int down, double w, double h, const char* name, const char* description)
        {
            Maker m(name, description);
            m.paint("White");
            frame(m, 0, 0, 0, w, h, 60, 90);
            const double cw = (w - 120) / across, ch = (h - 120) / down;
            for (int i = 0; i < across; ++i)
                for (int k = 0; k < down; ++k)
                {
                    m.paint("White");
                    frame(m, 60 + i * cw, 20, 60 + k * ch, cw, ch, 45, 50);
                    m.paint("Blue Glass").box({105 + i * cw, 42, 105 + k * ch}, cw - 90, 8, ch - 90);
                }
            m.paint("Light Gray").box({-40, -90, -35}, w + 80, 90, 34);
            return m.opening(w, h).done();
        }
        Model table(bool round)
        {
            Maker m(round ? "Round Table" : "Table", round ? "Diameter 1100 mm" : "1800 x 900 x 750 mm");
            m.paint("Oak Boards");
            if (round)
            {
                m.put(m.rings({{550, 0}, {550, 35}}, 36, true), {0, 0, 715});
                m.put(m.rings({{300, 0}, {290, 25}, {60, 50}, {45, 350}, {60, 713}}, 24, true), Vec3{});
                return m.done();
            }
            m.box({0, 0, 715}, 1800, 900, 35).each(m.cuboid(70, 70, 713), {{40, 40, 0}, {1690, 40, 0}, {40, 790, 0}, {1690, 790, 0}});
            m.box({112, 60, 610}, 1576, 22, 103).box({112, 818, 610}, 1576, 22, 103);
            return m.done();
        }
        Model chair()
        {
            Maker m("Chair", "A simple wooden chair");
            m.paint("Pine Boards").each(m.cuboid(40, 40, 428), {{0, 0, 0}, {400, 0, 0}}).each(m.cuboid(40, 40, 900), {{0, 410, 0}, {400, 410, 0}});
            m.box({0, 0, 430}, 440, 408, 25).box({42, 420, 560}, 356, 18, 60).box({42, 420, 680}, 356, 18, 60).box({42, 420, 800}, 356, 18, 80);
            return m.done();
        }
        Model stool()
        {
            Maker m("Bar Stool", "750 mm high");
            m.paint("Red").put(m.rings({{170, 0}, {190, 20}, {190, 60}, {170, 80}}, 28, true), {0, 0, 670});
            m.paint("Brushed Steel").put(m.rings({{220, 0}, {215, 15}, {35, 40}, {28, 668}}, 28, true), Vec3{}).put(m.rings({{150, 0}, {150, 16}}, 24, true), {0, 0, 260});
            return m.done();
        }
        Model sofa(int seats)
        {
            Maker m(seats == 1 ? "Armchair" : "Sofa", seats == 1 ? "900 mm wide" : "2100 mm wide, for three");
            const double seat = 600, w = seats * seat + 300;
            m.paint("Dark Gray").each(m.cuboid(50, 50, 80), {{60, 60, 0}, {w - 110, 60, 0}, {60, 790, 0}, {w - 110, 790, 0}});
            m.paint(seats == 1 ? "Beige Canvas" : "Denim").box({0, 0, 82}, 148, 900, 520).box({w - 148, 0, 82}, 148, 900, 520).box({150, 0, 82}, w - 300, 900, 200).box({150, 700, 284}, w - 300, 200, 520);
            for (int i = 0; i < seats; ++i)
                m.put(m.outline({{0, 0}, {698, 0}, {698, 130}, {660, 150}, {40, 150}, {0, 120}}, seat - 8), {154 + i * seat, 0, 284}).put(m.outline({{0, 0}, {140, 0}, {140, 330}, {60, 330}, {20, 290}}, seat - 8), {154 + i * seat, 556, 440});
            return m.done();
        }
        Model bed()
        {
            Maker m("Double Bed", "1800 x 2100 mm");
            m.paint("Walnut").box({0, 0, 0}, 1800, 50, 380).box({0, 2050, 0}, 1800, 50, 950).box({0, 52, 100}, 40, 1996, 220).box({1760, 52, 100}, 40, 1996, 220).box({42, 52, 200}, 1716, 1996, 40);
            m.paint("White Linen").box({50, 60, 242}, 1700, 1980, 200);
            m.paint("Blue").put(m.outline({{0, 0}, {1380, 0}, {1380, 50}, {30, 60}, {0, 40}}, 1720), {40, 56, 444});
            m.paint("White").each(m.outline({{0, 0}, {420, 0}, {400, 110}, {330, 140}, {90, 140}, {20, 90}}, 760), {{90, 1590, 444}, {950, 1590, 444}});
            return m.done();
        }
        Model wardrobe()
        {
            Maker m("Wardrobe", "1500 x 600 x 2100 mm");
            m.paint("Beech").box({0, 22, 0}, 1500, 578, 2100);
            for (int i = 0; i < 3; ++i)
            {
                m.paint("White").box({8 + i * 496.0, 0, 60}, 490, 20, 2030);
                m.paint("Brushed Steel").box({i == 1 ? 520.0 : (i == 0 ? 465.0 : 1012.0), -18, 950}, 16, 17, 200);
            }
            return m.done();
        }
        Model shelf()
        {
            Maker m("Bookshelf", "900 x 300 x 2000 mm, with books");
            m.paint("Pine Boards").box({0, 0, 0}, 25, 300, 2000).box({875, 0, 0}, 25, 300, 2000).box({26, 285, 40}, 848, 14, 1958);
            static constexpr const char* colors[] = {"Red", "Navy", "Beige", "Green", "Terracotta", "Dark Gray", "Teal", "Yellow"};
            int which = 5;
            for (int row = 0; row < 6; ++row)
            {
                const double z = 40 + row * 387.0;
                m.paint("Pine Boards").box({26, 0, z}, 848, 283, 22);
                if (row == 5)
                    break;
                for (double x = 30; x < (row % 2 == 0 ? 780 : 560);)
                {
                    which = (which * 5 + 3) % 97;
                    const double thick = 24 + which % 5 * 9;
                    m.paint(colors[which % 8]).box({x, 60, z + 24}, thick, 190, 220 + which % 7 * 14);
                    x += thick + 2;
                }
            }
            return m.done();
        }
        Model kitchen()
        {
            Maker m("Kitchen Unit", "1800 x 600 x 900 mm, with a sink and a stove");
            m.paint("Dark Gray").box({20, 60, 0}, 1760, 520, 98);
            m.paint("White").box({0, 20, 100}, 1800, 580, 758);
            m.paint("Gray Granite").box({-10, -10, 860}, 1820, 610, 40);
            for (int i = 0; i < 3; ++i)
            {
                m.paint("Light Gray").box({4 + i * 600.0, 0, 110}, 592, 18, i == 1 ? 540.0 : 740.0);
                m.paint("Brushed Steel").box({200 + i * 600.0, -16, i == 1 ? 610.0 : 810.0}, 200, 15, 12);
            }
            m.paint("Light Gray").box({604, 0, 655}, 592, 18, 195);
            m.paint("Black").box({1220, 60, 901}, 560, 480, 6);
            m.paint("Red").each(m.rings({{80, 0}, {80, 2}}, 24, true), {{1360, 190, 908}, {1640, 190, 908}, {1360, 420, 908}, {1640, 420, 908}});
            m.paint("Brushed Steel").box({60, 80, 901}, 480, 400, 5);
            m.paint("Dark Gray").box({90, 110, 907}, 420, 320, 3);
            m.paint("Brushed Steel").put(m.rings({{18, 0}, {14, 260}}, 16, true), {300, 450, 907}).box({290, 240, 1169}, 20, 224, 18);
            return m.done();
        }
        Model bath()
        {
            Maker m("Bathtub", "1700 x 750 x 560 mm");
            m.paint("White").box({0, 0, 0}, 1700, 60, 560).box({0, 690, 0}, 1700, 60, 560).box({0, 62, 0}, 90, 626, 560).box({1610, 62, 0}, 90, 626, 560).box({92, 62, 0}, 1516, 626, 120);
            m.paint("Calm Water").box({92, 62, 122}, 1516, 626, 260);
            m.paint("Brushed Steel").put(m.rings({{16, 0}, {16, 120}}, 14, true), {45, 340, 561}).box({37, 333, 682}, 160, 16, 14);
            return m.done();
        }
        Model toilet()
        {
            Maker m("Toilet", "With a cistern");
            m.paint("White").put(m.rings({{120, 0}, {110, 60}, {130, 200}, {190, 370}, {195, 395}}, 28, true), {190, 220, 0}).box({20, 430, 0}, 340, 190, 396).box({10, 440, 398}, 360, 180, 380);
            m.paint("Light Gray").put(m.rings({{198, 0}, {198, 24}, {180, 34}}, 28, true), {190, 220, 397}).box({150, 500, 779}, 80, 50, 8);
            return m.done();
        }
        Model lamp()
        {
            Maker m("Floor Lamp", "1600 mm high");
            m.paint("Black").put(m.rings({{150, 0}, {145, 18}, {14, 30}, {12, 1300}}, 24, true), Vec3{});
            m.paint("Cream").put(m.rings({{230, 0}, {150, 300}}, 28, true), {0, 0, 1302});
            return m.done();
        }

        Model leafTree(double size)
        {
            Maker m(size > 1 ? "Large Tree" : "Tree", size > 1 ? "9 m high" : "6 m high");
            m.paint("Walnut").put(m.rings({{190 * size, 0}, {130 * size, 700 * size}, {95 * size, 2600 * size}}, 10, true), Vec3{});
            struct Ball
            {
                Vec3 at;
                double r;
            };
            m.paint("Hedge");
            for (const Ball& ball : std::initializer_list<Ball>{{{0, 0, 4300}, 1450}, {{1050, 200, 3500}, 1050}, {{-950, 350, 3650}, 1100}, {{150, -950, 3350}, 1000}, {{-100, 950, 3500}, 950}})
            {
                std::vector<std::pair<double, double>> profile;
                for (int i = 0; i <= 6; ++i)
                {
                    const double a = -PI / 2 + PI * i / 6;
                    profile.emplace_back(i == 0 || i == 6 ? 0 : ball.r * size * std::cos(a) * (i % 2 == 0 ? 0.94 : 1.04), ball.r * size * 0.86 * std::sin(a));
                }
                m.put(m.rings(profile, 10, true, ball.r), ball.at * size);
            }
            return m.done();
        }
        Model conifer()
        {
            Maker m("Conifer", "7 m high");
            m.paint("Walnut").put(m.rings({{150, 0}, {110, 900}}, 10, true), Vec3{});
            m.paint("Ivy");
            for (int i = 0; i < 5; ++i)
                m.put(m.rings({{1500 - i * 260.0, 0}, {i == 4 ? 0 : 260.0 - i * 40, 1900 - i * 90.0}}, 14, true, i * 0.3), {0, 0, 902 + i * 1080.0});
            return m.done();
        }
        Model bush()
        {
            Maker m("Bush", "1200 mm wide");
            m.paint("Hedge");
            for (const auto& [x, y, r] : {std::tuple{0.0, 0.0, 520.0}, std::tuple{420.0, 120.0, 380.0}, std::tuple{-380.0, 160.0, 400.0}, std::tuple{60.0, -360.0, 360.0}})
                m.put(m.rings({{r * 0.75, 0}, {r, r * 0.45}, {r * 0.86, r}, {r * 0.45, r * 1.35}, {0, r * 1.45}}, 10, true, r), {x, y, 0});
            return m.done();
        }
        Model bench()
        {
            Maker m("Garden Bench", "1600 mm wide");
            m.paint("Dark Gray").each(m.outline({{0, 0}, {60, 0}, {90, 400}, {430, 400}, {470, 0}, {530, 0}, {600, 820}, {545, 820}, {480, 450}, {0, 450}}, 50), {{120, 0, 0}, {1430, 0, 0}});
            m.paint("Pine Boards");
            for (int i = 0; i < 4; ++i)
                m.box({0, 10 + i * 116.0, 452}, 1600, 100, 30);
            for (int i = 0; i < 3; ++i)
                m.set(m.cuboid(1600, 26, 85), turned({0, 470 + i * 18.0, 520 + i * 105.0}, -10, X_AXIS));
            return m.done();
        }
        Model fencePart()
        {
            Maker m("Fence Section", "2000 x 1100 mm");
            m.paint("White").each(m.cuboid(90, 90, 1150), {{0, 0, 0}, {1910, 0, 0}}).box({92, 30, 250}, 1816, 40, 80).box({92, 30, 820}, 1816, 40, 80);
            const Id board = m.outline({{0, 80}, {20, 80}, {20, 1100}, {0, 1100}}, 90);
            for (int i = 0; i < 12; ++i)
                m.put(board, {130 + i * 150.0, 8, 0});
            return m.done();
        }
        Model streetLamp()
        {
            Maker m("Street Lamp", "4.5 m high");
            m.paint("Dark Gray").put(m.rings({{160, 0}, {150, 120}, {75, 180}, {60, 700}, {48, 760}, {40, 3900}}, 18, true), Vec3{}).put(m.rings({{60, 0}, {190, 60}, {190, 80}}, 18, true), {0, 0, 3902}).put(m.rings({{260, 0}, {60, 160}, {0, 200}}, 18, true), {0, 0, 4405});
            m.paint("Cream").put(m.rings({{150, 0}, {210, 418}}, 18, true), {0, 0, 3984});
            return m.done();
        }
        Model pergola()
        {
            Maker m("Pergola", "4 x 3 m");
            m.paint("Pine Boards").each(m.cuboid(120, 120, 2300), {{200, 200, 0}, {3680, 200, 0}, {200, 2680, 0}, {3680, 2680, 0}}).box({0, 200, 2302}, 4000, 120, 160).box({0, 2680, 2302}, 4000, 120, 160);
            const Id beam = m.cuboid(70, 3000, 140);
            for (int i = 0; i < 8; ++i)
                m.put(beam, {150 + i * 518.0, 0, 2464});
            return m.done();
        }

        Model person()
        {
            Maker m("Standing Person", "1750 mm high, always turned to you");
            m.flat();
            m.paint("Navy").put(m.figure({{-150, 60}, {-20, 60}, {0, 760}, {20, 60}, {150, 60}, {165, 980}, {-165, 980}}), Vec3{});
            m.paint("Terracotta").put(m.figure({{-165, 982}, {165, 982}, {180, 1180}, {215, 960}, {275, 960}, {255, 1380}, {190, 1470}, {60, 1500}, {-60, 1500}, {-190, 1470}, {-255, 1380}, {-275, 960}, {-215, 960}, {-180, 1180}}), Vec3{});
            m.paint("PeachPuff").put(m.figure({{-45, 1502}, {45, 1502}, {55, 1530}, {95, 1590}, {100, 1670}, {60, 1700}, {-60, 1700}, {-100, 1670}, {-95, 1590}, {-55, 1530}}), Vec3{});
            m.put(m.figure({{-272, 880}, {-222, 880}, {-218, 958}, {-274, 958}}), Vec3{}).put(m.figure({{222, 880}, {272, 880}, {274, 958}, {218, 958}}), Vec3{});
            m.paint("Brown").put(m.figure({{-104, 1660}, {-70, 1702}, {70, 1702}, {104, 1660}, {100, 1725}, {50, 1760}, {-50, 1760}, {-100, 1725}}), {0, 1, 0});
            m.paint("Black").put(m.figure({{-190, 0}, {-15, 0}, {-15, 58}, {-150, 58}}), Vec3{}).put(m.figure({{15, 0}, {190, 0}, {150, 58}, {15, 58}}), Vec3{});
            return m.done();
        }
        Model car()
        {
            Maker m("Car", "4.2 x 1.75 m");
            const auto along = [](Id d, Vec3 at) { return std::pair{d, Transform{Y_AXIS, X_AXIS * -1, Z_AXIS, at}}; };
            m.paint("Red");
            // Outlines are seen from the side: the car stands along x.
            auto [body, bodyAt] = along(m.outline({{0, 280}, {4200, 280}, {4200, 720}, {4080, 850}, {3150, 930}, {800, 930}, {60, 880}, {0, 760}}, 1750), {4200, 0, 0});
            m.set(body, bodyAt);
            m.paint("Mirror Glass");
            auto [cabin, cabinAt] = along(m.outline({{820, 932}, {3120, 932}, {2480, 1400}, {1250, 1400}}, 1550), {4200, 100, 0});
            m.set(cabin, cabinAt);
            m.paint("Red");
            auto [top, topAt] = along(m.outline({{1270, 1402}, {2460, 1402}, {2380, 1450}, {1340, 1450}}, 1500), {4200, 125, 0});
            m.set(top, topAt);
            m.paint("Black");
            const Id wheel = m.rings({{320, 0}, {330, 30}, {330, 170}, {320, 200}}, 28, true);
            for (const double x : {820.0, 3380.0})
                for (const double y : {130.0, 1820.0})
                    m.set(wheel, turned({x, y, 330}, 90, X_AXIS));
            m.paint("Silver");
            const Id hub = m.rings({{190, 0}, {180, 10}}, 20, true);
            for (const double x : {820.0, 3380.0})
                m.set(hub, turned({x, -71, 330}, 90, X_AXIS)).set(hub, turned({x, 1832, 330}, 90, X_AXIS));
            m.paint("Cream").each(m.cuboid(12, 260, 120), {{-13, 120, 600}, {-13, 1370, 600}});
            m.paint("Dark Gray").box({-14, 480, 330}, 13, 790, 180);
            return m.done();
        }

        Model stairs()
        {
            Maker m("Straight Stairs", "15 steps, 2700 mm high, 1000 mm wide");
            m.paint("Oak Boards");
            std::vector<Vec2> outline{{0, 0}};
            for (int i = 0; i < 15; ++i)
            {
                outline.push_back({i * 270.0, (i + 1) * 180.0});
                outline.push_back({(i + 1) * 270.0, (i + 1) * 180.0});
            }
            outline.push_back({15 * 270.0, 15 * 180.0 - 250});
            outline.push_back({330, 0});
            std::ranges::reverse(outline); // counter-clockwise
            m.put(m.outline(outline, 1000), Vec3{});
            return m.done();
        }
        Model spiral()
        {
            Maker m("Spiral Stairs", "16 steps, 2880 mm high");
            m.paint("Brushed Steel").put(m.rings({{70, 0}, {70, 3700}}, 20, true), Vec3{});
            m.paint("Oak Boards");
            const Id step = m.wedge(75, 900, 24, 45);
            for (int i = 0; i < 16; ++i)
                m.set(step, turned({0, 0, (i + 1) * 180.0 - 45}, i * 22.5));
            m.paint("Brushed Steel");
            const Id post = m.rings({{14, 0}, {14, 900}}, 10, true);
            for (int i = 0; i < 16; ++i)
                m.put(post, {860 * std::cos((i * 22.5 + 12) * PI / 180), 860 * std::sin((i * 22.5 + 12) * PI / 180), (i + 1) * 180.0 + 1});
            return m.done();
        }
        Model column()
        {
            Maker m("Column", "3 m high");
            m.paint("Limestone Blocks").box({-260, -260, 0}, 520, 520, 120).box({-260, -260, 2880}, 520, 520, 120);
            m.paint("Sandstone").put(m.rings({{240, 0}, {245, 60}, {200, 110}, {195, 150}, {165, 2500}, {200, 2560}, {240, 2690}, {240, 2756}}, 28, true), {0, 0, 122});
            return m.done();
        }
        Model ladder()
        {
            Maker m("Ladder", "3 m long");
            m.paint("Brushed Aluminium").box({0, 0, 0}, 35, 70, 3000).box({415, 0, 0}, 35, 70, 3000);
            const Id rung = m.cuboid(378, 30, 30);
            for (int i = 0; i < 10; ++i)
                m.put(rung, {36, 20, 250 + i * 280.0});
            return m.done();
        }
        Model scale()
        {
            Maker m("Scale Bar", "One meter, a mark every 100 mm");
            for (int i = 0; i < 10; ++i)
                m.paint(i % 2 == 0 ? "Black" : "White").box({i * 100.0, 0, 0}, 100, 40, 10);
            return m.done();
        }
    }

    const std::vector<ComponentEntry>& components()
    {
        static const std::vector<ComponentEntry> all = [] {
            const char *openings = "Doors and Windows", *furniture = "Furniture", *rooms = "Kitchen and Bath", *garden = "Garden and Street", *life = "People and Vehicles", *building = "Building Parts";
            std::vector<ComponentEntry> some;
            const auto add = [&](const char* group, std::function<Model()> build) {
                Model model = build();
                some.push_back({group, model.title, model.description, std::move(build)});
            };
            add(openings, [] { return door(false); });
            add(openings, [] { return door(true); });
            add(openings, [] { return window(1, 1, 800, 1000, "Window", "800 x 1000 mm"); });
            add(openings, [] { return window(2, 1, 1400, 1300, "Double Window", "1400 x 1300 mm"); });
            add(openings, [] { return window(1, 2, 900, 1500, "Sash Window", "900 x 1500 mm"); });
            add(openings, [] { return window(4, 1, 3200, 2200, "Glass Front", "3200 x 2200 mm"); });
            add(furniture, [] { return table(false); });
            add(furniture, [] { return table(true); });
            add(furniture, chair);
            add(furniture, stool);
            add(furniture, [] { return sofa(1); });
            add(furniture, [] { return sofa(3); });
            add(furniture, bed);
            add(furniture, wardrobe);
            add(furniture, shelf);
            add(furniture, lamp);
            add(rooms, kitchen);
            add(rooms, bath);
            add(rooms, toilet);
            add(garden, [] { return leafTree(1); });
            add(garden, [] { return leafTree(1.5); });
            add(garden, conifer);
            add(garden, bush);
            add(garden, bench);
            add(garden, fencePart);
            add(garden, streetLamp);
            add(garden, pergola);
            add(life, person);
            add(life, car);
            add(building, stairs);
            add(building, spiral);
            add(building, column);
            add(building, ladder);
            add(building, scale);
            return some;
        }();
        return all;
    }

    Model startModel()
    {
        Document document;
        document.begin("Start");
        const auto outdoors = std::ranges::find(styles(), "Outdoors", [](const StyleEntry& entry) { return std::string(entry.name); });
        Model& model = document.change();
        model.style = outdoors->style;
        model.styles = {{outdoors->name, outdoors->description, outdoors->style}};
        (void)commands::insert(document, commands::clipOf(person(), "Standing Person"), Transform::translation({420, 420, 0}));
        document.commit();
        return document.model();
    }
}
