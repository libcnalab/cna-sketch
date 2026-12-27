// SPDX-License-Identifier: MIT
#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string_view>

#include "core/Dxf.hpp"
#include "core/ImportBuilder.hpp"

namespace sketch::dxf
{
    Color colorOf(int number)
    {
        static constexpr std::array<Color, 10> FIRST{{{255, 255, 255, 255}, {255, 0, 0, 255}, {255, 255, 0, 255}, {0, 255, 0, 255}, {0, 255, 255, 255}, {0, 0, 255, 255}, {255, 0, 255, 255}, {255, 255, 255, 255}, {128, 128, 128, 255}, {192, 192, 192, 255}}};
        if (number < 10)
            return FIRST[static_cast<std::size_t>(std::clamp(number, 0, 9))];
        if (number >= 250)
        {
            const auto gray = static_cast<std::uint8_t>(51 + (std::min(number, 255) - 250) * 204 / 5);
            return {gray, gray, gray, 255};
        }
        // Twenty-four hues, each in five shades, full and pale by turns.
        static constexpr std::array<double, 5> SHADES{1, 0.8, 0.6, 0.5, 0.3};
        const double hue = (number / 10 - 1) * 0.25, most = 255 * SHADES[static_cast<std::size_t>(number % 10 / 2)], least = number % 2 == 0 ? 0 : most / 2;
        const auto part = [&](double from) {
            const double away = std::abs(std::remainder(hue - from, 6.0));
            return static_cast<std::uint8_t>(least + (most - least) * std::clamp(2 - away, 0.0, 1.0));
        };
        return {part(0), part(2), part(4), 255};
    }

    int nearestTo(Color color)
    {
        int best = 1, least = std::numeric_limits<int>::max();
        for (int i = 1; i < 256; ++i)
        {
            const Color one = colorOf(i);
            const int r = one.r - color.r, g = one.g - color.g, b = one.b - color.b, away = r * r + g * g + b * b;
            if (i != 7 && away < least)
            {
                least = away;
                best = i;
            }
        }
        return best;
    }

    Transform frameOf(Vec3 normal)
    {
        const Vec3 z = length(normal) > 1e-12 ? normalized(normal) : Z_AXIS;
        const Vec3 x = normalized(std::abs(z.x) < 1.0 / 64 && std::abs(z.y) < 1.0 / 64 ? cross(Y_AXIS, z) : cross(Z_AXIS, z));
        return {x, cross(z, x), z, {}};
    }
}

namespace sketch::imports
{
    namespace
    {
        constexpr int DEEPEST = 40, ROUND = 48;
        const char* const DAMAGED = "The file is damaged or not of this kind.";

        std::string_view trimmed(std::string_view text)
        {
            const auto first = text.find_first_not_of(" \t\r");
            return first == std::string_view::npos ? std::string_view{} : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
        }
        std::optional<double> numberOf(std::string_view text)
        {
            text = trimmed(text);
            if (text.starts_with('+'))
                text.remove_prefix(1);
            double value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            return error == std::errc{} && end == text.data() + text.size() && std::isfinite(value) ? std::optional(value) : std::nullopt;
        }

        struct Group
        {
            int code;
            std::string_view value;
        };
        /// What begins with a 0 and goes on to the next one.
        struct Entity
        {
            std::string_view kind;
            std::vector<Group> groups;

            [[nodiscard]] const Group* find(int code) const
            {
                const auto at = std::ranges::find(groups, code, &Group::code);
                return at == groups.end() ? nullptr : &*at;
            }
            [[nodiscard]] std::string_view text(int code) const
            {
                const Group* const one = find(code);
                return one == nullptr ? std::string_view{} : trimmed(one->value);
            }
            [[nodiscard]] double number(int code, double usual = 0) const
            {
                const Group* const one = find(code);
                return one == nullptr ? usual : numberOf(one->value).value_or(usual);
            }
            [[nodiscard]] int whole(int code, int usual = 0) const { return static_cast<int>(std::clamp(number(code, usual), -1e9, 1e9)); }
            [[nodiscard]] Vec3 point(int code, Vec3 usual = {}) const { return {number(code, usual.x), number(code + 10, usual.y), number(code + 20, usual.z)}; }
            /// All points of one code, in their order.
            [[nodiscard]] std::vector<Vec3> points(int code) const
            {
                std::vector<Vec3> all;
                for (const Group& one : groups)
                    if (one.code == code)
                        all.push_back({numberOf(one.value).value_or(0), 0, 0});
                    else if (one.code == code + 10 && !all.empty())
                        all.back().y = numberOf(one.value).value_or(0);
                    else if (one.code == code + 20 && !all.empty())
                        all.back().z = numberOf(one.value).value_or(0);
                return all;
            }
            [[nodiscard]] std::vector<double> numbers(int code) const
            {
                std::vector<double> all;
                for (const Group& one : groups)
                    if (one.code == code)
                        all.push_back(numberOf(one.value).value_or(0));
                return all;
            }
        };

        /// Goes through the pairs of lines of the file.
        class Reader
        {
        public:
            explicit Reader(std::string_view text) : text_(text) { step(); }
            [[nodiscard]] bool atEnd() const { return !now_; }
            /// The entity that begins here; what is before it is passed over.
            Entity entity()
            {
                while (now_ && now_->code != 0)
                    step();
                Entity one;
                if (!now_)
                    return one;
                one.kind = trimmed(now_->value);
                for (step(); now_ && now_->code != 0; step())
                    one.groups.push_back(*now_);
                return one;
            }
            /// What the next one is, without taking it.
            [[nodiscard]] std::string_view next() const { return now_ && now_->code == 0 ? trimmed(now_->value) : std::string_view{}; }

        private:
            std::optional<std::string_view> line()
            {
                if (text_.empty())
                    return std::nullopt;
                const auto end = std::min(text_.find('\n'), text_.size());
                const auto one = text_.substr(0, end);
                text_.remove_prefix(std::min(end + 1, text_.size()));
                return one;
            }
            void step()
            {
                now_.reset();
                const auto code = line(), value = line();
                if (!code || !value || trimmed(*code).empty())
                {
                    text_ = {};
                    return;
                }
                const auto number = numberOf(*code);
                if (!number || std::abs(*number) > 10000)
                    throw std::runtime_error(DAMAGED);
                now_ = Group{static_cast<int>(*number), *value};
            }
            std::string_view text_;
            std::optional<Group> now_;
        };

        // ---- names -------------------------------------------------------------------------------------

        void append(std::string& to, char32_t c)
        {
            if (c < 0x80)
                to += static_cast<char>(c);
            else if (c < 0x800)
                (to += static_cast<char>(0xc0 | (c >> 6))) += static_cast<char>(0x80 | (c & 0x3f));
            else
                ((to += static_cast<char>(0xe0 | (c >> 12))) += static_cast<char>(0x80 | ((c >> 6) & 0x3f))) += static_cast<char>(0x80 | (c & 0x3f));
        }
        bool isUtf8(std::string_view text)
        {
            for (std::size_t i = 0; i < text.size();)
            {
                const auto c = static_cast<unsigned char>(text[i]);
                const std::size_t more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 9;
                if (more == 9 || i + more >= text.size())
                    return false;
                for (std::size_t k = 1; k <= more; ++k)
                    if ((static_cast<unsigned char>(text[i + k]) & 0xc0) != 0x80)
                        return false;
                i += more + 1;
            }
            return true;
        }
        /// Old files are written in the letters of a country.
        std::string nameOf(std::string_view raw, bool central)
        {
            static constexpr std::u32string_view CENTRAL = U"€?‚?„…†‡?‰Š‹ŚŤŽŹ?‘’“”•–—?™š›śťžź\u00a0ˇ˘Ł¤Ą¦§¨©Ş«¬\u00ad®Ż°±˛ł´µ¶·¸ąş»Ľ˝ľżŔÁÂĂÄĹĆÇČÉĘËĚÍÎĎĐŃŇÓÔŐÖ×ŘŮÚŰÜÝŢßŕáâăäĺćçčéęëěíîďđńňóôőö÷řůúűüýţ˙";
            static_assert(CENTRAL.size() == 128);
            raw = trimmed(raw);
            const bool plain = isUtf8(raw);
            std::string name;
            for (std::size_t i = 0; i < raw.size(); ++i)
            {
                const auto c = static_cast<unsigned char>(raw[i]);
                if (unsigned value = 0; raw.substr(i).starts_with("\\U+") && raw.size() >= i + 7 && std::from_chars(raw.data() + i + 3, raw.data() + i + 7, value, 16).ptr == raw.data() + i + 7 && value >= 32 && (value < 0xd800 || value > 0xdfff))
                {
                    append(name, value);
                    i += 6;
                }
                else if (plain || c < 0x80)
                    name += raw[i];
                else
                    append(name, central ? CENTRAL[c - 0x80U] : c);
            }
            return name;
        }

        // ---- what is in the file -----------------------------------------------------------------------

        struct Side
        {
            std::vector<Vec3> points;
            std::vector<char> seen; ///< of each point: whether the edge from it to the next one is
            Id layer = 0, material = NONE;
        };
        struct Line
        {
            Vec3 a, b;
            Id layer = 0;
        };
        struct Round
        {
            std::vector<Vec3> points; ///< its lines are among the others, too
            Vec3 center, normal;
            double radius = 0;
            bool whole = false;
        };
        struct Use
        {
            std::string block;
            Transform at;
            Id layer = 0, material = NONE;
        };
        struct Block
        {
            std::string name;
            Vec3 base;
            std::vector<Side> sides;
            std::vector<Line> lines;
            std::vector<Round> rounds;
            std::vector<Use> uses;
        };

        class DxfReader : Builder
        {
        public:
            explicit DxfReader(const DxfOptions& options) : Builder(options.merge, NOBODY), options_(options) {}

            Imported read(std::string_view text)
            {
                Reader in(text);
                while (!in.atEnd())
                {
                    const Entity section = in.entity();
                    if (section.kind != "SECTION")
                        continue;
                    const auto name = section.text(2);
                    if (name == "HEADER")
                        for (std::size_t i = 0; i + 1 < section.groups.size(); ++i)
                            if (section.groups[i].code == 9 && trimmed(section.groups[i].value) == "$DWGCODEPAGE")
                                central_ = trimmed(section.groups[i + 1].value).ends_with("1250");
                    while (!in.atEnd() && in.next() != "ENDSEC")
                    {
                        if (name == "TABLES")
                            table(in.entity());
                        else if (name == "BLOCKS")
                            block(in);
                        else if (name == "ENTITIES")
                        {
                            if (in.next() == "EOF")
                                break;
                            entity(in, root_);
                        }
                        else
                            in.entity();
                    }
                }
                if (root_.sides.empty() && root_.lines.empty() && root_.uses.empty())
                    throw std::runtime_error("There are no faces and no lines in this file.");
                moveNearer();
                const auto root = definitionOf(root_, 0);
                if (root == nullptr)
                    throw std::runtime_error("There are no faces and no lines in this file.");
                Definition whole = *root;
                whole.kind = Definition::Kind::Model;
                whole.name.clear();
                result_.model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(whole));
                return std::move(result_);
            }

        private:
            static const std::function<std::optional<Bytes>(const std::string&)> NOBODY;

            // ---- layers and colours ----------------------------------------------------------------

            Id layerOf(std::string_view raw)
            {
                const std::string name = nameOf(raw, central_);
                if (name.empty() || name == "0")
                    return 0;
                const auto [at, fresh] = layers_.try_emplace(name, 0);
                if (fresh)
                {
                    Layer one;
                    one.name = name;
                    at->second = result_.model.layers.add(std::move(one));
                }
                return at->second;
            }

            void table(const Entity& one)
            {
                if (one.kind != "LAYER" || one.find(2) == nullptr)
                    return;
                Layer& layer = result_.model.layers[layerOf(one.text(2))];
                const int color = one.whole(62, 7);
                if (const Group* const exact = one.find(420))
                    layer.color = exactly(*exact);
                else if (std::abs(color) != 7)
                    layer.color = dxf::colorOf(std::abs(color));
                // Switched off, or frozen.
                layer.visible = color >= 0 && (one.whole(70) & 1) == 0;
            }

            static Color exactly(const Group& group)
            {
                const auto value = static_cast<std::uint32_t>(std::clamp(numberOf(group.value).value_or(0), 0.0, 16777215.0));
                return {static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value), 255};
            }

            /// A material for what has a colour of its own; the others look like their layer or what they are in.
            Id materialFor(const Entity& one)
            {
                const int number = one.whole(62, 256);
                const Group* const exact = one.find(420);
                if (exact == nullptr && (number <= 0 || number == 7 || number > 255))
                    return NONE;
                const Color color = exact != nullptr ? exactly(*exact) : dxf::colorOf(number);
                const auto [at, fresh] = colors_.try_emplace({color.r, color.g, color.b}, NONE);
                if (fresh)
                {
                    at->second = materialOf(exact != nullptr ? "Color " + std::string(trimmed(exact->value)) : "Color " + std::to_string(number));
                    result_.model.materials[at->second].color = color;
                }
                return at->second;
            }

            // ---- entities --------------------------------------------------------------------------

            void block(Reader& in)
            {
                const Entity head = in.entity();
                if (head.kind != "BLOCK")
                    return;
                Block made;
                made.name = nameOf(head.text(2), central_);
                made.base = head.point(10);
                while (!in.atEnd() && in.next() != "ENDBLK" && in.next() != "ENDSEC")
                    entity(in, made);
                const std::string name = made.name;
                blocks_[name] = std::move(made);
            }

            static void addLine(Block& to, Vec3 a, Vec3 b, Id layer) { to.lines.push_back({a, b, layer}); }

            /// The lines from point to point, and walls over them if the lines have a height.
            static void addPath(Block& to, const std::vector<Vec3>& points, Vec3 height, Id layer, Id material, bool round)
            {
                for (std::size_t i = 0; i + 1 < points.size(); ++i)
                {
                    addLine(to, points[i], points[i + 1], layer);
                    if (height == Vec3{})
                        continue;
                    addLine(to, points[i] + height, points[i + 1] + height, layer);
                    to.sides.push_back({{points[i], points[i + 1], points[i + 1] + height, points[i] + height}, {1, !round, 1, !round}, layer, material});
                }
            }

            /// A part of a circle or an ellipse. @param u, v its half axes
            static std::vector<Vec3> arc(Vec3 center, Vec3 u, Vec3 v, double from, double angle)
            {
                const int pieces = std::max(1, static_cast<int>(std::ceil(std::abs(angle) / (2 * std::numbers::pi) * ROUND - 1e-6)));
                std::vector<Vec3> points;
                for (int i = 0; i <= pieces; ++i)
                {
                    const double a = from + angle * i / pieces;
                    points.push_back(center + u * std::cos(a) + v * std::sin(a));
                }
                return points;
            }
            static double turnFrom(double from, double to)
            {
                const double angle = std::fmod(to - from, 2 * std::numbers::pi);
                return angle <= 1e-9 ? angle + 2 * std::numbers::pi : angle;
            }

            /// Lines between points in a plane, bent where they have a bulge.
            static void addBent(Block& to, const Transform& frame, const std::vector<Vec3>& points, const std::vector<double>& bulges, bool closed, Vec3 height, Id layer, Id material)
            {
                for (std::size_t i = 0; i + (closed ? 0 : 1) < points.size(); ++i)
                {
                    const Vec3 a = points[i], b = points[(i + 1) % points.size()], way = b - a;
                    const double bulge = bulges[i];
                    if (std::abs(bulge) < 1e-9 || length(way) < 1e-12)
                    {
                        addPath(to, {frame.point(a), frame.point(b)}, height, layer, material, false);
                        continue;
                    }
                    const Vec3 center = (a + b) * 0.5 + Vec3{-way.y, way.x, 0} * ((1 - bulge * bulge) / (4 * bulge)), first = a - center;
                    Round one;
                    one.points = arc(frame.point(center), frame.vector(first), frame.vector({-first.y, first.x, 0}), 0, 4 * std::atan(bulge));
                    one.points.back() = frame.point(b);
                    one.center = frame.point(center);
                    one.normal = frame.z;
                    one.radius = length(first);
                    addPath(to, one.points, height, layer, material, true);
                    to.rounds.push_back(std::move(one));
                }
            }

            /// Leaves out corners that are the same as the next one.
            static void addSide(Block& to, const std::vector<Vec3>& points, const std::vector<char>& seen, Id layer, Id material)
            {
                Side one;
                one.layer = layer;
                one.material = material;
                for (std::size_t i = 0; i < points.size(); ++i)
                    if (distance(points[i], points[(i + 1) % points.size()]) > 1e-12)
                    {
                        one.points.push_back(points[i]);
                        one.seen.push_back(seen[i]);
                    }
                if (one.points.size() >= 3)
                    to.sides.push_back(std::move(one));
            }

            void entity(Reader& in, Block& to)
            {
                const Entity one = in.entity();
                std::vector<Entity> corners;
                if (one.kind == "POLYLINE" || (one.kind == "INSERT" && one.whole(66) == 1))
                {
                    while (!in.atEnd() && (in.next() == "VERTEX" || in.next() == "ATTRIB"))
                        corners.push_back(in.entity());
                    if (in.next() == "SEQEND")
                        in.entity();
                }
                // Paper, or not to be seen.
                if (one.whole(67) == 1 || one.whole(60) == 1)
                    return;
                const Id layer = layerOf(one.text(8)), material = materialFor(one);
                const Transform frame = dxf::frameOf(one.point(210, Z_AXIS));
                const Vec3 height = frame.z * one.number(39);
                if (one.kind == "LINE")
                    addPath(to, {one.point(10), one.point(11)}, height, layer, material, false);
                else if (one.kind == "3DFACE")
                {
                    const int hidden = one.whole(70);
                    const Vec3 third = one.point(12);
                    addSide(to, {one.point(10), one.point(11), third, one.point(13, third)}, {(hidden & 1) == 0, (hidden & 2) == 0, (hidden & 4) == 0, (hidden & 8) == 0}, layer, material);
                }
                else if (one.kind == "SOLID" || one.kind == "TRACE")
                {
                    const Vec3 third = one.point(12);
                    addSide(to, {frame.point(one.point(10)), frame.point(one.point(11)), frame.point(one.point(13, third)), frame.point(third)}, {1, 1, 1, 1}, layer, material);
                }
                else if (one.kind == "CIRCLE" || one.kind == "ARC")
                {
                    const double radius = one.number(40), turn = std::numbers::pi / 180;
                    if (!(radius > 0))
                        return;
                    const bool whole = one.kind == "CIRCLE";
                    const double from = whole ? 0 : one.number(50) * turn;
                    Round made;
                    made.center = frame.point(one.point(10));
                    made.normal = frame.z;
                    made.radius = radius;
                    made.whole = whole;
                    made.points = arc(made.center, frame.x * radius, frame.y * radius, from, whole ? 2 * std::numbers::pi : turnFrom(from, one.number(51) * turn));
                    if (whole)
                        made.points.back() = made.points.front();
                    addPath(to, made.points, height, layer, material, true);
                    to.rounds.push_back(std::move(made));
                }
                else if (one.kind == "ELLIPSE")
                {
                    const Vec3 u = one.point(11), v = cross(frame.z, u) * one.number(40, 1);
                    const double from = one.number(41), to_ = one.number(42, 2 * std::numbers::pi);
                    addPath(to, arc(one.point(10), u, v, from, turnFrom(from, to_)), {}, layer, material, true);
                }
                else if (one.kind == "LWPOLYLINE")
                {
                    std::vector<Vec3> points;
                    std::vector<double> bulges;
                    const double z = one.number(38);
                    for (const Group& group : one.groups)
                        if (group.code == 10)
                        {
                            points.push_back({numberOf(group.value).value_or(0), 0, z});
                            bulges.push_back(0);
                        }
                        else if (group.code == 20 && !points.empty())
                            points.back().y = numberOf(group.value).value_or(0);
                        else if (group.code == 42 && !points.empty())
                            bulges.back() = numberOf(group.value).value_or(0);
                    addBent(to, frame, points, bulges, (one.whole(70) & 1) != 0, height, layer, material);
                }
                else if (one.kind == "POLYLINE")
                    polyline(to, one, corners, frame, height, layer, material);
                else if (one.kind == "SPLINE")
                    addPath(to, spline(one), {}, layer, material, true);
                else if (one.kind == "MESH")
                    mesh(to, one, layer, material);
                else if (one.kind == "INSERT")
                    insert(to, one, frame, layer, material);
                else if (one.kind != "ATTDEF" && one.kind != "VIEWPORT" && one.kind != "POINT" && !one.kind.empty())
                    result_.unread.insert(std::string(one.kind.substr(0, 30)));
            }

            static void polyline(Block& to, const Entity& one, const std::vector<Entity>& corners, const Transform& frame, Vec3 height, Id layer, Id material)
            {
                const int flags = one.whole(70);
                std::vector<Vec3> points;
                std::vector<double> bulges;
                if ((flags & 64) != 0)
                {
                    for (const Entity& corner : corners)
                        if (const int kind = corner.whole(70); (kind & 64) != 0)
                            points.push_back(corner.point(10));
                        else if ((kind & 128) != 0)
                        {
                            std::vector<Vec3> loop;
                            std::vector<char> seen;
                            for (int code = 71; code < 75; ++code)
                                if (const int number = corner.whole(code); number != 0 && static_cast<std::size_t>(std::abs(number)) <= points.size())
                                {
                                    loop.push_back(points[static_cast<std::size_t>(std::abs(number)) - 1]);
                                    seen.push_back(number > 0);
                                }
                            if (loop.size() == 2)
                                addLine(to, loop[0], loop[1], layer);
                            else if (loop.size() > 2)
                                addSide(to, loop, seen, layer, material);
                        }
                    return;
                }
                for (const Entity& corner : corners)
                    if ((corner.whole(70) & 16) == 0) // else it only leads a curve
                    {
                        points.push_back(corner.point(10));
                        bulges.push_back(corner.number(42));
                    }
                if ((flags & 16) != 0)
                {
                    // A net of m times n points.
                    const auto m = static_cast<std::size_t>(std::max(0, one.whole(one.whole(75) != 0 ? 73 : 71))), n = static_cast<std::size_t>(std::max(0, one.whole(one.whole(75) != 0 ? 74 : 72)));
                    if (m < 2 || n < 2 || m > points.size() || n > points.size() || m * n > points.size())
                        return;
                    for (std::size_t i = 0; i + ((flags & 1) != 0 ? 0 : 1) < m; ++i)
                        for (std::size_t k = 0; k + ((flags & 32) != 0 ? 0 : 1) < n; ++k)
                        {
                            const auto at = [&](std::size_t x, std::size_t y) { return points[x % m * n + y % n]; };
                            addSide(to, {at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1)}, {1, 1, 1, 1}, layer, material);
                        }
                    return;
                }
                addBent(to, (flags & 8) != 0 ? Transform{} : frame, points, (flags & 8) != 0 ? std::vector<double>(points.size()) : bulges, (flags & 1) != 0, (flags & 8) != 0 ? Vec3{} : height, layer, material);
            }

            static std::vector<Vec3> spline(const Entity& one)
            {
                const auto controls = one.points(10);
                const auto knots = one.numbers(40);
                auto weights = one.numbers(41);
                const auto degree = static_cast<std::size_t>(std::clamp(one.whole(71, 3), 0, 25));
                const std::size_t n = controls.size();
                if (degree < 1 || n < degree + 1 || knots.size() != n + degree + 1 || !std::ranges::is_sorted(knots))
                    return one.points(11);
                if (weights.size() != n || std::ranges::any_of(weights, [](double w) { return !(w > 0); }))
                    weights.assign(n, 1);
                std::vector<Vec3> points;
                const auto at = [&](std::size_t span, double t) {
                    std::vector<std::pair<Vec3, double>> d;
                    for (std::size_t i = 0; i <= degree; ++i)
                        d.emplace_back(controls[span - degree + i] * weights[span - degree + i], weights[span - degree + i]);
                    for (std::size_t r = 1; r <= degree; ++r)
                        for (std::size_t i = degree; i >= r; --i)
                        {
                            const double low = knots[span - degree + i], high = knots[span + 1 + i - r], part = high > low ? (t - low) / (high - low) : 0;
                            d[i] = {d[i - 1].first * (1 - part) + d[i].first * part, d[i - 1].second * (1 - part) + d[i].second * part};
                        }
                    return d[degree].first / d[degree].second;
                };
                constexpr int PIECES = 8;
                for (std::size_t span = degree; span < n; ++span)
                    if (knots[span + 1] > knots[span])
                        for (int k = points.empty() ? 0 : 1; k <= PIECES; ++k)
                            points.push_back(at(span, std::lerp(knots[span], knots[span + 1], static_cast<double>(k) / PIECES)));
                return points;
            }

            static void mesh(Block& to, const Entity& one, Id layer, Id material)
            {
                const auto points = one.points(10);
                std::vector<std::size_t> list;
                bool within = false;
                for (const Group& group : one.groups)
                    if (group.code == 93 || group.code == 94)
                        within = group.code == 93;
                    else if (group.code == 90 && within)
                        list.push_back(static_cast<std::size_t>(std::clamp(numberOf(group.value).value_or(0), 0.0, 1e9)));
                for (std::size_t i = 0; i < list.size(); i += list[i] + 1)
                {
                    std::vector<Vec3> loop;
                    for (std::size_t k = 1; k <= list[i] && i + k < list.size(); ++k)
                        if (list[i + k] < points.size())
                            loop.push_back(points[list[i + k]]);
                    addSide(to, loop, std::vector<char>(loop.size(), 1), layer, material);
                }
            }

            static void insert(Block& to, const Entity& one, const Transform& frame, Id layer, Id material)
            {
                Use use;
                use.block = one.text(2);
                use.layer = layer;
                use.material = material;
                const double angle = one.number(50) * std::numbers::pi / 180;
                const Transform turned = Transform::translation(frame.point(one.point(10))) * frame * Transform::rotation({}, Z_AXIS, angle);
                const Transform scaled{{one.number(41, 1), 0, 0}, {0, one.number(42, 1), 0}, {0, 0, one.number(43, 1)}, {}};
                const int columns = std::clamp(one.whole(70, 1), 1, 1000), rows = std::clamp(one.whole(71, 1), 1, 1000);
                if (columns * rows > 10000)
                    return;
                for (int i = 0; i < columns; ++i)
                    for (int k = 0; k < rows; ++k)
                    {
                        use.at = turned * Transform::translation({i * one.number(44), k * one.number(45), 0}) * scaled;
                        to.uses.push_back(use);
                    }
            }

            // ---- the model -------------------------------------------------------------------------

            const Block* find(const std::string& raw) const
            {
                const auto at = blocks_.find(nameOf(raw, central_));
                return at == blocks_.end() ? nullptr : &at->second;
            }

            const Box& boundsOf(const Block& block, int deep)
            {
                const auto [at, fresh] = boxes_.try_emplace(&block);
                if (!fresh || deep > DEEPEST)
                    return at->second;
                Box box;
                for (const Side& side : block.sides)
                    for (const Vec3 p : side.points)
                        box.add(p);
                for (const Line& line : block.lines)
                {
                    box.add(line.a);
                    box.add(line.b);
                }
                for (const Use& use : block.uses)
                    if (const Block* const what = find(use.block))
                        if (const Box inner = boundsOf(*what, deep + 1); !inner.isEmpty())
                            for (int i = 0; i < 8; ++i)
                                box.add(use.at.point(Vec3{i % 2 == 0 ? inner.low.x : inner.high.x, i / 2 % 2 == 0 ? inner.low.y : inner.high.y, i < 4 ? inner.low.z : inner.high.z} - what->base));
                return boxes_[&block] = box;
            }

            /// Drawings of the land lie where the map has them, hundreds of kilometres from its origin. There nothing could be worked on.
            void moveNearer()
            {
                const Box box = boundsOf(root_, 0);
                if (options_.keepPlace || box.isEmpty())
                    return;
                const Vec3 nearest{std::clamp(0.0, box.low.x, box.high.x), std::clamp(0.0, box.low.y, box.high.y), 0};
                if (length(nearest) > 10 * length(Vec3{box.high.x - box.low.x, box.high.y - box.low.y, 0}) && length(nearest) * options_.unit > 1e5)
                    root_.base = {box.low.x, box.low.y, 0};
            }

            /// Its content as a definition, or nothing if there is none.
            std::shared_ptr<const Definition> definitionOf(const Block& block, int deep)
            {
                if (deep > DEEPEST)
                    throw std::runtime_error("The file is nested too deeply.");
                Definition made;
                made.kind = block.name.starts_with('*') || block.name.empty() ? Definition::Kind::Group : Definition::Kind::Component;
                made.name = made.kind == Definition::Kind::Group ? "Group" : block.name;
                made.mesh = meshOf(block);
                result_.faces += made.mesh.faces.size();
                result_.edges += made.mesh.edges.size();
                for (const Use& use : block.uses)
                {
                    const Block* const what = find(use.block);
                    if (what == nullptr)
                        continue;
                    Transform at = use.at;
                    at.t = (at.t - block.base) * options_.unit;
                    const double size = std::abs(at.determinant()), whole = length(at.x) * length(at.y) * length(at.z);
                    if (!(size > 1e-12) || !(size > 1e-9 * whole) || !(length(at.t) < FARTHEST))
                    {
                        ++result_.skipped;
                        continue;
                    }
                    const Id inner = idOf(*what, deep + 1);
                    if (inner == NONE)
                        continue;
                    Instance one;
                    one.definition = inner;
                    one.at = at;
                    one.layer = use.layer;
                    one.material = use.material;
                    made.instances.add(one);
                }
                if (made.mesh.empty() && made.instances.empty())
                    return nullptr;
                return std::make_shared<const Definition>(std::move(made));
            }

            Id idOf(const Block& block, int deep)
            {
                const auto [at, fresh] = known_.try_emplace(&block, NONE);
                if (!fresh)
                {
                    if (busy_.contains(&block))
                        throw std::runtime_error("The file is damaged: a part of it contains itself.");
                    return at->second;
                }
                busy_.insert(&block);
                const auto made = definitionOf(block, deep);
                busy_.erase(&block);
                return known_[&block] = made == nullptr ? NONE : result_.model.definitions.add(made);
            }

            Mesh meshOf(const Block& block)
            {
                const auto placed = [&](Vec3 p) {
                    const Vec3 there = (p - block.base) * options_.unit;
                    if (std::max({std::abs(there.x), std::abs(there.y), std::abs(there.z)}) > FARTHEST)
                        throw std::runtime_error("The model would be larger than 1000 km. Is the unit right?");
                    return there;
                };
                parts_.clear();
                Part& part = parts_.emplace_back();
                if (block.sides.empty())
                {
                    std::map<Id, std::vector<std::pair<Vec3, Vec3>>> lines;
                    for (const Line& line : block.lines)
                        if (const Vec3 a = placed(line.a), b = placed(line.b); distance(a, b) > TOLERANCE)
                            lines[line.layer].emplace_back(a, b);
                    Mesh::Drawing drawing;
                    drawing.makeFaces = options_.fill;
                    for (const auto& [layer, some] : lines)
                    {
                        drawing.layer = layer;
                        part.mesh.addLines(some, drawing);
                    }
                }
                else
                {
                    places_.clear();
                    const auto corner = [&](Vec3 p) {
                        place(placed(p));
                        return static_cast<int>(places_.size()) - 1;
                    };
                    std::vector<std::array<Id, 2>> seen, unseen;
                    for (const Side& side : block.sides)
                    {
                        material_ = side.material;
                        layer_ = side.layer;
                        std::vector<Corner> corners;
                        for (const Vec3 p : side.points)
                            corners.push_back({corner(p)});
                        addPolygon(corners);
                        for (std::size_t i = 0; i < corners.size(); ++i)
                            (side.seen[i] != 0 ? seen : unseen).push_back({vertex(corners[i].place), vertex(corners[(i + 1) % corners.size()].place)});
                    }
                    for (const Line& line : block.lines)
                    {
                        layer_ = line.layer;
                        if (const Id a = vertex(corner(line.a)), b = vertex(corner(line.b)); a != b)
                            Builder::addLine(a, b);
                    }
                    std::set<Id> shown = part.drawn, hidden;
                    for (const auto& [some, into] : {std::pair{&seen, &shown}, {&unseen, &hidden}})
                        for (const auto& [a, b] : *some)
                            if (const Id e = a == b ? NONE : part.mesh.findEdge(a, b); e != NONE)
                                into->insert(e);
                    finish(part);
                    for (const Id e : hidden)
                        if (!shown.contains(e) && part.mesh.edges.has(e) && part.mesh.edges[e].faces.size() == 2)
                            part.mesh.edges[e].soft = part.mesh.edges[e].smooth = true;
                }
                addRounds(part.mesh, block, placed);
                Mesh mesh = std::move(part.mesh);
                parts_.clear();
                return mesh;
            }

            /// Arcs and circles of which nothing is divided are one thing to the user.
            static void addRounds(Mesh& mesh, const Block& block, const std::function<Vec3(Vec3)>& placed)
            {
                if (block.rounds.empty())
                    return;
                using Cell = std::array<long long, 3>;
                std::map<Cell, std::vector<Id>> near;
                const auto cell = [](Vec3 p) { return Cell{std::llround(p.x / 0.1), std::llround(p.y / 0.1), std::llround(p.z / 0.1)}; };
                for (const Id v : mesh.vertices.ids())
                    near[cell(mesh.position(v))].push_back(v);
                const auto find = [&](Vec3 p) {
                    const Cell middle = cell(p);
                    Id best = NONE;
                    double least = 0.05;
                    for (long long i = -1; i <= 1; ++i)
                        for (long long k = -1; k <= 1; ++k)
                            for (long long l = -1; l <= 1; ++l)
                                if (const auto some = near.find({middle[0] + i, middle[1] + k, middle[2] + l}); some != near.end())
                                    for (const Id v : some->second)
                                        if (const double away = distance(mesh.position(v), p); away < least)
                                        {
                                            least = away;
                                            best = v;
                                        }
                    return best;
                };
                for (const Round& round : block.rounds)
                {
                    std::vector<Id> along;
                    Id last = NONE;
                    for (const Vec3 p : round.points)
                    {
                        const Id v = find(placed(p));
                        if (last != NONE)
                            along.push_back(v == NONE || v == last ? NONE : mesh.findEdge(last, v));
                        last = v;
                    }
                    if (along.size() < 2 || std::ranges::any_of(along, [&](Id e) { return e == NONE || mesh.edges[e].curve != NONE; }))
                        continue;
                    Curve curve;
                    curve.kind = round.whole ? Curve::Kind::Circle : Curve::Kind::Arc;
                    curve.center = placed(round.center);
                    curve.normal = round.normal;
                    curve.radius = distance(curve.center, placed(round.points.front()));
                    curve.segments = static_cast<int>(along.size());
                    const Id made = mesh.curves.add(curve);
                    for (const Id e : along)
                        mesh.edges[e].curve = made;
                }
            }

            DxfOptions options_;
            bool central_ = false;
            Block root_;
            std::map<std::string, Block> blocks_;
            std::map<std::string, Id> layers_;
            std::map<std::array<std::uint8_t, 3>, Id> colors_;
            std::map<const Block*, Id> known_;
            std::map<const Block*, Box> boxes_;
            std::set<const Block*> busy_;
        };
        const std::function<std::optional<Bytes>(const std::string&)> DxfReader::NOBODY;

        std::string_view textOf(const Bytes& data) { return {reinterpret_cast<const char*>(data.data()), data.size()}; }
    }

    std::optional<double> unitOfDxf(const Bytes& data)
    {
        const std::string_view text = textOf(data).substr(0, 200000);
        const auto after = [&](std::string_view what) {
            const auto at = text.find(what);
            return at == std::string_view::npos ? std::string_view{} : text.substr(at + what.size(), 60);
        };
        // Our own files say it in a remark, as the old kind of these files has no other place for it.
        if (const auto own = after("CNA Sketch, one unit is "); !own.empty())
            if (const auto value = numberOf(own.substr(0, own.find(" mm"))); value && *value > 0)
                return value;
        auto rest = after("$INSUNITS");
        const auto line = [&] {
            const auto end = std::min(rest.find('\n'), rest.size());
            const auto one = rest.substr(0, end);
            rest.remove_prefix(std::min(end + 1, rest.size()));
            return one;
        };
        line();
        line(); // 70
        static const std::map<int, double> UNITS{{1, 25.4}, {2, 304.8}, {3, 1609344}, {4, 1}, {5, 10}, {6, 1000}, {7, 1e6}, {8, 2.54e-5}, {9, 0.0254}, {10, 914.4}, {13, 0.001}, {14, 100}};
        const auto known = UNITS.find(static_cast<int>(std::clamp(numberOf(line()).value_or(0), 0.0, 100.0)));
        return known == UNITS.end() ? std::nullopt : std::optional(known->second);
    }

    Imported fromDxf(const Bytes& data, const DxfOptions& options)
    {
        const std::string_view text = textOf(data);
        if (text.starts_with("AutoCAD Binary DXF"))
            throw std::runtime_error("This is a binary DXF file. Save it as text (ASCII) in the program that it comes from.");
        if (text.starts_with("AC10"))
            throw std::runtime_error("This is a DWG file. Save it as DXF in the program that it comes from.");
        return DxfReader(options).read(text.starts_with("\xef\xbb\xbf") ? text.substr(3) : text);
    }
}
