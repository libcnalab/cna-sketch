// SPDX-License-Identifier: MIT
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string_view>

#include "core/Image.hpp"
#include "core/ObjImport.hpp"
#include "core/Terrain.hpp"

namespace sketch::imports
{
    namespace
    {
        constexpr double NOTHING = std::numeric_limits<double>::quiet_NaN(), FARTHEST = 1e9, FOOT = 304.8;
        constexpr std::size_t MOST = 50'000'000;
        const char* const DAMAGED = "The file is damaged or not of this kind.";

        /// Millimetres of a degree at a latitude, to the east and to the north.
        std::pair<double, double> degree(double latitude) { return {111'319'490.8 * std::cos(latitude * std::numbers::pi / 180), 111'132'950.0}; }

        std::string_view trimmed(std::string_view text)
        {
            const auto first = text.find_first_not_of(" \t\r\n");
            return first == std::string_view::npos ? std::string_view{} : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        }
        /// Also as Fortran writes it (1.5D+03), and with a comma.
        std::optional<double> numberOf(std::string_view text)
        {
            text = trimmed(text);
            if (text.starts_with('+'))
                text.remove_prefix(1);
            if (text.empty() || text.size() > 64)
                return std::nullopt;
            std::string plain(text);
            for (char& c : plain)
                c = c == 'D' || c == 'd' ? 'E' : c == ',' ? '.' : c;
            double value = 0;
            const auto [end, error] = std::from_chars(plain.data(), plain.data() + plain.size(), value);
            return error == std::errc{} && end == plain.data() + plain.size() && std::isfinite(value) ? std::optional(value) : std::nullopt;
        }

        void allow(double columns, double rows)
        {
            if (!(columns >= 2) || !(rows >= 2))
                throw std::runtime_error("There are too few heights in this file.");
            if (columns * rows > static_cast<double>(MOST))
                throw std::runtime_error("There are too many heights in this file.");
        }

        // ---- Esri ASCII grid ---------------------------------------------------------------------------

        Heights fromAsc(std::string_view text)
        {
            const auto word = [&]() -> std::string_view {
                const auto first = text.find_first_not_of(" \t\r\n");
                if (first == std::string_view::npos)
                    return {};
                text.remove_prefix(first);
                const auto end = std::min(text.find_first_of(" \t\r\n"), text.size());
                const auto found = text.substr(0, end);
                text.remove_prefix(end);
                return found;
            };
            std::map<std::string, double> head;
            for (;;)
            {
                const std::string_view before = text;
                std::string name(word());
                if (name.empty() || std::isalpha(static_cast<unsigned char>(name.front())) == 0)
                {
                    text = before;
                    break;
                }
                std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                const auto value = numberOf(word());
                if (!value)
                    throw std::runtime_error(DAMAGED);
                head[name] = *value;
            }
            const auto of = [&](const char* name, double usual) { return head.contains(name) ? head.at(name) : usual; };
            allow(of("ncols", 0), of("nrows", 0));
            Heights all;
            all.columns = static_cast<int>(head.at("ncols"));
            all.rows = static_cast<int>(head.at("nrows"));
            double dx = of("dx", of("cellsize", 0)), dy = of("dy", of("cellsize", 0));
            if (!(dx > 0) || !(dy > 0))
                throw std::runtime_error(DAMAGED);
            const double west = of("xllcorner", of("xllcenter", 1e9)), south = of("yllcorner", of("yllcenter", 1e9));
            // Nothing says so, but steps this small around such places are degrees.
            const bool degrees = dx < 0.1 && std::abs(west) <= 360 && std::abs(south) <= 90;
            const auto [east, north] = degrees ? degree(south + dy * all.rows / 2) : std::pair{1000.0, 1000.0};
            all.stepX = dx * east;
            all.stepY = dy * north;
            const double none = of("nodata_value", -9999);
            all.up.assign(static_cast<std::size_t>(all.columns) * static_cast<std::size_t>(all.rows), NOTHING);
            for (int y = all.rows - 1; y >= 0; --y) // the first line is the one in the north
                for (int x = 0; x < all.columns; ++x)
                {
                    const auto value = numberOf(word());
                    if (!value)
                        throw std::runtime_error("The file is damaged: heights are missing.");
                    if (*value != none)
                        all.up[all.at(x, y)] = *value * 1000;
                }
            return all;
        }

        // ---- USGS digital elevation model --------------------------------------------------------------

        Heights fromDem(std::string_view text)
        {
            // Records of 1024 letters; some programs end each with a line break.
            std::size_t stride = 1024;
            while (stride < text.size() && stride < 1026 && (text[stride] == '\n' || text[stride] == '\r'))
                ++stride;
            const auto field = [&](std::size_t record, std::size_t from, std::size_t length) -> std::optional<double> {
                const std::size_t begin = record * stride + from;
                return begin + length <= text.size() ? numberOf(text.substr(begin, length)) : std::nullopt;
            };
            const auto need = [&](std::optional<double> value) {
                if (!value)
                    throw std::runtime_error(DAMAGED);
                return *value;
            };
            const double ground = need(field(0, 528, 6)), vertical = need(field(0, 534, 6));
            const double dx = need(field(0, 816, 12)), dy = need(field(0, 828, 12)), dz = need(field(0, 840, 12)), profiles = need(field(0, 858, 6));
            if (!(dx > 0) || !(dy > 0) || !(dz > 0) || !(profiles >= 2) || profiles > 100'000)
                throw std::runtime_error(DAMAGED);
            struct Profile
            {
                double x = 0, y = 0;
                std::vector<double> up;
            };
            std::vector<Profile> all;
            const double unit = vertical == 1 ? FOOT : 1000;
            std::size_t record = 1, count = 0;
            for (int p = 0; p < static_cast<int>(profiles); ++p)
            {
                Profile one;
                const double points = need(field(record, 12, 6)), datum = need(field(record, 72, 24));
                one.x = need(field(record, 24, 24));
                one.y = need(field(record, 48, 24));
                if (!(points >= 0) || (count += static_cast<std::size_t>(points)) > MOST)
                    throw std::runtime_error(DAMAGED);
                std::size_t at = 144, left = 146;
                for (int i = 0; i < static_cast<int>(points); ++i)
                {
                    if (left == 0)
                    {
                        ++record;
                        at = 0;
                        left = 170;
                    }
                    const double value = need(field(record, at, 6));
                    one.up.push_back(value <= -32766 ? NOTHING : (value * dz + datum) * unit);
                    at += 6;
                    --left;
                }
                ++record;
                if (!one.up.empty())
                    all.push_back(std::move(one));
            }
            if (all.empty())
                throw std::runtime_error("There are too few heights in this file.");
            // The profiles of a piece of a map begin at different places.
            double west = all.front().x, east = west, south = all.front().y, north = south;
            for (const Profile& one : all)
            {
                west = std::min(west, one.x);
                east = std::max(east, one.x);
                south = std::min(south, one.y);
                north = std::max(north, one.y + dy * static_cast<double>(one.up.size() - 1));
            }
            const double columns = std::round((east - west) / dx) + 1, rows = std::round((north - south) / dy) + 1;
            allow(columns, rows);
            Heights result;
            result.columns = static_cast<int>(columns);
            result.rows = static_cast<int>(rows);
            const auto [toEast, toNorth] = degree((south + north) / 2 / 3600);
            result.stepX = dx * (ground == 3 ? toEast / 3600 : ground == 1 ? FOOT : 1000);
            result.stepY = dy * (ground == 3 ? toNorth / 3600 : ground == 1 ? FOOT : 1000);
            result.up.assign(static_cast<std::size_t>(result.columns) * static_cast<std::size_t>(result.rows), NOTHING);
            for (const Profile& one : all)
            {
                const int x = std::clamp(static_cast<int>(std::lround((one.x - west) / dx)), 0, result.columns - 1), first = static_cast<int>(std::lround((one.y - south) / dy));
                for (std::size_t i = 0; i < one.up.size(); ++i)
                    if (const int y = first + static_cast<int>(i); y >= 0 && y < result.rows)
                        result.up[result.at(x, y)] = one.up[i];
            }
            return result;
        }

        // ---- the ground --------------------------------------------------------------------------------

        struct Spot
        {
            int x = 0, y = 0;
        };
        double turn(Spot a, Spot b, Spot c) { return static_cast<double>(b.x - a.x) * (c.y - a.y) - static_cast<double>(b.y - a.y) * (c.x - a.x); }

        /// Around all that is known, counter-clockwise.
        std::vector<Spot> hullOf(const Heights& all)
        {
            std::vector<Spot> ends;
            for (int x = 0; x < all.columns; ++x)
            {
                int low = -1, high = -1;
                for (int y = 0; y < all.rows; ++y)
                    if (!std::isnan(all.up[all.at(x, y)]))
                    {
                        low = low < 0 ? y : low;
                        high = y;
                    }
                if (low >= 0)
                    ends.push_back({x, low});
                if (high > low)
                    ends.push_back({x, high});
            }
            std::vector<Spot> hull;
            const auto half = [&](auto begin, auto end) {
                const std::size_t from = hull.size();
                for (auto i = begin; i != end; ++i)
                {
                    while (hull.size() >= from + 2 && turn(hull[hull.size() - 2], hull.back(), *i) <= 0)
                        hull.pop_back();
                    hull.push_back(*i);
                }
                if (!hull.empty())
                    hull.pop_back();
            };
            half(ends.begin(), ends.end());
            half(ends.rbegin(), ends.rend());
            return hull;
        }

        /// Tells of each place within a triangle, with its height on the triangle.
        template <typename What>
        void eachIn(const Heights& all, const std::array<Spot, 3>& t, const What& what)
        {
            const double whole = turn(t[0], t[1], t[2]);
            const auto up = [&](std::size_t i) { return all.up[all.at(t[i].x, t[i].y)]; };
            const auto [left, right] = std::minmax({t[0].x, t[1].x, t[2].x});
            const auto [low, high] = std::minmax({t[0].y, t[1].y, t[2].y});
            for (int y = low; y <= high; ++y)
                for (int x = left; x <= right; ++x)
                {
                    const Spot p{x, y};
                    const double a = turn(t[1], t[2], p), b = turn(t[2], t[0], p), c = whole - a - b;
                    if (a >= 0 && b >= 0 && c >= 0)
                        what(p, (a * up(0) + b * up(1) + c * up(2)) / whole);
                }
        }

        /// From low to high, for 0 to 1.
        std::array<double, 3> colorAt(double part)
        {
            static constexpr std::array<std::array<double, 3>, 6> STEPS{{{74, 124, 78}, {136, 168, 92}, {206, 196, 128}, {182, 140, 92}, {140, 108, 90}, {240, 238, 234}}};
            const double at = std::clamp(part, 0.0, 1.0) * (STEPS.size() - 1);
            const auto i = std::min(static_cast<std::size_t>(at), STEPS.size() - 2);
            std::array<double, 3> made{};
            for (std::size_t k = 0; k < 3; ++k)
                made[k] = std::lerp(STEPS[i][k], STEPS[i + 1][k], at - static_cast<double>(i));
            return made;
        }

        /// Lays a picture with the colours of the heights onto the ground, from above.
        void paint(Model& model, Mesh& mesh, const Heights& all)
        {
            double low = std::numeric_limits<double>::infinity(), high = -low;
            for (const double v : all.up)
                if (!std::isnan(v))
                {
                    low = std::min(low, v);
                    high = std::max(high, v);
                }
            const double width = (all.columns - 1) * all.stepX, depth = (all.rows - 1) * all.stepY, pixel = std::max(width, depth) / 510;
            // A pixel more on each side, so that nothing of the next tile is seen at the border.
            Image picture;
            picture.width = static_cast<int>(std::ceil(width / pixel)) + 2;
            picture.height = static_cast<int>(std::ceil(depth / pixel)) + 2;
            picture.rgba.reserve(static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) * 4);
            for (int row = picture.height - 1; row >= 0; --row)
                for (int column = 0; column < picture.width; ++column)
                {
                    const double x = std::clamp((column - 0.5) * pixel / all.stepX, 0.0, all.columns - 1.0), y = std::clamp((row - 0.5) * pixel / all.stepY, 0.0, all.rows - 1.0);
                    const int i = std::min(static_cast<int>(x), all.columns - 2), k = std::min(static_cast<int>(y), all.rows - 2);
                    double sum = 0, weights = 0;
                    for (const auto& [dx, dy] : {std::pair{0, 0}, {1, 0}, {0, 1}, {1, 1}})
                        if (const double up = all.up[all.at(i + dx, k + dy)]; !std::isnan(up))
                        {
                            const double weight = (dx == 1 ? x - i : 1 - x + i) * (dy == 1 ? y - k : 1 - y + k) + 1e-9;
                            sum += up * weight;
                            weights += weight;
                        }
                    const auto color = colorAt(weights > 0 && high > low ? (sum / weights - low) / (high - low) : 0);
                    for (const double c : color)
                        picture.rgba.push_back(static_cast<std::uint8_t>(std::lround(c)));
                    picture.rgba.push_back(255);
                }
            Material heights;
            heights.name = "Heights";
            heights.texture = "heights.png";
            heights.color = picture.mean();
            heights.width = picture.width * pixel;
            heights.height = picture.height * pixel;
            model.textures[heights.texture] = std::make_shared<const Bytes>(encodePng(picture));
            const Id material = model.materials.add(std::move(heights));
            for (const Id f : mesh.faces.ids())
            {
                Face& face = mesh.faces[f];
                const PlaneFrame frame(face.plane);
                face.look.front = material;
                face.look.frontPlacement = Placement{{frame.u.x, frame.v.x, frame.origin.x + pixel, frame.u.y, frame.v.y, frame.origin.y + pixel, 0, 0, 1}, true};
            }
        }
    }

    Heights heightsOf(const Bytes& data)
    {
        const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
        std::string begin(trimmed(text.substr(0, std::min<std::size_t>(text.size(), 200))).substr(0, 5));
        std::ranges::transform(begin, begin.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        Heights all = begin == "ncols" || begin == "nrows" ? fromAsc(text) : fromDem(text);
        const double most = std::ranges::fold_left(all.up, 0.0, [](double m, double v) { return std::isnan(v) ? m : std::max(m, std::abs(v)); });
        if (std::max({most, all.stepX * all.columns, all.stepY * all.rows}) > FARTHEST)
            throw std::runtime_error("The ground would be larger than 1000 km.");
        return all;
    }

    Mesh groundOf(const Heights& all, std::size_t points)
    {
        // Where the ground is farthest from the triangles so far, it gets more points.
        std::vector<Spot> spots = hullOf(all);
        Mesh mesh;
        if (spots.size() < 3)
            return mesh;
        std::vector<bool> taken(all.up.size());
        for (const Spot s : spots)
            taken[all.at(s.x, s.y)] = true;
        std::vector<std::array<int, 3>> triangles;
        const auto shape = [&](const std::array<int, 3>& t) { return std::array{spots[static_cast<std::size_t>(t[0])], spots[static_cast<std::size_t>(t[1])], spots[static_cast<std::size_t>(t[2])]}; };
        for (;;)
        {
            std::vector<Vec2> flat;
            for (const Spot s : spots)
                flat.push_back({s.x * all.stepX, s.y * all.stepY});
            triangles = terrain::triangulated(flat, {});
            if (spots.size() >= points)
                break;
            std::vector<std::pair<double, Spot>> worst;
            for (const auto& t : triangles)
            {
                std::pair<double, Spot> most{1, {}}; // a millimetre is none
                eachIn(all, shape(t), [&](Spot p, double there) {
                    const double real = all.up[all.at(p.x, p.y)];
                    if (!std::isnan(real) && std::abs(real - there) > most.first && !taken[all.at(p.x, p.y)])
                        most = {std::abs(real - there), p};
                });
                if (most.first > 1)
                    worst.push_back(most);
            }
            if (worst.empty())
                break;
            std::ranges::sort(worst, std::greater{}, [](const auto& one) { return one.first; });
            // Not too many at once, or they would go where the ones beside them would have been enough.
            const std::size_t room = std::min(points - spots.size(), std::max<std::size_t>(1, spots.size() / 3));
            std::size_t added = 0;
            for (const auto& [_, p] : worst)
                if (added < room && !taken[all.at(p.x, p.y)])
                {
                    taken[all.at(p.x, p.y)] = true;
                    spots.push_back(p);
                    ++added;
                }
            if (added == 0)
                break;
        }
        std::vector<Id> vertices(spots.size(), NONE);
        for (const auto& t : triangles)
        {
            std::size_t known = 0, unknown = 0;
            eachIn(all, shape(t), [&](Spot p, double) { ++(std::isnan(all.up[all.at(p.x, p.y)]) ? unknown : known); });
            if (unknown > known)
                continue;
            std::array<Id, 3> corners{};
            for (std::size_t i = 0; i < 3; ++i)
            {
                const auto at = static_cast<std::size_t>(t[i]);
                if (vertices[at] == NONE)
                    vertices[at] = mesh.addVertex({spots[at].x * all.stepX, spots[at].y * all.stepY, all.up[all.at(spots[at].x, spots[at].y)]});
                corners[i] = vertices[at];
            }
            mesh.addFace({corners[0], corners[1], corners[2]}, {});
        }
        for (const Id e : mesh.edges.ids())
            if (mesh.edges[e].faces.size() == 2)
                mesh.edges[e].soft = mesh.edges[e].smooth = true;
        return mesh;
    }

    Imported fromHeights(const Bytes& data, const GroundOptions& options)
    {
        Heights all = heightsOf(data);
        if (options.fromZero)
        {
            const double low = std::ranges::fold_left(all.up, std::numeric_limits<double>::infinity(), [](double m, double v) { return std::isnan(v) ? m : std::min(m, v); });
            for (double& v : all.up)
                v -= low;
        }
        Imported result;
        Definition root;
        root.kind = Definition::Kind::Model;
        root.mesh = groundOf(all, options.points);
        result.faces = root.mesh.faces.size();
        if (result.faces == 0)
            throw std::runtime_error("There are too few heights in this file.");
        if (options.colored)
            paint(result.model, root.mesh, all);
        result.model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
        return result;
    }
}
