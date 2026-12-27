// SPDX-License-Identifier: MIT
#include "tools/View.hpp"

#include "core/Sun.hpp"

#include <algorithm>
#include <string_view>
#include <unordered_set>

namespace sketch
{
    // ---- shapes ------------------------------------------------------------------------------------

    const Shape& Shapes::of(const Model& model, const Definition& definition)
    {
        auto& kept = shapes_[stampWithOpenings(model, definition)];
        if (kept)
            return *kept;
        kept = std::make_unique<Shape>();
        const Mesh& mesh = definition.mesh;
        const auto cut = cutFaces(model, definition);
        for (const Id f : mesh.faces.ids())
        {
            const auto pieces = cut.find(f);
            const bool isCut = pieces != cut.end();
            const Plane& plane = mesh.faces[f].plane;
            auto& face = kept->faces.emplace_back(Shape::FaceShape{f, plane, mesh.faceBounds(f), isCut ? trianglesOf(pieces->second, plane) : mesh.triangles(f), isCut});
            kept->box.add(face.box);
        }
        for (const Id e : mesh.edges.ids())
        {
            const auto [a, b] = mesh.ends(e);
            kept->edges.push_back({e, a, b});
            kept->box.add(a);
            kept->box.add(b);
        }
        for (const Id c : mesh.curves.ids())
            if (mesh.curves[c].kind != Curve::Kind::Freehand)
            {
                kept->centers.push_back(mesh.curves[c].center);
                kept->box.add(mesh.curves[c].center);
            }
        return *kept;
    }

    const std::vector<Vec3>& Shapes::corners(const Model& model, const Definition& definition, Id face) { return of(model, definition).face(face).corners; }

    void Shapes::sweep(const Model& model)
    {
        std::unordered_set<std::uint64_t> used;
        for (const Id d : model.definitions.ids())
            used.insert(stampWithOpenings(model, model.definition(d)));
        std::erase_if(shapes_, [&](const auto& item) { return !used.contains(item.first); });
    }

    // ---- going through the model -------------------------------------------------------------------

    bool isShown(const Model& model, const Edge& edge) { return (!edge.hidden || model.style.showHidden) && model.isLayerVisible(edge.layer); }
    bool isShown(const Model& model, const Face& face) { return (!face.look.hidden || model.style.showHidden) && model.isLayerVisible(face.look.layer); }

    bool isShown(const Model& model, const Guide& guide) { return model.style.showGuides && (!guide.hidden || model.style.showHidden); }
    bool isShown(const Model& model, const Note& note) { return (!note.hidden || model.style.showHidden) && model.isLayerVisible(note.layer); }
    bool isShown(const Model& model, const Dimension& dimension) { return (!dimension.hidden || model.style.showHidden) && model.isLayerVisible(dimension.layer); }
    bool isShown(const Model& model, const Section& section) { return model.style.showSections && (!section.hidden || model.style.showHidden) && model.isLayerVisible(section.layer); }

    Transform placeOf(const Instance& instance, const Definition& definition, const Transform& parent, const Camera& camera)
    {
        const Transform world = parent * instance.at;
        if (!definition.facesCamera)
            return world;
        // The front of a component is what is seen from the front: its -y direction.
        const Vec3 to = camera.perspective ? camera.eye - world.t : -camera.forward();
        const Vec3 flat = normalized({to.x, to.y, 0});
        if (flat == Vec3{})
            return world;
        const Vec3 y = -flat, x = cross(y, Z_AXIS);
        return {x * length(world.x), y * length(world.y), Z_AXIS * length(world.z), world.t};
    }

    namespace
    {
        struct Walker
        {
            const Document& document;
            const Camera& camera;
            Surroundings surroundings;
            const std::function<void(const Place&)>& visit;
            Id activeDefinition;
            std::optional<Camera> sun; ///< looking the way the light goes, if there are shadows

            /// @param depth how many steps of the open path lead here; npos when the path does not
            void go(Place place, std::size_t depth)
            {
                const Model& model = document.model();
                const Definition& d = model.definition(place.definition);
                const auto& path = document.path();
                const bool onPath = depth != std::string::npos;
                if (onPath && depth == path.size())
                    place.where = Place::Where::Active;
                else if (place.where != Place::Where::Inside)
                    place.where = Place::Where::Outside;
                if (model.style.sectionCuts)
                    for (const Id s : d.sections.ids())
                        if (d.sections[s].active)
                            place.cuts.push_back(place.world.plane(d.sections[s].plane));
                // What is in another instance of the open one belongs to that.
                place.similar = place.where == Place::Where::Outside && (place.similar || (place.definition == activeDefinition && !onPath));
                if (path.empty() || place.where != Place::Where::Outside || !(place.similar ? surroundings.hideSimilar : surroundings.hideRest))
                    visit(place);
                for (const Id i : d.instances.ids())
                {
                    const Instance& instance = d.instances[i];
                    const bool next = onPath && depth < path.size() && path[depth] == i;
                    if (!next && ((instance.hidden && !model.style.showHidden) || !model.isLayerVisible(instance.layer)))
                        continue;
                    Place inner;
                    inner.definition = instance.definition;
                    // The open group stands still while it is worked in.
                    inner.world = next ? place.world * instance.at : placeOf(instance, model.definition(instance.definition), place.world, camera);
                    const Definition& content = model.definition(instance.definition);
                    const bool turns = sun && !next && content.facesCamera && content.shadowsFaceSun;
                    inner.turnedToSun = place.turnedToSun || turns;
                    inner.shadow = !inner.turnedToSun ? inner.world : turns ? placeOf(instance, content, place.shadow, *sun) : place.shadow * instance.at;
                    inner.castsShadows = place.castsShadows && instance.castsShadows;
                    inner.receivesShadows = place.receivesShadows && instance.receivesShadows;
                    inner.where = place.where;
                    inner.similar = place.similar;
                    inner.instance = place.instance;
                    if (place.where == Place::Where::Active)
                    {
                        inner.where = Place::Where::Inside;
                        inner.instance = i;
                    }
                    inner.material = instance.material != NONE ? instance.material : place.material;
                    inner.cuts = place.cuts;
                    inner.hiddenShown = place.hiddenShown || instance.hidden;
                    go(std::move(inner), next ? depth + 1 : std::string::npos);
                }
            }
        };
    }

    void walk(const Document& document, const Camera& camera, Surroundings surroundings, const std::function<void(const Place&)>& visit)
    {
        std::optional<Camera> sun;
        if (document.model().shadows.shown)
        {
            sun = Camera{};
            sun->perspective = false;
            sun->eye = sunDirection(document.model().shadows);
            sun->target = {};
        }
        Walker{document, camera, surroundings, visit, document.activeDefinition(), sun}.go({}, 0);
    }

    // ---- looking -----------------------------------------------------------------------------------

    View::View(const Document& document, const Projection& projection, Shapes& shapes, Surroundings surroundings) : document_(document), projection_(projection), shapes_(shapes)
    {
        walk(document, projection.camera(), surroundings, [&](const Place& place) { places_.push_back(place); });
    }

    namespace
    {
        bool isCut(const Place& place, Vec3 p)
        {
            return std::ranges::any_of(place.cuts, [&](const Plane& cut) { return cut.distance(p) > TOLERANCE; });
        }

        /// Where a ray meets a triangle, from either side; also exactly on its border.
        std::optional<double> hitTriangle(const Ray& ray, Vec3 a, Vec3 b, Vec3 c)
        {
            const Vec3 u = b - a, v = c - a, p = cross(ray.direction, v);
            const double det = dot(u, p);
            if (std::abs(det) < 1e-14 * length(u) * length(v))
                return std::nullopt;
            const Vec3 s = ray.origin - a;
            constexpr double slack = 1e-9;
            const double x = dot(s, p) / det;
            if (x < -slack || x > 1 + slack)
                return std::nullopt;
            const Vec3 q = cross(s, u);
            const double y = dot(ray.direction, q) / det;
            if (y < -slack || x + y > 1 + slack)
                return std::nullopt;
            return dot(v, q) / det;
        }
    }

    std::optional<FaceHit> View::hit(const Ray& ray, bool activeOnly, double anyBefore) const
    {
        const Model& model = document_.model();
        std::optional<FaceHit> best;
        double nearestSoFar = 0;
        // A parallel projection also sees what is behind the point of its eye.
        const double nearest = projection_.camera().perspective ? 1e-6 : -std::numeric_limits<double>::infinity();
        for (const Place& place : places_)
        {
            if (activeOnly && place.where != Place::Where::Active)
                continue;
            const Shape& shape = this->shape(place);
            if (shape.faces.empty())
                continue;
            const Transform back = place.world.inverse();
            // Not normalised: the distance along it is then the one in the model.
            const Ray local{back.point(ray.origin), back.vector(ray.direction)};
            if (!shape.box.isHit(local, TOLERANCE))
                continue;
            const Mesh& mesh = model.definition(place.definition).mesh;
            // A picture is before the face it lies on.
            const double lead = model.definition(place.definition).isPicture ? 10 * TOLERANCE : 0;
            for (const auto& face : shape.faces)
            {
                const auto t = face.plane.hit(local);
                if (!t || *t < nearest || (best && *t - lead >= nearestSoFar) || !face.box.isHit(local, TOLERANCE) || !isShown(model, mesh.faces[face.id]))
                    continue;
                // A face that lies in the plane of the cut goes, too.
                if (std::ranges::any_of(place.cuts, [&](const Plane& cut) { return cut.distance(ray.at(*t)) > -TOLERANCE; }))
                    continue;
                for (std::size_t i = 0; i < face.corners.size(); i += 3)
                    if (hitTriangle(local, face.corners[i], face.corners[i + 1], face.corners[i + 2]))
                    {
                        best = FaceHit{place, face.id, ray.at(*t), *t, place.world.plane(face.plane)};
                        nearestSoFar = *t - lead;
                        if (*t < anyBefore)
                            return best;
                        break;
                    }
            }
        }
        return best;
    }

    std::optional<FaceHit> View::faceAlong(const Ray& ray) const { return hit(ray, false); }
    std::optional<FaceHit> View::activeFaceAt(Vec2 pixel) const { return hit(projection_.ray(pixel), true); }

    std::vector<EdgeHit> View::edgesNear(Vec2 pixel, double radius, bool soft) const
    {
        const Model& model = document_.model();
        const Ray ray = projection_.ray(pixel);
        std::vector<EdgeHit> hits;
        for (const Place& place : places_)
        {
            const Shape& shape = this->shape(place);
            if (shape.edges.empty())
                continue;
            const Mesh& mesh = model.definition(place.definition).mesh;
            for (const auto& edge : shape.edges)
            {
                Vec3 a = place.world.point(edge.a), b = place.world.point(edge.b);
                Vec3 from = a, to = b;
                if (!projection_.clip(from, to))
                    continue;
                const auto pa = projection_.toPixel(from), pb = projection_.toPixel(to);
                if (!pa || !pb)
                    continue;
                const double s = nearestOnSegment(*pa, *pb, pixel);
                if (length(*pa + (*pb - *pa) * s - pixel) > radius)
                    continue;
                const Edge& one = mesh.edges[edge.id];
                if (!isShown(model, one) || (one.soft && !soft && !model.style.showHidden))
                    continue;
                // The place on the edge itself, which perspective puts elsewhere than on its picture.
                Vec3 point = s <= 0 ? from : to;
                if (s > 0 && s < 1)
                {
                    const auto near = nearestOfLines(ray.origin, ray.direction, from, to - from);
                    point = near ? lerp(from, to, std::clamp(near->second, 0.0, 1.0)) : lerp(from, to, s);
                }
                if (isCut(place, point))
                    continue;
                const auto at = projection_.toPixel(point);
                hits.push_back({place, edge.id, a, b, point, at ? length(*at - pixel) : radius});
            }
        }
        std::ranges::stable_sort(hits, {}, &EdgeHit::pixels);
        return hits;
    }

    bool View::isVisible(Vec3 p) const
    {
        const Vec3 forward = projection_.camera().forward();
        const Ray ray = projection_.camera().perspective ? Ray{projection_.camera().eye, normalized(p - projection_.camera().eye)} : Ray{p - forward * projection_.depth(p), forward};
        const double before = dot(p - ray.origin, ray.direction) - std::max(3 * TOLERANCE, 0.5 * projection_.pixelSize(p));
        const auto face = hit(ray, false, before);
        return !face || face->distance >= before;
    }

    // ---- choosing ----------------------------------------------------------------------------------

    namespace
    {
        std::function<double(const std::string&, double, const std::string&)>& measuring()
        {
            static std::function<double(const std::string&, double, const std::string&)> measure = [](const std::string& line, double height, const std::string&) {
                double wide = 0;
                for (const char c : line)
                    if ((static_cast<unsigned char>(c) & 0xc0U) != 0x80U)
                        wide += std::string_view("mwMW~%@").contains(c) ? 11.0 : std::string_view("il.,:;'|!jtfrI ").contains(c) ? 4.8 : c >= '0' && c <= '9' ? 7.8 : 7.6;
                return wide * height / 13;
            };
            return measure;
        }
    }

    void measureLinesWith(std::function<double(const std::string&, double, const std::string&)> measure) { measuring() = std::move(measure); }

    Vec2 labelSize(const std::string& text, double height, const std::string& font)
    {
        double lines = 0, widest = 0;
        for (std::size_t at = 0; at <= text.size(); ++lines)
        {
            const std::size_t end = std::min(text.find('\n', at), text.size());
            if (end > at)
                widest = std::max(widest, measuring()(text.substr(at, end - at), height, font));
            at = end + 1;
        }
        return {widest + 6, lines * std::round(height * 17 / 13) + 2};
    }

    std::optional<Vec3> textEndOf(const Note& note, const Transform& world, const Projection& projection, double scale)
    {
        const Vec3 anchor = world.point(note.anchor);
        if (note.leader != Note::Leader::View)
            return world.point(note.anchor + note.offset);
        const auto at = projection.toPixel(anchor);
        if (!at)
            return std::nullopt;
        // As far away as the anchor.
        const Ray ray = projection.ray(*at + note.beside * scale);
        return ray.at(projection.depth(anchor) / std::max(1e-6, dot(ray.direction, projection.camera().forward())));
    }

    double levelPartOf(const Note& note, const Transform& world, const Projection& projection, double scale)
    {
        const auto end = textEndOf(note, world, projection, scale);
        const auto from = projection.toPixel(world.point(note.anchor)), to = end ? projection.toPixel(*end) : std::nullopt;
        return from && to && to->x < from->x - 0.5 ? -LEVEL_PART : LEVEL_PART;
    }

    std::optional<LabelBox> labelOf(const Note& note, const Transform& world, const Projection& projection, const Notation& notation)
    {
        const Vec2 size = labelSize(note.text, note.writing(notation).size, note.writing(notation).font);
        if (note.onScreen)
            return LabelBox{{note.place.x * projection.width(), note.place.y * projection.height()}, size};
        const auto end = textEndOf(note, world, projection);
        const auto at = end ? projection.toPixel(*end) : std::nullopt;
        if (!at)
            return std::nullopt;
        const double level = levelPartOf(note, world, projection);
        // The line goes to the middle of the first line of the text.
        const double first = labelSize("", note.writing(notation).size, note.writing(notation).font).y;
        return LabelBox{{at->x + level - (level < 0 ? size.x : 0), at->y - first / 2}, size, 0, level < 0};
    }

    std::string textOf(const Dimension& dimension, const Transform& world, const Units& units)
    {
        static constexpr const char* signs[] = {"", "R ", "\u00d8 "};
        const std::string size = signs[static_cast<int>(dimension.kind)] + formatLength(distance(world.point(dimension.a), world.point(dimension.b)), units);
        if (dimension.text.empty())
            return size;
        std::string text = dimension.text;
        if (const auto at = text.find("<>"); at != std::string::npos)
            text.replace(at, 2, size);
        return text;
    }

    std::pair<Vec3, Vec3> lineOf(const Dimension& dimension, const Transform& world)
    {
        const Vec3 a = world.point(dimension.a), b = world.point(dimension.b), o = world.vector(dimension.offset);
        if (dimension.kind == Dimension::Kind::Linear)
            return {a + o, b + o};
        return dot(o, b - a) >= 0 ? std::pair{b, b + o} : std::pair{a, b};
    }

    bool isLegible(const Dimension& dimension, const Transform& world, const Projection& projection, const Notation& notation)
    {
        if (notation.shortest <= 0 && notation.flattest <= 0)
            return true;
        const auto [p, q] = lineOf(dimension, world);
        const Vec3 middle = lerp(p, q, 0.5), way = normalized(q - p);
        const Camera& camera = projection.camera();
        const Vec3 look = camera.perspective ? normalized(middle - camera.eye) : camera.forward();
        const double seen = length(cross(way, look)); // the sine of the angle between them
        return distance(p, q) * seen >= notation.shortest * projection.pixelSize(middle) && seen >= std::sin(notation.flattest * std::numbers::pi / 180) - 1e-9;
    }

    std::optional<LabelBox> labelOf(const Dimension& dimension, const Transform& world, const Projection& projection, const Model& model)
    {
        const Notation& notation = model.notation;
        if (!isLegible(dimension, world, projection, notation))
            return std::nullopt;
        const Writing writing = dimension.writing(notation);
        const Notation::Place place = dimension.place.value_or(notation.place);
        const Vec2 size = labelSize(textOf(dimension, world, model.units), writing.size, writing.font);
        const auto [p, q] = lineOf(dimension, world);
        const bool isLinear = dimension.kind == Dimension::Kind::Linear;
        const auto at = projection.toPixel(isLinear ? lerp(p, q, 0.5) : world.point(dimension.b + dimension.offset));
        if (!at)
            return std::nullopt;
        LabelBox box{*at - size * 0.5, size};
        const auto pp = projection.toPixel(p), qq = projection.toPixel(q);
        const Vec2 way = pp && qq ? *qq - *pp : Vec2{};
        if (length(way) < 1)
            return box;
        const Vec2 along = way * (1 / length(way));
        if (isLinear && dimension.where != Dimension::Where::Middle)
        {
            // Beyond an end, in the direction of the line or, level, as far away as the box needs.
            const bool level = place == Notation::Place::Level;
            const double half = level ? std::min(size.x / 2 / std::max(1e-9, std::abs(along.x)), size.y / 2 / std::max(1e-9, std::abs(along.y))) : size.x / 2;
            const bool atStart = dimension.where == Dimension::Where::Start;
            const Vec2 middle = (atStart ? *pp : *qq) + along * ((atStart ? -1 : 1) * (half + 6));
            box.at = middle - size * 0.5;
            if (!level)
            {
                const Vec2 reading = along.x < -1e-6 || (std::abs(along.x) <= 1e-6 && along.y > 0) ? along * -1.0 : along;
                box.angle = std::atan2(reading.y, reading.x);
            }
            return box;
        }
        // At the end of a line from a circle the text goes on in its direction.
        const bool isAfter = !isLinear && dot(dimension.offset, dimension.b - dimension.a) >= 0;
        if (place == Notation::Place::Level)
        {
            if (isAfter)
                box.at.x += along.x < 0 ? -size.x / 2 : size.x / 2;
            return box;
        }
        // To be read from the left, or from below.
        const Vec2 reading = along.x < -1e-6 || (std::abs(along.x) <= 1e-6 && along.y > 0) ? along * -1.0 : along;
        box.angle = std::atan2(reading.y, reading.x);
        if (isAfter)
            box.at = box.at + along * (size.x / 2);
        if (place == Notation::Place::Within || !isLinear)
            return box;
        Vec2 up{reading.y, -reading.x};
        if (place == Notation::Place::Beyond)
            if (const auto measured = projection.toPixel(world.point(lerp(dimension.a, dimension.b, 0.5))); measured && dot(up, *at - *measured) < 0)
                up = up * -1.0;
        box.at = box.at + up * (size.y / 2 + 1);
        return box;
    }

    std::vector<Vec3> arrowHead(Vec3 from, Vec3 way)
    {
        const Vec3 tip = from + way, back = from + way * 0.45, u = anyPerpendicular(normalized(way)) * (length(way) * 0.3), v = cross(normalized(way), u);
        return {tip, back + u, back - u, tip, back + v, back - v, back + u, back + v, back - u, back - u, back - v, back + u};
    }

    std::array<Vec3, 4> cornersOf(const Section& section)
    {
        const PlaneFrame frame(section.plane);
        const Vec3 u = frame.u * (section.size / 2), v = frame.v * (section.size / 2), c = section.center;
        return {c - u - v, c + u - v, c + u + v, c - u + v};
    }

    std::optional<Entity> View::pick(Vec2 pixel) const
    {
        const Model& model = document_.model();
        const Definition& active = document_.activeContent();
        const Transform world = document_.activeTransform();
        for (const Id n : active.notes.ids())
            if (const auto box = labelOf(active.notes[n], world, projection_, model.notation); box && box->contains(pixel) && isShown(model, active.notes[n]))
                return Entity{Entity::Kind::Note, n};
        for (const Id n : active.dimensions.ids())
            if (const auto box = labelOf(active.dimensions[n], world, projection_, model); box && isShown(model, active.dimensions[n]))
            {
                if (box->contains(pixel))
                    return Entity{Entity::Kind::Dimension, n};
                const auto [p, q] = lineOf(active.dimensions[n], world);
                const auto pp = projection_.toPixel(p), qq = projection_.toPixel(q);
                if (pp && qq && length(*pp + (*qq - *pp) * nearestOnSegment(*pp, *qq, pixel) - pixel) <= 4)
                    return Entity{Entity::Kind::Dimension, n};
            }

        constexpr double radius = 6;
        for (const EdgeHit& edge : edgesNear(pixel, radius))
        {
            if (edge.place.where == Place::Where::Outside || !isVisible(edge.point))
                continue;
            return edge.isActive() ? Entity{Entity::Kind::Edge, edge.edge} : Entity{Entity::Kind::Instance, edge.place.instance};
        }
        const auto nearLine = [&](Vec3 a, Vec3 b) {
            if (!projection_.clip(a, b))
                return false;
            const auto pa = projection_.toPixel(a), pb = projection_.toPixel(b);
            return pa && pb && length(*pa + (*pb - *pa) * nearestOnSegment(*pa, *pb, pixel) - pixel) <= radius;
        };
        if (model.style.showGuides)
            for (const Id g : active.guides.ids())
            {
                if (!isShown(model, active.guides[g]))
                    continue;
                const Guide& guide = active.guides[g];
                const Vec3 p = world.point(guide.point);
                const Vec3 reach = guide.isLine() ? normalized(world.vector(guide.direction)) * 1e6 : Vec3{};
                // A guide in front of or behind a face is seen; one inside a body is not.
                if (const Vec3 from = guide.from ? world.point(*guide.from) : p; guide.from && nearLine(from, p))
                {
                    const Ray ray = projection_.ray(pixel);
                    const auto near = nearestOfLines(ray.origin, ray.direction, from, p - from);
                    if (isVisible(near ? lerp(from, p, std::clamp(near->second, 0.0, 1.0)) : p))
                        return Entity{Entity::Kind::Guide, g};
                }
                else if (nearLine(p - reach, p + reach))
                {
                    const Ray ray = projection_.ray(pixel);
                    const auto near = guide.isLine() ? nearestOfLines(ray.origin, ray.direction, p, reach) : std::nullopt;
                    if (isVisible(near ? p + reach * near->second : p))
                        return Entity{Entity::Kind::Guide, g};
                }
            }
        if (model.style.showSections)
            for (const Id s : active.sections.ids())
            {
                if (!isShown(model, active.sections[s]))
                    continue;
                const auto corners = cornersOf(active.sections[s]);
                for (std::size_t i = 0; i < 4; ++i)
                    if (nearLine(world.point(corners[i]), world.point(corners[(i + 1) % 4])))
                        return Entity{Entity::Kind::Section, s};
            }
        if (const auto face = faceAt(pixel); face && face->place.where != Place::Where::Outside)
            return face->isActive() ? Entity{Entity::Kind::Face, face->face} : Entity{Entity::Kind::Instance, face->place.instance};
        return std::nullopt;
    }

    Selection View::pickRectangle(Vec2 a, Vec2 b, bool touching) const
    {
        const Vec2 low{std::min(a.x, b.x), std::min(a.y, b.y)}, high{std::max(a.x, b.x), std::max(a.y, b.y)};
        const auto inside = [&](Vec2 p) { return p.x >= low.x && p.y >= low.y && p.x <= high.x && p.y <= high.y; };
        // How much of a line in the model is in the rectangle: nothing, a part, or all of it.
        enum class Part { None, Some, All };
        const auto partOf = [&](Vec3 p, Vec3 q) {
            const auto before = std::pair{p, q};
            if (!projection_.clip(p, q))
                return Part::None;
            const auto from = projection_.toPixel(p), to = projection_.toPixel(q);
            if (!from || !to)
                return Part::None;
            if (inside(*from) && inside(*to))
                return before == std::pair{p, q} ? Part::All : Part::Some;
            // Cut the segment at the four sides.
            double start = 0, end = 1;
            const Vec2 d = *to - *from;
            const auto cut = [&](double slope, double room) {
                if (slope == 0)
                    return room >= 0;
                const double t = room / slope;
                if (slope < 0)
                    start = std::max(start, t);
                else
                    end = std::min(end, t);
                return start <= end;
            };
            return cut(-d.x, from->x - low.x) && cut(d.x, high.x - from->x) && cut(-d.y, from->y - low.y) && cut(d.y, high.y - from->y) ? Part::Some : Part::None;
        };

        const Model& model = document_.model();
        const Definition& active = document_.activeContent();
        const Transform world = document_.activeTransform();
        Selection chosen;
        std::map<Id, std::pair<bool, bool>> instances; // whether something is inside, whether something is outside
        for (const Place& place : places_)
        {
            if (place.where == Place::Where::Outside)
                continue;
            const Mesh& mesh = model.definition(place.definition).mesh;
            const Shape& shape = this->shape(place);
            std::map<Id, Part> parts;
            for (const auto& edge : shape.edges)
            {
                if (!isShown(model, mesh.edges[edge.id]))
                    continue;
                const Part part = partOf(place.world.point(edge.a), place.world.point(edge.b));
                parts[edge.id] = part;
                if (place.where == Place::Where::Inside)
                {
                    auto& [in, out] = instances[place.instance];
                    in = in || part != Part::None;
                    out = out || part != Part::All;
                }
                else if (part == Part::All || (touching && part == Part::Some))
                {
                    if (!mesh.edges[edge.id].soft || model.style.showHidden)
                        chosen.insert({Entity::Kind::Edge, edge.id});
                }
            }
            if (place.where != Place::Where::Active)
                continue;
            for (const auto& face : shape.faces)
            {
                if (!isShown(model, mesh.faces[face.id]))
                    continue;
                bool all = true, some = false;
                for (const Id e : mesh.faceEdges(face.id))
                {
                    const auto [p, q] = mesh.ends(e);
                    const auto known = parts.find(e);
                    const Part part = known != parts.end() ? known->second : partOf(world.point(p), world.point(q));
                    all = all && part == Part::All;
                    some = some || part != Part::None;
                }
                if (touching && !some)
                {
                    // The rectangle may be wholly inside the face.
                    const Ray ray = projection_.ray((low + high) * 0.5);
                    const auto t = face.plane.hit({world.inverse().point(ray.origin), world.inverse().vector(ray.direction)});
                    some = t && mesh.faceContains(face.id, world.inverse().point(ray.at(*t)));
                }
                if (all || (touching && some))
                    chosen.insert({Entity::Kind::Face, face.id});
            }
        }
        for (const auto& [i, seen] : instances)
            if (seen.first && (touching || !seen.second))
                chosen.insert({Entity::Kind::Instance, i});
        const auto take = [&](Entity::Kind kind, Id id, Part part) {
            if (part == Part::All || (touching && part == Part::Some))
                chosen.insert({kind, id});
        };
        for (const Id g : active.guides.ids())
        {
            const Guide& guide = active.guides[g];
            const Vec3 p = world.point(guide.point), reach = world.vector(guide.direction) * 1e6;
            if (isShown(model, guide))
                take(Entity::Kind::Guide, g, guide.from ? partOf(world.point(*guide.from), p) : partOf(p - reach, p + reach));
        }
        for (const Id n : active.notes.ids())
            if (const auto box = labelOf(active.notes[n], world, projection_, model.notation); box && isShown(model, active.notes[n]) && inside(box->at) && inside(box->at + box->size))
                chosen.insert({Entity::Kind::Note, n});
        for (const Id n : active.dimensions.ids())
        {
            if (!isShown(model, active.dimensions[n]) || !isLegible(active.dimensions[n], world, projection_, model.notation))
                continue;
            const auto [p, q] = lineOf(active.dimensions[n], world);
            take(Entity::Kind::Dimension, n, partOf(p, q));
        }
        if (model.style.showSections)
            for (const Id s : active.sections.ids())
            {
                if (!isShown(model, active.sections[s]))
                    continue;
                const auto corners = cornersOf(active.sections[s]);
                bool all = true, some = false;
                for (std::size_t i = 0; i < 4; ++i)
                {
                    const Part part = partOf(world.point(corners[i]), world.point(corners[(i + 1) % 4]));
                    all = all && part == Part::All;
                    some = some || part != Part::None;
                }
                if (all || (touching && some))
                    chosen.insert({Entity::Kind::Section, s});
            }
        return chosen;
    }
}
