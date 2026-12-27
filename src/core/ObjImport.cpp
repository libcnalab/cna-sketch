// SPDX-License-Identifier: MIT
#include "core/ObjImport.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>

#include "core/ImportBuilder.hpp"

namespace sketch::imports
{
    namespace
    {
        std::string_view trimmed(std::string_view s)
        {
            const auto from = s.find_first_not_of(" \t\r");
            return from == std::string_view::npos ? std::string_view{} : s.substr(from, s.find_last_not_of(" \t\r") - from + 1);
        }
        /// Takes the next word off a line.
        std::string_view word(std::string_view& line)
        {
            line = trimmed(line);
            const auto end = std::min(line.find_first_of(" \t"), line.size());
            const std::string_view first = line.substr(0, end);
            line = trimmed(line.substr(end));
            return first;
        }
        double number(std::string_view text, double otherwise = 0)
        {
            if (text.starts_with('+'))
                text.remove_prefix(1);
            double value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            return error == std::errc{} && std::isfinite(value) ? value : otherwise;
        }
        /// Calls back for every line that is not empty; one that ends with a backslash goes on with the next.
        void eachLine(const Bytes& data, const std::function<void(std::string_view)>& what)
        {
            const std::string_view all(reinterpret_cast<const char*>(data.data()), data.size());
            std::string joined;
            for (std::size_t at = 0; at < all.size();)
            {
                const auto end = std::min(all.find('\n', at), all.size());
                std::string_view line = trimmed(all.substr(at, end - at));
                at = end + 1;
                if (line.ends_with('\\'))
                {
                    joined += std::string(line.substr(0, line.size() - 1)) + " ";
                    continue;
                }
                if (!joined.empty())
                {
                    joined += line;
                    what(trimmed(joined));
                    joined.clear();
                }
                else if (!line.empty() && line.front() != '#')
                    what(line);
            }
        }

        class Reader final : Builder
        {
        public:
            Reader(const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string&)>& beside) : Builder(options.merge, beside), options_(options) {}

            Imported read(const Bytes& data)
            {
                parts_.emplace_back();
                eachLine(data, [&](std::string_view line) { take(line); });
                std::erase_if(parts_, [](const Part& part) { return part.mesh.empty(); });
                if (parts_.empty())
                    throw std::runtime_error("There are no faces and no lines in this file.");
                Definition root;
                root.kind = Definition::Kind::Model;
                for (Part& part : parts_)
                {
                    finish(part);
                    result_.faces += part.mesh.faces.size();
                    if (parts_.size() == 1)
                    {
                        root.mesh = std::move(part.mesh);
                        break;
                    }
                    Definition group;
                    group.kind = Definition::Kind::Group;
                    group.name = part.name.empty() ? "Group" : part.name;
                    group.mesh = std::move(part.mesh);
                    Instance one;
                    one.definition = result_.model.definitions.add(std::make_shared<const Definition>(std::move(group)));
                    root.instances.add(one);
                }
                result_.model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
                return std::move(result_);
            }

        private:
            void take(std::string_view line)
            {
                const std::string_view what = word(line);
                if (what == "v")
                {
                    Vec3 p;
                    for (double* const at : {&p.x, &p.y, &p.z})
                        *at = number(word(line)) * options_.unit;
                    place(turned(p));
                }
                else if (what == "vt")
                {
                    const double u = number(word(line));
                    textured_.push_back({u, number(word(line))});
                }
                else if (what == "vn")
                {
                    Vec3 n;
                    for (double* const at : {&n.x, &n.y, &n.z})
                        *at = number(word(line));
                    normals_.push_back(normalized(turned(n)));
                }
                else if (what == "f")
                    face(line);
                else if (what == "l")
                {
                    Id before = NONE;
                    while (!line.empty())
                    {
                        const Id v = vertex(corner(word(line)).place);
                        if (before != NONE && v != NONE && before != v)
                            addLine(before, v);
                        before = v;
                    }
                }
                else if (what == "o" || what == "g")
                {
                    // Many programs write both for the same thing.
                    if (parts_.back().mesh.empty())
                        parts_.pop_back();
                    parts_.emplace_back().name = std::string(line);
                }
                else if (what == "s")
                    smoothing_ = line == "off" ? 0 : static_cast<int>(number(line));
                else if (what == "usemtl")
                    material_ = materialOf(std::string(line));
                else if (what == "mtllib")
                    library(std::string(line));
            }

            [[nodiscard]] Vec3 turned(Vec3 v) const { return options_.yUp ? Vec3{v.x, -v.z, v.y} : v; }

            Corner corner(std::string_view text) const
            {
                Corner result;
                const std::array<std::pair<int*, std::size_t>, 3> fields{{{&result.place, places_.size()}, {&result.texture, textured_.size()}, {&result.normal, normals_.size()}}};
                for (const auto& [field, count] : fields)
                {
                    const auto end = std::min(text.find('/'), text.size());
                    int n = 0;
                    if (const auto [_, error] = std::from_chars(text.data(), text.data() + end, n); error == std::errc{} && n != 0)
                    {
                        // Counted from 1, or backwards from the last one so far.
                        const long long at = n > 0 ? n - 1LL : static_cast<long long>(count) + n;
                        if (at >= 0 && at < static_cast<long long>(count))
                            *field = static_cast<int>(at);
                    }
                    text = end < text.size() ? text.substr(end + 1) : std::string_view{};
                }
                return result;
            }

            void face(std::string_view line)
            {
                std::vector<Corner> corners;
                while (!line.empty())
                    corners.push_back(corner(word(line)));
                addPolygon(corners);
            }

            void library(const std::string& name)
            {
                const auto data = file(name);
                if (!data)
                    return;
                Id now = NONE;
                eachLine(*data, [&](std::string_view line) {
                    const std::string_view what = word(line);
                    if (what == "newmtl")
                    {
                        now = materialOf(std::string(line));
                        return;
                    }
                    if (now == NONE)
                        return;
                    Material& material = result_.model.materials[now];
                    const auto part = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
                    if (what == "Kd" && material.texture.empty())
                    {
                        const double r = number(word(line)), g = number(word(line), r), b = number(word(line), r);
                        material.color = {part(r), part(g), part(b), material.color.a};
                    }
                    else if (what == "d" || what == "Tr")
                    {
                        std::string_view value = word(line);
                        if (value == "-halo")
                            value = word(line);
                        material.color.a = part(what == "d" ? number(value, 1) : 1 - number(value));
                    }
                    else if (what == "map_Kd")
                    {
                        // Options come first; a name may have spaces if there are none.
                        std::string picture(line);
                        if (picture.starts_with('-'))
                            picture = picture.substr(picture.find_last_of(" \t") + 1);
                        std::ranges::replace(picture, '\\', '/');
                        texture(material, picture);
                    }
                });
            }

            const ObjOptions options_;
        };
    }

    Imported fromObj(const Bytes& data, const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string& name)>& beside)
    {
        if (!(options.unit > 0))
            throw std::runtime_error("The unit has to be larger than nothing.");
        return Reader(options, beside).read(data);
    }
}
