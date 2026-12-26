// SPDX-License-Identifier: MIT
#include "core/Lettering.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <stdexcept>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

namespace sketch::lettering
{
    namespace
    {
        using Library = std::unique_ptr<std::remove_pointer_t<FT_Library>, decltype(&FT_Done_FreeType)>;
        using Face = std::unique_ptr<std::remove_pointer_t<FT_Face>, decltype(&FT_Done_Face)>;

        Library openLibrary()
        {
            FT_Library library = nullptr;
            if (FT_Init_FreeType(&library) != 0)
                throw std::runtime_error("FreeType does not start.");
            return {library, &FT_Done_FreeType};
        }
        Face openFace(FT_Library library, const std::filesystem::path& file, int index)
        {
            FT_Face face = nullptr;
            if (FT_New_Face(library, file.string().c_str(), index, &face) != 0)
                face = nullptr;
            return {face, &FT_Done_Face};
        }

        std::vector<std::filesystem::path> directories()
        {
            std::vector<std::filesystem::path> all;
            const auto add = [&](const char* variable, const char* below) {
                if (const char* base = std::getenv(variable); base != nullptr && *base != 0)
                    all.push_back(std::filesystem::path(base) / below);
            };
#if defined(_WIN32)
            add("WINDIR", "Fonts");
            add("LOCALAPPDATA", "Microsoft/Windows/Fonts");
#elif defined(__APPLE__)
            all.insert(all.end(), {"/System/Library/Fonts", "/Library/Fonts"});
            add("HOME", "Library/Fonts");
#else
            all.insert(all.end(), {"/usr/share/fonts", "/usr/local/share/fonts"});
            add("HOME", ".local/share/fonts");
            add("HOME", ".fonts");
#endif
            return all;
        }

        std::vector<Family> scan()
        {
            const Library library = openLibrary();
            std::map<std::string, std::map<std::string, Style>> found;
            for (const auto& directory : directories())
            {
                std::error_code error;
                for (std::filesystem::recursive_directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
                {
                    std::string extension = it->path().extension().string();
                    std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (extension != ".ttf" && extension != ".otf" && extension != ".ttc")
                        continue;
                    for (int index = 0, count = 1; index < count; ++index)
                    {
                        const Face face = openFace(library.get(), it->path(), index);
                        if (!face)
                            break;
                        count = static_cast<int>(face->num_faces);
                        // Without capital letters a font is one of signs, or for texts that are not written with letters like these.
                        if (!FT_IS_SCALABLE(face.get()) || face->family_name == nullptr || FT_Get_Char_Index(face.get(), 'H') == 0)
                            continue;
                        Style style{face->style_name != nullptr ? face->style_name : "Regular", it->path(), index};
                        auto& place = found[face->family_name][style.name];
                        // The same one on every run, wherever the files are listed first.
                        if (place.file.empty() || style.file < place.file)
                            place = std::move(style);
                    }
                }
            }
            std::vector<Family> all;
            for (auto& [name, styles] : found)
            {
                Family& family = all.emplace_back(Family{name, {}});
                for (auto& [_, style] : styles)
                    family.styles.push_back(std::move(style));
                static constexpr const char* USUAL[] = {"Regular", "Book", "Roman", "Normal", "Medium"};
                const auto rank = [](const Style& style) { return std::ranges::find(USUAL, style.name) - std::begin(USUAL); };
                std::ranges::stable_sort(family.styles, {}, rank);
            }
            return all;
        }

        std::vector<char32_t> decoded(const std::string& text)
        {
            std::vector<char32_t> all;
            for (std::size_t i = 0; i < text.size();)
            {
                const auto first = static_cast<unsigned char>(text[i++]);
                const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
                char32_t c = more == 3 ? first & 0x07U : more == 2 ? first & 0x0FU : more == 1 ? first & 0x1FU : first;
                for (int k = 0; k < more && i < text.size(); ++k)
                    c = c << 6U | (static_cast<unsigned char>(text[i++]) & 0x3FU);
                all.push_back(c);
            }
            return all;
        }

        /// The outline of one letter as closed lines, in units of the font.
        struct Contours
        {
            std::vector<std::vector<Vec2>> all;
            static Vec2 at(const FT_Vector* p) { return {static_cast<double>(p->x), static_cast<double>(p->y)}; }
            void curve(int steps, const auto& point)
            {
                for (int i = 1; i <= steps; ++i)
                    all.back().push_back(point(static_cast<double>(i) / steps));
            }
        };
        Contours contoursOf(FT_Face face, unsigned glyph)
        {
            Contours result;
            if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0 || face->glyph->format != FT_GLYPH_FORMAT_OUTLINE)
                return result;
            FT_Outline_Funcs calls{};
            calls.move_to = [](const FT_Vector* to, void* user) {
                static_cast<Contours*>(user)->all.push_back({Contours::at(to)});
                return 0;
            };
            calls.line_to = [](const FT_Vector* to, void* user) {
                static_cast<Contours*>(user)->all.back().push_back(Contours::at(to));
                return 0;
            };
            calls.conic_to = [](const FT_Vector* by, const FT_Vector* to, void* user) {
                auto& contours = *static_cast<Contours*>(user);
                const Vec2 a = contours.all.back().back(), b = Contours::at(by), c = Contours::at(to);
                contours.curve(4, [&](double t) { return a * ((1 - t) * (1 - t)) + b * (2 * t * (1 - t)) + c * (t * t); });
                return 0;
            };
            calls.cubic_to = [](const FT_Vector* first, const FT_Vector* second, const FT_Vector* to, void* user) {
                auto& contours = *static_cast<Contours*>(user);
                const Vec2 a = contours.all.back().back(), b = Contours::at(first), c = Contours::at(second), d = Contours::at(to);
                contours.curve(6, [&](double t) { return a * std::pow(1 - t, 3) + b * (3 * t * (1 - t) * (1 - t)) + c * (3 * t * t * (1 - t)) + d * (t * t * t); });
                return 0;
            };
            FT_Outline_Decompose(&face->glyph->outline, &calls, &result);
            return result;
        }

        int windingOf(const std::vector<std::vector<Vec2>>& contours, Vec2 p)
        {
            int winding = 0;
            for (const auto& loop : contours)
                for (std::size_t i = 0; i < loop.size(); ++i)
                {
                    const Vec2 a = loop[i], b = loop[(i + 1) % loop.size()];
                    if ((a.y > p.y) == (b.y > p.y) || p.x >= a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x))
                        continue;
                    winding += b.y > a.y ? 1 : -1;
                }
            return winding;
        }

        /// The letter as flat faces whose fronts are above. Contours may cross each other, as they do in some fonts.
        Mesh flat(const std::vector<std::vector<Vec2>>& contours, bool filled)
        {
            Mesh mesh;
            Mesh::Drawing drawing;
            drawing.makeFaces = filled;
            for (const auto& loop : contours)
            {
                std::vector<Vec3> path;
                for (const Vec2 p : loop)
                    path.push_back({p.x, p.y, 0});
                mesh.addPath(path, true, drawing);
            }
            if (!filled)
                return mesh;
            for (const Id f : mesh.faces.ids().list())
            {
                const auto corners = mesh.triangles(f);
                double most = 0;
                Vec3 middle;
                for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                    if (const double area = length(cross(corners[i + 1] - corners[i], corners[i + 2] - corners[i])); area > most)
                    {
                        most = area;
                        middle = (corners[i] + corners[i + 1] + corners[i + 2]) / 3;
                    }
                if (most == 0 || windingOf(contours, {middle.x, middle.y}) == 0)
                    mesh.removeFace(f);
                else if (mesh.faces[f].plane.normal.z < 0)
                    mesh.reverse(f);
            }
            std::vector<Id> inside;
            for (const Id e : mesh.edges.ids())
                if (mesh.edges[e].faces.size() == 2)
                    inside.push_back(e);
            mesh.erase(inside, {});
            for (const Id e : mesh.edges.ids().list())
                if (mesh.edges.has(e) && mesh.edges[e].faces.empty())
                    mesh.removeEdge(e);
            return mesh;
        }

        Mesh raised(const Mesh& flat, double depth)
        {
            Mesh mesh;
            std::map<Id, Id> below, above;
            for (const Id v : flat.vertices.ids())
            {
                below[v] = mesh.addVertex(flat.position(v));
                above[v] = mesh.addVertex(flat.position(v) + Z_AXIS * depth);
            }
            const auto mapped = [](const Loop& loop, std::map<Id, Id>& to, bool turned) {
                Loop result;
                for (const Id v : loop)
                    result.push_back(to[v]);
                if (turned)
                    std::ranges::reverse(result);
                return result;
            };
            for (const Id f : flat.faces.ids())
            {
                const auto& face = flat.faces[f];
                for (const bool turned : {false, true})
                {
                    std::vector<Loop> holes;
                    for (const Loop& hole : face.holes)
                        holes.push_back(mapped(hole, turned ? below : above, turned));
                    mesh.addFace(mapped(face.outer, turned ? below : above, turned), holes);
                }
                std::vector<Loop> loops{face.outer};
                loops.insert(loops.end(), face.holes.begin(), face.holes.end());
                for (const Loop& loop : loops)
                    for (std::size_t i = 0; i < loop.size(); ++i)
                    {
                        const Id before = loop[(i + loop.size() - 1) % loop.size()], a = loop[i], b = loop[(i + 1) % loop.size()];
                        mesh.addFace({below[a], below[b], above[b], above[a]}, {});
                        // Round where the letter is round.
                        const Vec3 in = normalized(flat.position(a) - flat.position(before)), out = normalized(flat.position(b) - flat.position(a));
                        if (const Id edge = mesh.findEdge(below[a], above[a]); edge != NONE && dot(in, out) > 0.8)
                            mesh.edges[edge].soft = mesh.edges[edge].smooth = true;
                    }
            }
            return mesh;
        }
    }

    const std::vector<Family>& families()
    {
        static const std::vector<Family> all = scan();
        return all;
    }

    Model make(const Options& options)
    {
        const Library library = openLibrary();
        const Face face = openFace(library.get(), options.font.file, options.font.index);
        if (!face)
            throw std::runtime_error("The font \"" + options.font.name + "\" cannot be read.");
        if (!(options.height >= 1))
            throw std::runtime_error("The letters have to be at least 1 mm high.");
        double capital = 0;
        if (FT_Load_Char(face.get(), 'H', FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING) == 0)
            capital = static_cast<double>(face->glyph->metrics.horiBearingY);
        if (capital <= 0)
            capital = face->ascender > 0 ? face->ascender : face->units_per_EM;
        const double scale = options.height / capital;

        struct Line
        {
            std::vector<std::pair<unsigned, double>> letters; ///< with where they begin
            double width = 0;
        };
        std::vector<Line> lines(1);
        unsigned before = 0;
        for (const char32_t c : decoded(options.text))
        {
            if (c == U'\r')
                continue;
            if (c == U'\n')
            {
                lines.emplace_back();
                before = 0;
                continue;
            }
            const unsigned glyph = FT_Get_Char_Index(face.get(), c == U'\t' ? U' ' : c);
            Line& line = lines.back();
            if (FT_Vector kerning{}; before != 0 && FT_HAS_KERNING(face.get()) && FT_Get_Kerning(face.get(), before, glyph, FT_KERNING_UNSCALED, &kerning) == 0)
                line.width += static_cast<double>(kerning.x) * scale;
            line.letters.emplace_back(glyph, line.width);
            if (FT_Load_Glyph(face.get(), glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING) == 0)
                line.width += static_cast<double>(face->glyph->metrics.horiAdvance) * scale;
            before = glyph;
        }
        const double widest = std::ranges::max(lines, {}, &Line::width).width, step = face->height > 0 ? face->height * scale : options.height * 1.6;

        Definition root;
        root.kind = Definition::Kind::Model;
        root.glue = Definition::Glue::Any;
        std::map<unsigned, Mesh> known;
        for (std::size_t row = 0; row < lines.size(); ++row)
            for (const auto& [glyph, x] : lines[row].letters)
            {
                auto at = known.find(glyph);
                if (at == known.end())
                {
                    Contours contours = contoursOf(face.get(), glyph);
                    for (auto& loop : contours.all)
                    {
                        // Lines shorter than what the model tells apart are none.
                        std::vector<Vec2> kept;
                        for (const Vec2 p : loop)
                            if (const Vec2 q = p * scale; kept.empty() || length(q - kept.back()) > 4 * TOLERANCE)
                                kept.push_back(q);
                        while (kept.size() > 1 && length(kept.front() - kept.back()) <= 4 * TOLERANCE)
                            kept.pop_back();
                        loop = std::move(kept);
                    }
                    std::erase_if(contours.all, [](const auto& loop) { return loop.size() < 3; });
                    Mesh letter = flat(contours.all, options.filled);
                    if (options.filled && options.depth > TOLERANCE)
                        letter = raised(letter, options.depth);
                    at = known.emplace(glyph, std::move(letter)).first;
                }
                const double left = options.align == Options::Align::Left ? 0 : (widest - lines[row].width) * (options.align == Options::Align::Center ? 0.5 : 1);
                if (!at->second.empty())
                    root.mesh.insert(at->second, Transform::translation({left + x, static_cast<double>(lines.size() - 1 - row) * step, 0}), false);
            }
        if (root.mesh.empty())
            throw std::runtime_error("There are no letters in this text.");
        Model model;
        model.title = options.text.substr(0, options.text.find('\n'));
        model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
        return model;
    }
}
