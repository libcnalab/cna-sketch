// SPDX-License-Identifier: MIT
#include "core/File.hpp"

#include <array>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/Zip.hpp"

namespace sketch::file
{
    using nlohmann::json;
    using Json = nlohmann::ordered_json;

    namespace
    {
        // ---- small things --------------------------------------------------------------------------
        Json out(Vec2 p) { return {p.x, p.y}; }
        Json out(Vec3 v) { return Json::array({v.x, v.y, v.z}); }
        Vec3 vec3(const json& j) { return {j.at(0).get<double>(), j.at(1).get<double>(), j.at(2).get<double>()}; }
        Json out(Color c)
        {
            constexpr char digits[] = "0123456789abcdef";
            std::string text = "#";
            for (const std::uint8_t part : {c.r, c.g, c.b, c.a})
            {
                text += digits[part >> 4U];
                text += digits[part & 15U];
            }
            return text;
        }
        Color color(const json& j)
        {
            const auto text = j.get<std::string>();
            if (text.size() != 9 || text[0] != '#' || text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
                throw std::runtime_error("\"" + text + "\" is not a colour");
            const auto part = [&](std::size_t i) { return static_cast<std::uint8_t>(std::stoi(text.substr(1 + 2 * i, 2), nullptr, 16)); };
            return {part(0), part(1), part(2), part(3)};
        }
        Json out(const Transform& t) { return Json::array({t.x.x, t.x.y, t.x.z, t.y.x, t.y.y, t.y.z, t.z.x, t.z.y, t.z.z, t.t.x, t.t.y, t.t.z}); }
        Transform transform(const json& j)
        {
            const auto at = [&](std::size_t i) { return Vec3{j.at(i).get<double>(), j.at(i + 1).get<double>(), j.at(i + 2).get<double>()}; };
            return {at(0), at(3), at(6), at(9)};
        }
        Transform rigidTransform(const json& j)
        {
            const Transform t = transform(j);
            if (length(cross(t.x, t.y)) < 1e-9)
                throw std::runtime_error("The axes have no directions");
            Transform result = rigid(t);
            result.z = cross(result.x, result.y);
            return result;
        }
        /// Writes a value only where it is not the usual one, so that files stay small and readable.
        template <typename T, typename U = T>
        void put(Json& to, const char* key, const T& value, const U& usual = T{})
        {
            if (!(value == usual))
                to[key] = value;
        }
        template <typename T>
        void get(const json& from, const char* key, T& value)
        {
            if (const auto it = from.find(key); it != from.end())
                value = it->template get<T>();
        }
        void get(const json& from, const char* key, Color& value)
        {
            if (const auto it = from.find(key); it != from.end())
                value = color(*it);
        }
        void get(const json& from, const char* key, Vec3& value)
        {
            if (const auto it = from.find(key); it != from.end())
                value = vec3(*it);
        }
        void get(const json& from, const char* key, Vec2& value)
        {
            if (const auto it = from.find(key); it != from.end())
                value = {it->at(0).get<double>(), it->at(1).get<double>()};
        }

        template <typename Enum, std::size_t N>
        struct Names
        {
            std::array<const char*, N> names;
            [[nodiscard]] const char* operator()(Enum value) const { return names.at(static_cast<std::size_t>(value)); }
            void read(const json& from, const char* key, Enum& value) const
            {
                const auto it = from.find(key);
                if (it == from.end())
                    return;
                const auto text = it->template get<std::string>();
                for (std::size_t i = 0; i < N; ++i)
                    if (text == names[i])
                    {
                        value = static_cast<Enum>(i);
                        return;
                    }
                throw std::runtime_error("\"" + text + "\" is not a known " + key);
            }
        };
        constexpr Names<Curve::Kind, 4> CURVES{{"freehand", "arc", "circle", "polygon"}};
        constexpr Names<Definition::Kind, 3> KINDS{{"model", "group", "component"}};
        constexpr Names<Definition::Glue, 5> GLUES{{"none", "any", "horizontal", "vertical", "sloped"}};
        constexpr Names<Style::Faces, 5> FACES{{"wireframe", "hiddenLine", "shaded", "textured", "monochrome"}};
        constexpr Names<Style::EdgeColors, 3> EDGE_COLORS{{"same", "byMaterial", "byAxis"}};
        constexpr Names<Watermark::Fit, 4> FITS{{"stretch", "whole", "tile", "place"}};
        constexpr Names<Dimension::Where, 3> WHERES{{"middle", "start", "end"}};
        constexpr Names<Note::Leader, 3> LEADERS{{"fixed", "view", "none"}};
        constexpr Names<Dimension::Kind, 3> DIMENSIONS{{"linear", "radius", "diameter"}};
        constexpr Names<Notation::End, 5> ENDS{{"none", "slash", "dot", "arrow", "openArrow"}};
        void putWriting(Json& one, const OwnWriting& own)
        {
            if (own.font)
                one["font"] = *own.font;
            if (own.size)
                one["size"] = *own.size;
            if (own.color)
                one["color"] = out(*own.color);
        }
        void getWriting(const json& one, OwnWriting& own)
        {
            if (one.contains("font"))
                get(one, "font", own.font.emplace());
            if (one.contains("size"))
            {
                get(one, "size", own.size.emplace());
                own.size = std::clamp(*own.size, 6, 96);
            }
            if (one.contains("color"))
                get(one, "color", own.color.emplace());
        }
        constexpr Names<Notation::Place, 4> PLACES{{"level", "above", "within", "beyond"}};
        constexpr Names<Units::Length, 6> LENGTHS{{"mm", "cm", "m", "in", "ft", "ft-in"}};

        /// Indices without gaps for what is stored with gaps.
        template <typename T>
        std::map<Id, Id> numbered(const Slots<T>& slots)
        {
            std::map<Id, Id> numbers;
            for (const Id id : slots.ids())
                numbers.emplace(id, static_cast<Id>(numbers.size()));
            return numbers;
        }
        struct Numbers
        {
            std::map<Id, Id> definitions, materials, layers;
            std::vector<std::pair<std::uint64_t, std::size_t>> scenes; ///< the marks of those that keep what is hidden
        };
        void putHidden(Json& to, const Hiding& hidden, const Numbers& numbers)
        {
            put(to, "hidden", hidden.now);
            Json scenes = Json::array();
            if (hidden.scenes != 0)
                for (const auto& [bit, scene] : numbers.scenes)
                    if (hidden.scenes & bit)
                        scenes.push_back(scene);
            if (!scenes.empty())
                to["hiddenIn"] = std::move(scenes);
        }
        void putId(Json& to, const char* key, Id id, const std::map<Id, Id>& numbers)
        {
            if (const auto it = numbers.find(id); it != numbers.end())
                to[key] = it->second;
        }
        void putLayer(Json& to, Id layer, const Numbers& numbers)
        {
            if (const auto it = numbers.layers.find(layer); it != numbers.layers.end() && it->second != 0)
                to["layer"] = it->second;
        }

        // ---- writing -------------------------------------------------------------------------------
        Json out(const Mesh& mesh, const Numbers& numbers)
        {
            const auto vertexOf = numbered(mesh.vertices);
            const auto curveOf = numbered(mesh.curves);
            // Members of an ordered object move when another is added, so they are put together at the end.
            Json vertices = Json::array(), edges = Json::array(), faces = Json::array(), curves = Json::array();
            for (const Id v : mesh.vertices.ids())
                vertices.push_back(out(mesh.position(v)));
            for (const Id e : mesh.edges.ids())
            {
                const Edge& edge = mesh.edges[e];
                Json one = Json::array({vertexOf.at(edge.a), vertexOf.at(edge.b)}), more = Json::object();
                put(more, "soft", edge.soft);
                put(more, "smooth", edge.smooth);
                putHidden(more, edge.hidden, numbers);
                putId(more, "curve", edge.curve, curveOf);
                putId(more, "material", edge.material, numbers.materials);
                putLayer(more, edge.layer, numbers);
                if (!more.empty())
                    one.push_back(std::move(more));
                edges.push_back(std::move(one));
            }
            for (const Id f : mesh.faces.ids())
            {
                const Face& face = mesh.faces[f];
                Json one = Json::object(), loops = Json::array();
                const auto add = [&](const Loop& loop) {
                    Json l = Json::array();
                    for (const Id v : loop)
                        l.push_back(vertexOf.at(v));
                    loops.push_back(std::move(l));
                };
                add(face.outer);
                for (const auto& hole : face.holes)
                    add(hole);
                one["loops"] = std::move(loops);
                putId(one, "front", face.look.front, numbers.materials);
                putId(one, "back", face.look.back, numbers.materials);
                putLayer(one, face.look.layer, numbers);
                putHidden(one, face.look.hidden, numbers);
                put(one, "castsShadows", face.look.castsShadows, true);
                put(one, "receivesShadows", face.look.receivesShadows, true);
                for (const bool back : {false, true})
                    if (const auto& placement = back ? face.look.backPlacement : face.look.frontPlacement)
                    {
                        const std::span<const double> numbers9(placement->m);
                        one[back ? "backPlacement" : "frontPlacement"] = std::vector<double>(numbers9.begin(), numbers9.begin() + (placement->isBent() ? 9 : 6));
                        put(one, back ? "backProjected" : "frontProjected", placement->projected);
                    }
                faces.push_back(std::move(one));
            }
            for (const Id c : mesh.curves.ids())
            {
                const Curve& curve = mesh.curves[c];
                Json one = {{"kind", CURVES(curve.kind)}};
                if (curve.kind != Curve::Kind::Freehand)
                    one.update({{"center", out(curve.center)}, {"normal", out(curve.normal)}, {"radius", curve.radius}, {"segments", curve.segments}});
                curves.push_back(std::move(one));
            }
            Json j = {{"vertices", std::move(vertices)}, {"edges", std::move(edges)}, {"faces", std::move(faces)}};
            if (!curves.empty())
                j["curves"] = std::move(curves);
            return j;
        }

        Json out(const Definition& d, const Numbers& numbers)
        {
            Json j = {{"kind", KINDS(d.kind)}};
            put(j, "name", d.name);
            put(j, "description", d.description);
            put(j, "facesCamera", d.facesCamera);
            put(j, "shadowsFaceSun", d.shadowsFaceSun, true);
            if (d.glue != Definition::Glue::None)
                j["glue"] = GLUES(d.glue);
            put(j, "cutsOpening", d.cutsOpening);
            put(j, "picture", d.isPicture);
            if (!d.mesh.empty())
                j["mesh"] = out(d.mesh, numbers);
            for (const Id i : d.instances.ids())
            {
                const Instance& instance = d.instances[i];
                Json one = {{"definition", numbers.definitions.at(instance.definition)}, {"at", out(instance.at)}};
                put(one, "name", instance.name);
                putId(one, "material", instance.material, numbers.materials);
                putLayer(one, instance.layer, numbers);
                putHidden(one, instance.hidden, numbers);
                put(one, "locked", instance.locked);
                put(one, "castsShadows", instance.castsShadows, true);
                put(one, "receivesShadows", instance.receivesShadows, true);
                put(one, "glued", instance.glued);
                j["instances"].push_back(std::move(one));
            }
            for (const Id g : d.guides.ids())
            {
                Json one = {{"point", out(d.guides[g].point)}};
                if (d.guides[g].isLine())
                    one["direction"] = out(d.guides[g].direction);
                if (d.guides[g].from)
                    one["from"] = out(*d.guides[g].from);
                putHidden(one, d.guides[g].hidden, numbers);
                j["guides"].push_back(std::move(one));
            }
            for (const Id n : d.notes.ids())
            {
                const Note& note = d.notes[n];
                Json one = {{"text", note.text}};
                if (note.onScreen)
                    one["place"] = Json::array({note.place.x, note.place.y});
                else
                    one.update({{"anchor", out(note.anchor)}, {"offset", out(note.offset)}});
                if (note.end)
                    one["end"] = ENDS(*note.end);
                if (note.leader != Note::Leader::Fixed)
                    one["leader"] = LEADERS(note.leader);
                if (note.leader == Note::Leader::View)
                    one["beside"] = out(note.beside);
                putWriting(one, note.own);
                putLayer(one, note.layer, numbers);
                putHidden(one, note.hidden, numbers);
                j["texts"].push_back(std::move(one));
            }
            for (const Id n : d.dimensions.ids())
            {
                const Dimension& dimension = d.dimensions[n];
                Json one = {{"from", out(dimension.a)}, {"to", out(dimension.b)}, {"offset", out(dimension.offset)}};
                put(one, "text", dimension.text);
                if (dimension.kind != Dimension::Kind::Linear)
                    one["kind"] = DIMENSIONS(dimension.kind);
                if (dimension.where != Dimension::Where::Middle)
                    one["textAt"] = WHERES(dimension.where);
                if (dimension.end)
                    one["end"] = ENDS(*dimension.end);
                if (dimension.place)
                    one["place"] = PLACES(*dimension.place);
                putWriting(one, dimension.own);
                putLayer(one, dimension.layer, numbers);
                putHidden(one, dimension.hidden, numbers);
                j["dimensions"].push_back(std::move(one));
            }
            for (const Id s : d.sections.ids())
            {
                const Section& section = d.sections[s];
                Json one = {{"normal", out(section.plane.normal)}, {"center", out(section.center)}, {"size", section.size}};
                put(one, "name", section.name);
                put(one, "active", section.active);
                putLayer(one, section.layer, numbers);
                putHidden(one, section.hidden, numbers);
                j["sections"].push_back(std::move(one));
            }
            return j;
        }

        Json out(const Camera& c)
        {
            Json j = {{"eye", out(c.eye)}, {"target", out(c.target)}, {"up", out(c.up)}, {"perspective", c.perspective}};
            j[c.perspective ? "fieldOfView" : "height"] = c.perspective ? c.fieldOfView : c.height;
            if (c.perspective && c.twoPoint)
                j["shift"] = c.shift;
            if (c.perspective && c.aspect > 0)
                j["photo"] = {{"aspect", c.aspect}, {"enlarged", c.enlarged}, {"middle", out(c.moved)}};
            return j;
        }
        Json out(const PhotoMatch& m)
        {
            const auto lines = [](const std::array<PhotoMatch::Line, 2>& two) {
                Json all = Json::array();
                for (const auto& line : two)
                    all.push_back({out(line[0]), out(line[1])});
                return all;
            };
            Json j = {{"texture", m.texture}, {"aspect", m.aspect}, {"red", lines(m.red)}, {"green", lines(m.green)}, {"origin", out(m.origin)}, {"distance", m.distance}, {"spacing", m.spacing}, {"grid", m.grid}, {"cover", m.cover}};
            put(j, "turned", m.turned, false);
            return j;
        }
        Json out(const Style& s)
        {
            const Style usual;
            Json j = {{"faces", FACES(s.faces)}};
            const auto flag = [&](const char* key, bool Style::*member) { put(j, key, s.*member, usual.*member); };
            flag("xray", &Style::xray);
            flag("edges", &Style::edges);
            flag("backEdges", &Style::backEdges);
            flag("profiles", &Style::profiles);
            flag("depthCue", &Style::depthCue);
            flag("extension", &Style::extension);
            flag("endpoints", &Style::endpoints);
            flag("jitter", &Style::jitter);
            flag("sky", &Style::showSky);
            flag("ground", &Style::showGround);
            if (s.showGround)
                j["groundFromBelow"] = s.groundFromBelow; // always: without it the ground is one of old
            flag("axes", &Style::showAxes);
            flag("guides", &Style::showGuides);
            flag("hiddenGeometry", &Style::showHidden);
            flag("sectionPlanes", &Style::showSections);
            flag("sectionCuts", &Style::sectionCuts);
            flag("colorByLayer", &Style::colorByLayer);
            put(j, "profileWidth", s.profileWidth, usual.profileWidth);
            put(j, "extensionLength", s.extensionLength, usual.extensionLength);
            put(j, "depthCueWidth", s.depthCueWidth, usual.depthCueWidth);
            put(j, "endpointLength", s.endpointLength, usual.endpointLength);
            put(j, "sectionCutWidth", s.sectionCutWidth, usual.sectionCutWidth);
            flag("transparency", &Style::transparency);
            flag("showWatermarks", &Style::showWatermarks);
            if (s.edgeColors != usual.edgeColors)
                j["edgeColors"] = EDGE_COLORS(s.edgeColors);
            j["colors"] = {{"edge", out(s.edge)}, {"front", out(s.front)}, {"back", out(s.back)}, {"background", out(s.background)}, {"sky", out(s.sky)}, {"ground", out(s.ground)},
                           {"selected", out(s.selected)}, {"locked", out(s.locked)}, {"guides", out(s.guides)}, {"inactiveSection", out(s.inactiveSection)}, {"activeSection", out(s.activeSection)}, {"sectionCut", out(s.sectionCut)}};
            for (const Watermark& mark : s.watermarks)
            {
                Json one = {{"name", mark.name}, {"texture", mark.texture}, {"fit", FITS(mark.fit)}, {"opacity", mark.opacity}};
                put(one, "inFront", mark.inFront);
                if (mark.fit == Watermark::Fit::Tile || mark.fit == Watermark::Fit::Place)
                    one["scale"] = mark.scale;
                if (mark.fit == Watermark::Fit::Place)
                    one["place"] = Json::array({mark.x, mark.y});
                j["watermarks"].push_back(std::move(one));
            }
            return j;
        }
        Json out(const NamedStyle& s)
        {
            Json j = {{"name", s.name}};
            put(j, "description", s.description);
            j["style"] = out(s.style);
            return j;
        }
        Json out(const Material& material)
        {
            Json j = {{"name", material.name}, {"color", out(material.color)}};
            if (!material.texture.empty())
                j.update({{"texture", material.texture}, {"width", material.width}, {"height", material.height}});
            if (material.isTinted())
                j["textureColor"] = out(*material.base);
            put(j, "colorize", material.colorize);
            return j;
        }
        Json out(const Shadows& s)
        {
            return {{"shown", s.shown}, {"onFaces", s.onFaces}, {"onGround", s.onGround}, {"useSunForShading", s.useSunForShading}, {"fromEdges", s.fromEdges}, {"month", s.month}, {"day", s.day}, {"minute", s.minute},
                    {"latitude", s.latitude}, {"longitude", s.longitude}, {"zone", s.zone}, {"north", s.north}, {"light", s.light}, {"dark", s.dark}};
        }
        Json out(const Fog& f) { return {{"shown", f.shown}, {"from", f.from}, {"to", f.to}, {"useBackground", f.useBackground}, {"color", out(f.color)}}; }

        std::string pictureName(const std::string& texture) { return "textures/" + texture; }
        std::string scenePicture(std::size_t scene) { return "scenes/" + std::to_string(scene + 1) + ".png"; }
        Bytes bytes(const std::string& text) { return Bytes(text.begin(), text.end()); }

        // ---- reading -------------------------------------------------------------------------------
        void read(const json& j, Camera& c)
        {
            get(j, "eye", c.eye);
            get(j, "target", c.target);
            get(j, "up", c.up);
            get(j, "perspective", c.perspective);
            get(j, "fieldOfView", c.fieldOfView);
            get(j, "height", c.height);
            c.twoPoint = j.contains("shift") && c.perspective;
            get(j, "shift", c.shift);
            c.shift = c.twoPoint ? std::clamp(c.shift, -20.0, 20.0) : 0;
            c.fieldOfView = std::clamp(c.fieldOfView, 1.0, 120.0);
            if (const auto photo = j.find("photo"); photo != j.end() && c.perspective)
            {
                get(*photo, "aspect", c.aspect);
                get(*photo, "enlarged", c.enlarged);
                get(*photo, "middle", c.moved);
                c.aspect = c.aspect > 0 ? std::clamp(c.aspect, 0.01, 100.0) : 0;
                c.enlarged = std::clamp(c.enlarged, 0.05, 1000.0);
            }
            if (distance(c.eye, c.target) < 1e-6 || !(c.height > 0))
                c = {};
        }
        void read(const json& j, PhotoMatch& m)
        {
            get(j, "texture", m.texture);
            get(j, "aspect", m.aspect);
            for (auto* const two : {&m.red, &m.green})
                if (const auto lines = j.find(two == &m.red ? "red" : "green"); lines != j.end())
                    for (std::size_t i = 0; i < 4; ++i)
                    {
                        const auto& place = lines->at(i / 2).at(i % 2);
                        (*two)[i / 2][i % 2] = {place.at(0).get<double>(), place.at(1).get<double>()};
                    }
            get(j, "origin", m.origin);
            get(j, "distance", m.distance);
            get(j, "spacing", m.spacing);
            get(j, "grid", m.grid);
            get(j, "turned", m.turned);
            get(j, "cover", m.cover);
            m.cover = std::clamp(m.cover, 0, 100);
            if (!(m.aspect > 0) || !(m.distance > 0) || !(m.spacing > 0))
                throw std::runtime_error("the size of a photo has to be more than nothing");
        }
        void read(const json& j, Style& s)
        {
            FACES.read(j, "faces", s.faces);
            EDGE_COLORS.read(j, "edgeColors", s.edgeColors);
            get(j, "xray", s.xray);
            get(j, "edges", s.edges);
            get(j, "backEdges", s.backEdges);
            get(j, "profiles", s.profiles);
            get(j, "depthCue", s.depthCue);
            get(j, "extension", s.extension);
            get(j, "endpoints", s.endpoints);
            get(j, "jitter", s.jitter);
            get(j, "sky", s.showSky);
            get(j, "ground", s.showGround);
            get(j, "axes", s.showAxes);
            get(j, "guides", s.showGuides);
            get(j, "hiddenGeometry", s.showHidden);
            get(j, "sectionPlanes", s.showSections);
            get(j, "sectionCuts", s.sectionCuts);
            get(j, "colorByLayer", s.colorByLayer);
            get(j, "profileWidth", s.profileWidth);
            get(j, "extensionLength", s.extensionLength);
            get(j, "depthCueWidth", s.depthCueWidth);
            get(j, "endpointLength", s.endpointLength);
            get(j, "sectionCutWidth", s.sectionCutWidth);
            get(j, "transparency", s.transparency);
            get(j, "showWatermarks", s.showWatermarks);
            s.endpointLength = std::clamp(s.endpointLength, 1, 50);
            s.sectionCutWidth = std::clamp(s.sectionCutWidth, 1, 50);
            s.profileWidth = std::clamp(s.profileWidth, 1, 50);
            s.extensionLength = std::clamp(s.extensionLength, 1, 50);
            s.depthCueWidth = std::clamp(s.depthCueWidth, 1, 50);
            if (const auto colors = j.find("colors"); colors != j.end())
            {
                get(*colors, "edge", s.edge);
                get(*colors, "front", s.front);
                get(*colors, "back", s.back);
                get(*colors, "background", s.background);
                get(*colors, "sky", s.sky);
                get(*colors, "ground", s.ground);
                s.sectionCut = s.edge; // as it was before it had a colour of its own
                get(*colors, "selected", s.selected);
                get(*colors, "locked", s.locked);
                get(*colors, "guides", s.guides);
                get(*colors, "inactiveSection", s.inactiveSection);
                get(*colors, "activeSection", s.activeSection);
                get(*colors, "sectionCut", s.sectionCut);
            }
            if (const auto below = j.find("groundFromBelow"); below != j.end())
                get(j, "groundFromBelow", s.groundFromBelow);
            else if (s.showGround)
            {
                // It was only painted behind the model, which is what the background does.
                const auto mixed = [&](std::uint8_t from, std::uint8_t to) { return static_cast<std::uint8_t>(from + (to - from) * s.ground.a / 255); };
                s.background = {mixed(s.background.r, s.ground.r), mixed(s.background.g, s.ground.g), mixed(s.background.b, s.ground.b), 255};
                s.showGround = false;
            }
            if (const auto marks = j.find("watermarks"); marks != j.end())
                for (const auto& one : *marks)
                {
                    Watermark mark;
                    get(one, "name", mark.name);
                    get(one, "texture", mark.texture);
                    get(one, "inFront", mark.inFront);
                    get(one, "opacity", mark.opacity);
                    get(one, "scale", mark.scale);
                    FITS.read(one, "fit", mark.fit);
                    if (const auto place = one.find("place"); place != one.end())
                    {
                        mark.x = std::clamp(place->at(0).get<double>(), 0.0, 1.0);
                        mark.y = std::clamp(place->at(1).get<double>(), 0.0, 1.0);
                    }
                    mark.opacity = std::clamp(mark.opacity, 0, 100);
                    mark.scale = std::clamp(mark.scale, 0.01, 1.0);
                    s.watermarks.push_back(std::move(mark));
                }
        }
        void read(const json& j, NamedStyle& s)
        {
            get(j, "name", s.name);
            get(j, "description", s.description);
            read(j.at("style"), s.style);
        }
        void read(const json& j, Material& material)
        {
            get(j, "name", material.name);
            get(j, "color", material.color);
            get(j, "texture", material.texture);
            get(j, "width", material.width);
            get(j, "height", material.height);
            get(j, "colorize", material.colorize);
            if (Color base; j.contains("textureColor"))
            {
                get(j, "textureColor", base);
                material.base = base;
            }
            if (!(material.width > 0) || !(material.height > 0))
                material.width = material.height = 1000;
        }

        Bytes dump(const Json& what, int indent)
        {
            // Names and texts of the user may have come from anywhere; what is not UTF-8 is replaced, not refused.
            return bytes(what.dump(indent, ' ', false, Json::error_handler_t::replace));
        }
        bool hasBentTexture(const Model& model)
        {
            const auto bent = [](const std::optional<Placement>& placement) { return placement && placement->isBent(); };
            for (const Id d : model.definitions.ids())
                for (const Id f : model.definition(d).mesh.faces.ids())
                    if (const FaceLook& look = model.definition(d).mesh.faces[f].look; bent(look.frontPlacement) || bent(look.backPlacement))
                        return true;
            return false;
        }
        /// @param version the first that knows all of what is in the file, so that older programs read what they can
        Bytes manifest(const char* format, int version = 3) { return dump({{"format", format}, {"version", version}, {"generator", "CNA Sketch"}, {"lengthUnit", "mm"}}, 2); }

        /// Unpacks a file, looks whether it is one of ours and hands its description to @p take.
        template <typename Take>
        auto unpacked(const Bytes& data, const char* format, const char* main, const char* what, const Take& take)
        {
            auto files = zip::unpack(data);
            const auto manifestFile = files.find("manifest.json"), mainFile = files.find(main);
            if (manifestFile == files.end() || mainFile == files.end())
                throw std::runtime_error(std::string("This is not a ") + what + " file.");
            try
            {
                const json head = json::parse(manifestFile->second);
                if (head.value("format", "") != format)
                    throw std::runtime_error(std::string("this is not a ") + what + " file");
                if (const int version = head.at("version").get<int>(); version > VERSION)
                    throw std::runtime_error("it was made by a newer version of CNA Sketch (format " + std::to_string(version) + ")");
                return take(json::parse(mainFile->second), files);
            }
            catch (const json::exception& error)
            {
                throw std::runtime_error(std::string("The file is damaged: ") + error.what() + ".");
            }
            catch (const std::runtime_error& error)
            {
                throw std::runtime_error(std::string("The file cannot be read: ") + error.what() + ".");
            }
        }
        /// Pictures of watermarks that are not there would be nothing to show.
        void needPictures(const Style& style, const std::map<std::string, Bytes>& files)
        {
            for (const Watermark& mark : style.watermarks)
                if (!files.contains(pictureName(mark.texture)))
                    throw std::runtime_error("the picture \"" + mark.texture + "\" is missing");
        }
        void read(const json& j, Shadows& s)
        {
            get(j, "shown", s.shown);
            get(j, "onFaces", s.onFaces);
            get(j, "onGround", s.onGround);
            get(j, "useSunForShading", s.useSunForShading);
            get(j, "fromEdges", s.fromEdges);
            get(j, "month", s.month);
            get(j, "day", s.day);
            get(j, "minute", s.minute);
            get(j, "latitude", s.latitude);
            get(j, "longitude", s.longitude);
            get(j, "zone", s.zone);
            get(j, "north", s.north);
            get(j, "light", s.light);
            get(j, "dark", s.dark);
            s.month = std::clamp(s.month, 1, 12);
            s.day = std::clamp(s.day, 1, 31);
            s.minute = std::clamp(s.minute, 0, 24 * 60 - 1);
            s.latitude = std::clamp(s.latitude, -90.0, 90.0);
            s.light = std::clamp(s.light, 0, 100);
            s.dark = std::clamp(s.dark, 0, 100);
        }
        void read(const json& j, Fog& f)
        {
            get(j, "shown", f.shown);
            get(j, "from", f.from);
            get(j, "to", f.to);
            get(j, "useBackground", f.useBackground);
            get(j, "color", f.color);
        }

        /// Reads an index and refuses one that nothing has.
        Id index(const json& j, std::size_t count, const char* what)
        {
            const auto value = j.get<std::int64_t>();
            if (value < 0 || static_cast<std::size_t>(value) >= count)
                throw std::runtime_error(std::string("there is no ") + what + " " + std::to_string(value));
            return static_cast<Id>(value);
        }
        struct Counts
        {
            std::size_t definitions = 0, materials = 0, layers = 0;
            std::vector<int> marks = {}; ///< of the scenes
        };
        void getHidden(const json& from, Hiding& hidden, const Counts& counts)
        {
            get(from, "hidden", hidden.now);
            if (const auto scenes = from.find("hiddenIn"); scenes != from.end())
                for (const auto& s : *scenes)
                    if (const int mark = counts.marks[index(s, counts.marks.size(), "scene")]; mark >= 0)
                        hidden.scenes |= std::uint64_t{1} << mark;
        }
        Id optionalIndex(const json& j, const char* key, std::size_t count, Id otherwise)
        {
            const auto it = j.find(key);
            return it == j.end() ? otherwise : index(*it, count, key);
        }

        /// @return how much was damaged and has been left out
        int read(const json& j, Mesh& mesh, const Counts& counts)
        {
            for (const auto& v : j.at("vertices"))
                mesh.addVertex(vec3(v));
            const std::size_t vertices = mesh.vertices.size();
            if (const auto curves = j.find("curves"); curves != j.end())
                for (const auto& c : *curves)
                {
                    Curve curve;
                    CURVES.read(c, "kind", curve.kind);
                    get(c, "center", curve.center);
                    get(c, "normal", curve.normal);
                    get(c, "radius", curve.radius);
                    get(c, "segments", curve.segments);
                    mesh.curves.add(curve);
                }
            for (const auto& e : j.at("edges"))
            {
                const Id a = index(e.at(0), vertices, "vertex"), b = index(e.at(1), vertices, "vertex");
                const Id made = mesh.addEdge(a, b);
                if (made == NONE)
                    throw std::runtime_error("an edge has one end only");
                if (e.size() < 3)
                    continue;
                Edge& edge = mesh.edges[made];
                get(e[2], "soft", edge.soft);
                get(e[2], "smooth", edge.smooth);
                getHidden(e[2], edge.hidden, counts);
                edge.curve = optionalIndex(e[2], "curve", mesh.curves.size(), NONE);
                edge.material = optionalIndex(e[2], "material", counts.materials, NONE);
                edge.layer = optionalIndex(e[2], "layer", counts.layers, 0);
            }
            for (const auto& f : j.at("faces"))
            {
                std::vector<Loop> loops;
                for (const auto& l : f.at("loops"))
                {
                    auto& loop = loops.emplace_back();
                    for (const auto& v : l)
                        loop.push_back(index(v, vertices, "vertex"));
                }
                if (loops.empty())
                    throw std::runtime_error("a face has no border");
                FaceLook look;
                look.front = optionalIndex(f, "front", counts.materials, NONE);
                look.back = optionalIndex(f, "back", counts.materials, NONE);
                look.layer = optionalIndex(f, "layer", counts.layers, 0);
                getHidden(f, look.hidden, counts);
                get(f, "castsShadows", look.castsShadows);
                get(f, "receivesShadows", look.receivesShadows);
                for (const bool back : {false, true})
                    if (const auto numbers = f.find(back ? "backPlacement" : "frontPlacement"); numbers != f.end())
                    {
                        const auto all = numbers->get<std::vector<double>>();
                        if (all.size() != 6 && all.size() != 9)
                            throw std::runtime_error("the place of a texture has 6 or 9 numbers");
                        Placement placement;
                        std::ranges::copy(all, placement.m.begin());
                        get(f, back ? "backProjected" : "frontProjected", placement.projected);
                        (back ? look.backPlacement : look.frontPlacement) = placement;
                    }
                Loop outer = std::move(loops.front());
                loops.erase(loops.begin());
                mesh.addFace(std::move(outer), std::move(loops), look);
            }
            for (const Id v : mesh.vertices.ids().list())
                mesh.dropLooseVertex(v);
            if (mesh.problems().empty())
                return 0;
            // Better a drawing with a face less than none.
            const int damaged = mesh.repair();
            if (const auto problems = mesh.problems(); !problems.empty())
                throw std::runtime_error(problems.front());
            return damaged;
        }

        int read(const json& j, Definition& d, const Counts& counts)
        {
            int damaged = 0;
            KINDS.read(j, "kind", d.kind);
            get(j, "name", d.name);
            get(j, "description", d.description);
            get(j, "facesCamera", d.facesCamera);
            get(j, "shadowsFaceSun", d.shadowsFaceSun);
            GLUES.read(j, "glue", d.glue);
            get(j, "cutsOpening", d.cutsOpening);
            get(j, "picture", d.isPicture);
            if (const auto mesh = j.find("mesh"); mesh != j.end())
                damaged = read(*mesh, d.mesh, counts);
            const auto each = [&](const char* key, const auto& take) {
                if (const auto list = j.find(key); list != j.end())
                    for (const auto& one : *list)
                        take(one);
            };
            each("instances", [&](const json& one) {
                Instance instance;
                instance.definition = index(one.at("definition"), counts.definitions, "definition");
                instance.at = transform(one.at("at"));
                get(one, "name", instance.name);
                instance.material = optionalIndex(one, "material", counts.materials, NONE);
                instance.layer = optionalIndex(one, "layer", counts.layers, 0);
                getHidden(one, instance.hidden, counts);
                get(one, "locked", instance.locked);
                get(one, "castsShadows", instance.castsShadows);
                get(one, "receivesShadows", instance.receivesShadows);
                get(one, "glued", instance.glued);
                d.instances.add(std::move(instance));
            });
            each("guides", [&](const json& one) {
                Guide guide{vec3(one.at("point")), {}};
                get(one, "direction", guide.direction);
                if (one.contains("from") && !guide.isLine())
                    guide.from = vec3(one.at("from"));
                getHidden(one, guide.hidden, counts);
                d.guides.add(guide);
            });
            each("texts", [&](const json& one) {
                Note note;
                get(one, "text", note.text);
                get(one, "anchor", note.anchor);
                get(one, "offset", note.offset);
                if (const auto place = one.find("place"); place != one.end())
                {
                    note.onScreen = true;
                    note.place = {place->at(0).get<double>(), place->at(1).get<double>()};
                }
                note.layer = optionalIndex(one, "layer", counts.layers, 0);
                getHidden(one, note.hidden, counts);
                if (one.contains("end"))
                    ENDS.read(one, "end", note.end.emplace());
                LEADERS.read(one, "leader", note.leader);
                get(one, "beside", note.beside);
                getWriting(one, note.own);
                d.notes.add(std::move(note));
            });
            each("dimensions", [&](const json& one) {
                Dimension dimension{vec3(one.at("from")), vec3(one.at("to")), vec3(one.at("offset")), {}, optionalIndex(one, "layer", counts.layers, 0)};
                get(one, "text", dimension.text);
                DIMENSIONS.read(one, "kind", dimension.kind);
                WHERES.read(one, "textAt", dimension.where);
                if (one.contains("end"))
                    ENDS.read(one, "end", dimension.end.emplace());
                if (one.contains("place"))
                    PLACES.read(one, "place", dimension.place.emplace());
                getWriting(one, dimension.own);
                getHidden(one, dimension.hidden, counts);
                d.dimensions.add(std::move(dimension));
            });
            each("sections", [&](const json& one) {
                Section section;
                section.center = vec3(one.at("center"));
                section.plane = Plane::through(section.center, vec3(one.at("normal")));
                get(one, "name", section.name);
                get(one, "size", section.size);
                get(one, "active", section.active);
                section.layer = optionalIndex(one, "layer", counts.layers, 0);
                getHidden(one, section.hidden, counts);
                d.sections.add(std::move(section));
            });
            return damaged;
        }
    }

    Bytes write(const Contents& contents)
    {
        const Model& model = contents.model;
        Numbers numbers{numbered(model.definitions), numbered(model.materials), numbered(model.layers), {}};
        for (std::size_t i = 0; i < model.scenes.size(); ++i)
            if (const Scene& scene = model.scenes[i]; scene.keepsHidden && scene.mark >= 0)
                numbers.scenes.emplace_back(std::uint64_t{1} << scene.mark, i);
        Json j = Json::object();
        put(j, "title", model.title);
        put(j, "description", model.description);
        j["units"] = {{"length", LENGTHS(model.units.length)}, {"decimals", model.units.decimals}, {"angleDecimals", model.units.angleDecimals}};
        put(j["units"], "lengthStep", model.units.lengthStep);
        put(j["units"], "angleStep", model.units.angleStep, Units{}.angleStep);
        put(j["units"], "showsUnit", model.units.showsUnit, true);
        if (const Notation& n = model.notation; n != Notation{})
        {
            Json one = {{"dimensionEnd", ENDS(n.dimensionEnd)}, {"textEnd", ENDS(n.textEnd)}, {"place", PLACES(n.place)}, {"dimensionSize", n.dimensionSize}, {"textSize", n.textSize}, {"screenSize", n.screenSize}};
            for (const auto& [key, value] : {std::pair{"dimensionColor", n.dimensionColor}, {"textColor", n.textColor}, {"screenColor", n.screenColor}})
                if (value)
                    one[key] = out(*value);
            put(one, "dimensionFont", n.dimensionFont);
            put(one, "textFont", n.textFont);
            put(one, "screenFont", n.screenFont);
            put(one, "shortest", n.shortest);
            put(one, "flattest", n.flattest);
            j["notation"] = std::move(one);
        }
        j["camera"] = out(contents.camera);
        j["style"] = out(model.style);
        for (const NamedStyle& one : model.styles)
            j["styles"].push_back(out(one));
        put(j, "activeStyle", model.activeStyle);
        if (!model.axes.isIdentity())
            j["axes"] = out(model.axes);
        j["shadows"] = out(model.shadows);
        j["fog"] = out(model.fog);
        for (const Id l : model.layers.ids())
        {
            Json one = {{"name", model.layers[l].name}, {"color", out(model.layers[l].color)}};
            put(one, "visible", model.layers[l].visible, true);
            j["layers"].push_back(std::move(one));
        }
        if (const auto active = numbers.layers.find(model.activeLayer); active != numbers.layers.end() && active->second != 0)
            j["activeLayer"] = active->second;
        for (const Id m : model.materials.ids())
            j["materials"].push_back(out(model.materials[m]));
        for (const Id d : model.definitions.ids())
            j["definitions"].push_back(out(model.definition(d), numbers));
        const auto sectionOf = numbered(model.root().sections);
        for (const Scene& scene : model.scenes)
        {
            Json one = {{"name", scene.name}};
            put(one, "description", scene.description);
            put(one, "inAnimation", scene.inAnimation, true);
            if (scene.keepsCamera)
                one["camera"] = out(scene.camera);
            if (scene.keepsStyle)
                one["style"] = out(scene.style);
            if (scene.keepsShadows)
                one.update({{"shadows", out(scene.shadows)}, {"fog", out(scene.fog)}});
            if (scene.keepsLayers)
            {
                Json& hidden = one["hiddenLayers"] = Json::array();
                for (const Id l : scene.hiddenLayers)
                    if (const auto it = numbers.layers.find(l); it != numbers.layers.end())
                        hidden.push_back(it->second);
            }
            if (scene.keepsSections)
            {
                const auto it = sectionOf.find(scene.activeSection);
                one["activeSection"] = it == sectionOf.end() ? Json(nullptr) : Json(it->second);
            }
            put(one, "keepsHidden", scene.keepsHidden && scene.mark >= 0);
            if (scene.keepsAxes)
                one["axes"] = out(scene.axes);
            if (scene.photo)
                one["photo"] = out(*scene.photo);
            if (scene.picture)
                one["picture"] = scenePicture(j["scenes"].size());
            j["scenes"].push_back(std::move(one));
        }
        if (!model.scenes.empty())
            j["animation"] = {{"sceneSeconds", model.sceneSeconds}, {"sceneDelay", model.sceneDelay}};

        std::vector<zip::Entry> entries{{"manifest.json", manifest("csk", hasBentTexture(model) ? VERSION : 3)}, {"model.json", dump(j, -1)}};
        for (const auto& [name, data] : model.textures)
            entries.push_back({pictureName(name), *data, false});
        for (std::size_t i = 0; i < model.scenes.size(); ++i)
            if (model.scenes[i].picture)
                entries.push_back({scenePicture(i), *model.scenes[i].picture, false});
        if (!contents.thumbnail.empty())
            entries.push_back({"thumbnail.png", contents.thumbnail, false});
        return zip::pack(entries);
    }

    Contents read(const Bytes& data)
    {
        return unpacked(data, "csk", "model.json", "model", [](const json& j, std::map<std::string, Bytes>& files) {
            Contents contents;
            Model& model = contents.model;
            get(j, "title", model.title);
            get(j, "description", model.description);
            if (const auto units = j.find("units"); units != j.end())
            {
                LENGTHS.read(*units, "length", model.units.length);
                get(*units, "decimals", model.units.decimals);
                get(*units, "angleDecimals", model.units.angleDecimals);
                get(*units, "lengthStep", model.units.lengthStep);
                get(*units, "angleStep", model.units.angleStep);
                get(*units, "showsUnit", model.units.showsUnit);
                model.units.lengthStep = std::clamp(model.units.lengthStep, 0.0, 1e6);
                model.units.angleStep = std::clamp(model.units.angleStep, 0.0, 90.0);
                model.units.decimals = std::clamp(model.units.decimals, 0, 6);
                model.units.angleDecimals = std::clamp(model.units.angleDecimals, 0, 6);
            }
            if (const auto one = j.find("notation"); one != j.end())
            {
                Notation& n = model.notation;
                ENDS.read(*one, "dimensionEnd", n.dimensionEnd);
                ENDS.read(*one, "textEnd", n.textEnd);
                PLACES.read(*one, "place", n.place);
                for (const auto& [key, value] : {std::pair{"dimensionSize", &n.dimensionSize}, {"textSize", &n.textSize}, {"screenSize", &n.screenSize}})
                {
                    get(*one, key, *value);
                    *value = std::clamp(*value, 6, 96);
                }
                get(*one, "dimensionFont", n.dimensionFont);
                get(*one, "textFont", n.textFont);
                get(*one, "screenFont", n.screenFont);
                get(*one, "shortest", n.shortest);
                get(*one, "flattest", n.flattest);
                n.shortest = std::clamp(n.shortest, 0, 1000);
                n.flattest = std::clamp(n.flattest, 0, 90);
                for (const auto& [key, value] : {std::pair{"dimensionColor", &n.dimensionColor}, {"textColor", &n.textColor}, {"screenColor", &n.screenColor}})
                    if (const auto it = one->find(key); it != one->end())
                        *value = color(*it);
            }
            if (const auto axes = j.find("axes"); axes != j.end())
                model.axes = rigidTransform(*axes);
            const auto part = [&](const char* key, auto& into) {
                if (const auto it = j.find(key); it != j.end())
                    read(*it, into);
            };
            part("camera", contents.camera);
            part("style", model.style);
            needPictures(model.style, files);
            if (const auto styles = j.find("styles"); styles != j.end() && !styles->empty())
            {
                model.styles.clear();
                for (const auto& one : *styles)
                {
                    read(one, model.styles.emplace_back());
                    needPictures(model.styles.back().style, files);
                }
                model.activeStyle = index(j.value("activeStyle", json(0)), model.styles.size(), "style");
            }
            else
                model.styles = {{"Model Style", "", model.style}};
            part("shadows", model.shadows);
            part("fog", model.fog);
            if (const auto layers = j.find("layers"); layers != j.end() && !layers->empty())
            {
                model.layers.clear();
                for (const auto& l : *layers)
                {
                    Layer layer;
                    get(l, "name", layer.name);
                    get(l, "visible", layer.visible);
                    get(l, "color", layer.color);
                    model.layers.add(std::move(layer));
                }
            }
            if (const auto materials = j.find("materials"); materials != j.end())
                for (const auto& m : *materials)
                {
                    Material material;
                    read(m, material);
                    if (!material.texture.empty() && !files.contains(pictureName(material.texture)))
                        throw std::runtime_error("the picture \"" + material.texture + "\" is missing");
                    model.materials.add(std::move(material));
                }
            const json& definitions = j.at("definitions");
            Counts counts{definitions.size(), model.materials.size(), model.layers.size()};
            if (const auto scenes = j.find("scenes"); scenes != j.end())
                for (int next = 0; const auto& s : *scenes)
                {
                    bool keeps = false;
                    get(s, "keepsHidden", keeps);
                    counts.marks.push_back(keeps && next < Scene::MARKS ? next++ : -1);
                }
            model.activeLayer = optionalIndex(j, "activeLayer", counts.layers, 0);
            if (definitions.empty())
                throw std::runtime_error("it holds no model");
            model.definitions.clear();
            for (const auto& d : definitions)
            {
                auto definition = std::make_shared<Definition>();
                contents.damaged += read(d, *definition, counts);
                model.definitions.add(std::move(definition));
            }
            // A definition that contains itself would have no end.
            std::vector<int> state(definitions.size(), 0);
            const auto visit = [&](const auto& self, Id d) -> void {
                if (state[d] == 1)
                    throw std::runtime_error("a component contains itself");
                if (std::exchange(state[d], 1) == 2)
                {
                    state[d] = 2;
                    return;
                }
                for (const Id i : model.definition(d).instances.ids())
                    self(self, model.definition(d).instances[i].definition);
                state[d] = 2;
            };
            for (Id d = 0; d < definitions.size(); ++d)
                visit(visit, d);
            if (const auto scenes = j.find("scenes"); scenes != j.end())
                for (const auto& s : *scenes)
                {
                    Scene scene;
                    get(s, "name", scene.name);
                    get(s, "description", scene.description);
                    get(s, "inAnimation", scene.inAnimation);
                    scene.keepsCamera = s.contains("camera");
                    scene.keepsStyle = s.contains("style");
                    scene.keepsShadows = s.contains("shadows");
                    scene.keepsLayers = s.contains("hiddenLayers");
                    scene.keepsSections = s.contains("activeSection");
                    scene.keepsAxes = s.contains("axes");
                    scene.mark = counts.marks[model.scenes.size()];
                    scene.keepsHidden = scene.mark >= 0;
                    if (scene.keepsAxes)
                        scene.axes = rigidTransform(s["axes"]);
                    if (scene.keepsCamera)
                        read(s["camera"], scene.camera);
                    if (const auto photo = s.find("photo"); photo != s.end())
                    {
                        read(*photo, scene.photo.emplace());
                        if (!files.contains(pictureName(scene.photo->texture)))
                            throw std::runtime_error("the picture \"" + scene.photo->texture + "\" is missing");
                    }
                    if (scene.keepsStyle)
                    {
                        read(s["style"], scene.style);
                        needPictures(scene.style, files);
                    }
                    if (scene.keepsShadows)
                        read(s["shadows"], scene.shadows);
                    if (s.contains("fog"))
                        read(s["fog"], scene.fog);
                    if (scene.keepsLayers)
                        for (const auto& l : s["hiddenLayers"])
                            scene.hiddenLayers.push_back(index(l, counts.layers, "layer"));
                    if (scene.keepsSections && !s["activeSection"].is_null())
                        scene.activeSection = index(s["activeSection"], model.root().sections.size(), "section");
                    std::string picture;
                    get(s, "picture", picture);
                    if (const auto file = files.find(picture); file != files.end() && picture.starts_with("scenes/"))
                        scene.picture = std::make_shared<const Bytes>(std::move(file->second));
                    model.scenes.push_back(std::move(scene));
                }
            if (const auto animation = j.find("animation"); animation != j.end())
            {
                get(*animation, "sceneSeconds", model.sceneSeconds);
                get(*animation, "sceneDelay", model.sceneDelay);
            }
            for (auto& [name, content] : files)
                if (name.starts_with("textures/"))
                    model.textures[name.substr(9)] = std::make_shared<const Bytes>(std::move(content));
            if (const auto thumbnail = files.find("thumbnail.png"); thumbnail != files.end())
                contents.thumbnail = std::move(thumbnail->second);
            return contents;
        });
    }

    Bytes write(const MaterialFile& one)
    {
        std::vector<zip::Entry> entries{{"manifest.json", manifest("cskm")}, {"material.json", dump(out(one.material), 2)}};
        if (!one.material.texture.empty())
            entries.push_back({pictureName(one.material.texture), one.picture, false});
        return zip::pack(entries);
    }
    MaterialFile readMaterial(const Bytes& data)
    {
        return unpacked(data, "cskm", "material.json", "material", [](const json& j, std::map<std::string, Bytes>& files) {
            MaterialFile one;
            read(j, one.material);
            if (!one.material.texture.empty())
            {
                const auto picture = files.find(pictureName(one.material.texture));
                if (picture == files.end())
                    throw std::runtime_error("the picture \"" + one.material.texture + "\" is missing");
                one.picture = std::move(picture->second);
            }
            return one;
        });
    }
    Bytes write(const StyleFile& one)
    {
        std::vector<zip::Entry> entries{{"manifest.json", manifest("csks")}, {"style.json", dump(out(one.style), 2)}};
        for (const auto& [name, data] : one.pictures)
            entries.push_back({pictureName(name), *data, false});
        return zip::pack(entries);
    }
    StyleFile readStyle(const Bytes& data)
    {
        return unpacked(data, "csks", "style.json", "style", [](const json& j, std::map<std::string, Bytes>& files) {
            StyleFile one;
            read(j, one.style);
            needPictures(one.style.style, files);
            for (auto& [name, content] : files)
                if (name.starts_with("textures/"))
                    one.pictures[name.substr(9)] = std::make_shared<const Bytes>(std::move(content));
            return one;
        });
    }

    namespace
    {
        std::u8string small(std::u8string text)
        {
            for (char8_t& c : text)
                c = c >= u8'A' && c <= u8'Z' ? static_cast<char8_t>(c - u8'A' + u8'a') : c;
            return text;
        }
        /// @return an empty path if there is no such file
        std::filesystem::path anyCase(std::filesystem::path at, const std::filesystem::path& name)
        {
            std::error_code error;
            if (std::filesystem::is_regular_file(at / name, error))
                return at / name;
            if (name.is_absolute())
                return {};
            for (const auto& part : name)
            {
                if (part.empty() || std::filesystem::exists(at / part, error))
                {
                    at /= part;
                    continue;
                }
                std::filesystem::path found;
                for (std::filesystem::directory_iterator one(at, error), end; !error && one != end; one.increment(error))
                    // The first by name, so that it is the same one every time.
                    if (const auto other = one->path().filename(); small(other.u8string()) == small(part.u8string()) && (found.empty() || other < found))
                        found = other;
                if (found.empty())
                    return {};
                at /= found;
            }
            return std::filesystem::is_regular_file(at, error) ? at : std::filesystem::path{};
        }
    }

    std::optional<Bytes> readNamed(const std::filesystem::path& by, const std::string& name)
    {
        const std::string bare = name.substr(name.find_last_of('/') + 1);
        for (const std::string& one : {name, bare})
            if (const auto path = one.empty() ? std::filesystem::path{} : anyCase(by.parent_path(), std::u8string(one.begin(), one.end())); !path.empty())
                try
                {
                    return readBytes(path);
                }
                catch (const std::exception&)
                {
                }
        return std::nullopt;
    }

    Bytes readBytes(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            throw std::runtime_error(std::filesystem::exists(path) ? "The file cannot be read." : "There is no such file: " + path.string());
        Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (in.bad())
            throw std::runtime_error("\"" + path.string() + "\" cannot be read.");
        return data;
    }

    void writeBytes(const std::filesystem::path& path, const Bytes& data)
    {
        // Beside the old file first: whatever goes wrong, one of the two is whole.
        auto beside = path;
        beside += ".saving";
        std::error_code ignored;
        {
            std::ofstream to(beside, std::ios::binary | std::ios::trunc);
            to.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            to.flush();
            if (!to)
            {
                to.close();
                std::filesystem::remove(beside, ignored);
                throw std::runtime_error("\"" + path.string() + "\" cannot be written.");
            }
        }
        std::error_code error;
        std::filesystem::rename(beside, path, error);
        if (error)
        {
            std::filesystem::remove(beside, ignored);
            throw std::runtime_error("\"" + path.string() + "\" cannot be replaced: " + error.message() + ".");
        }
    }

    std::filesystem::path backupOf(const std::filesystem::path& path)
    {
        std::filesystem::path name = path.stem();
        name += ".backup";
        name += path.extension();
        return path.parent_path() / name;
    }

    void save(const std::filesystem::path& path, const Contents& contents, bool backup)
    {
        const Bytes data = write(contents);
        std::error_code none;
        if (!backup || path.stem().extension() == ".backup" || !std::filesystem::is_regular_file(path, none))
        {
            writeBytes(path, data);
            return;
        }
        // The old one only gets another name; until the new one is there nothing else is changed.
        auto beside = path;
        beside += ".new";
        writeBytes(beside, data);
        std::error_code error;
        std::filesystem::rename(path, backupOf(path), error);
        if (!error)
        {
            std::filesystem::rename(beside, path, error);
            if (error)
                std::filesystem::rename(backupOf(path), path, none);
        }
        if (error)
        {
            std::filesystem::remove(beside, none);
            throw std::runtime_error("\"" + path.string() + "\" cannot be replaced: " + error.message() + ".");
        }
    }
    Contents load(const std::filesystem::path& path) { return read(readBytes(path)); }
}
