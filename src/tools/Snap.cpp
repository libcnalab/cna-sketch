// SPDX-License-Identifier: MIT
#include "tools/Snap.hpp"

namespace sketch
{
    Color colorAlong(const Transform& axes, Vec3 direction)
    {
        return parallel(direction, axes.x, 1e-3) ? colors::RED : parallel(direction, axes.y, 1e-3) ? colors::GREEN : parallel(direction, axes.z, 1e-3) ? colors::BLUE : colors::BLACK;
    }

    namespace
    {
        constexpr double POINT_RADIUS = 10, LINE_RADIUS = 8, EDGE_RADIUS = 7, ALIGNED_RADIUS = 6;
        constexpr std::size_t MOST_POINTS = 6;

        struct Line
        {
            Vec3 origin, direction;
            Color color;
            std::string tip;
        };

        struct Candidate
        {
            Vec3 point;
            Snap::Kind kind;
            double pixels;
            std::string tip;
            Color color;
        };

        std::optional<double> pixelsTo(const Projection& projection, Vec3 p, Vec2 pixel)
        {
            const auto at = projection.toPixel(p);
            return at ? std::optional(length(*at - pixel)) : std::nullopt;
        }

        /// The point of a line that is nearest to what is seen at a pixel; nothing where the line runs into the depth.
        std::optional<Vec3> pointOn(const Projection& projection, const Ray& ray, Vec3 origin, Vec3 direction)
        {
            if (length(cross(ray.direction, direction)) < 0.03 * length(direction))
                return std::nullopt;
            const auto near = nearestOfLines(ray.origin, ray.direction, origin, direction);
            if (!near || (projection.camera().perspective && near->first <= 0))
                return std::nullopt;
            return origin + direction * near->second;
        }
    }

    Plane planeBehind(const Projection& projection, Vec2 pixel, Vec3 through, const Transform& axes)
    {
        const Ray ray = projection.ray(pixel);
        const Vec3 x = normalized(axes.x), y = normalized(axes.y), z = normalized(axes.z);
        const bool perspective = projection.camera().perspective;
        const Plane ground = Plane::through(through, z);
        const auto t = ground.hit(ray);
        if (t && (*t > 0 || !perspective) && std::abs(dot(ray.direction, z)) > 0.05)
            return ground;
        // Upright, facing the viewer as much as possible.
        const Plane upright = Plane::through(through, std::abs(dot(ray.direction, x)) > std::abs(dot(ray.direction, y)) ? x : y);
        const auto u = upright.hit(ray);
        if (u && (*u > 0 || !perspective))
            return upright;
        return Plane::through(through, -ray.direction);
    }

    void Inference::forget()
    {
        points_.clear();
        edge_.reset();
        ends_.clear();
    }

    void Inference::visit(Vec3 point)
    {
        std::erase_if(points_, [&](Vec3 p) { return same(p, point); });
        points_.push_front(point);
        if (points_.size() > MOST_POINTS)
            points_.pop_back();
    }

    Snap Inference::find(const View& view, const Request& request)
    {
        const Projection& projection = view.projection();
        const Ray ray = projection.ray(request.pixel);
        const Style& style = view.document().model().style;
        const Vec3 axes[3] = {normalized(request.axes.x), normalized(request.axes.y), normalized(request.axes.z)};
        const Vec3 origin = request.axes.t;
        static constexpr Color axisColors[3] = {colors::RED, colors::GREEN, colors::BLUE};
        static constexpr const char* axisNames[3] = {"Red", "Green", "Blue"};

        // Where the thing is that is meant.
        const auto named = [&](const Place& place, const std::string& what) {
            const bool component = view.document().model().definition(place.definition).kind == Definition::Kind::Component;
            return what + (place.where == Place::Where::Active ? "" : place.where == Place::Where::Outside ? " Outside the Group" : component ? " in Component" : " in Group");
        };

        // ---- what is under the mouse ----
        std::vector<EdgeHit> edges;
        if (request.edges)
            edges = view.edgesNear(request.pixel, POINT_RADIUS);
        std::vector<Candidate> candidates;
        const auto offer = [&](Vec3 p, Snap::Kind kind, double radius, const std::string& tip, Color color) {
            if (const auto pixels = pixelsTo(projection, p, request.pixel); pixels && *pixels <= radius)
                candidates.push_back({p, kind, *pixels, tip, color});
        };
        std::vector<std::pair<Vec3, Vec3>> guides; // a point and a direction
        if (request.edges)
        {
            offer(origin, Snap::Kind::Origin, POINT_RADIUS, "Origin", colors::ORANGE);
            for (std::size_t i = 0; i < edges.size(); ++i)
            {
                const EdgeHit& e = edges[i];
                const std::string end = named(e.place, "Endpoint");
                offer(e.a, Snap::Kind::Endpoint, POINT_RADIUS, end, e.isActive() ? colors::GREEN : colors::VIOLET);
                offer(e.b, Snap::Kind::Endpoint, POINT_RADIUS, end, e.isActive() ? colors::GREEN : colors::VIOLET);
                offer(lerp(e.a, e.b, 0.5), Snap::Kind::Midpoint, LINE_RADIUS, named(e.place, "Midpoint"), e.isActive() ? colors::CYAN : colors::VIOLET);
                // Edges of different groups cross without a common vertex.
                for (std::size_t k = 0; k < i && i < 24; ++k)
                    if (const auto near = nearestOfLines(e.a, e.b - e.a, edges[k].a, edges[k].b - edges[k].a);
                        near && near->first >= 0 && near->first <= 1 && near->second >= 0 && near->second <= 1)
                    {
                        const Vec3 p = lerp(e.a, e.b, near->first), q = lerp(edges[k].a, edges[k].b, near->second);
                        if (same(p, q))
                            offer(p, Snap::Kind::Intersection, LINE_RADIUS, "Intersection", colors::BLACK);
                    }
            }
            for (const Place& place : view.places())
                for (const Vec3 center : view.shape(place).centers)
                    offer(place.world.point(center), Snap::Kind::Center, LINE_RADIUS, "Center", colors::MAGENTA);
            if (style.showGuides)
                for (const Place& place : view.places())
                {
                    const Definition& d = view.document().model().definition(place.definition);
                    for (const Id g : d.guides.ids())
                    {
                        if (!isShown(view.document().model(), d.guides[g]))
                            continue;
                        const Vec3 p = place.world.point(d.guides[g].point);
                        if (!d.guides[g].isLine())
                        {
                            offer(p, Snap::Kind::GuidePoint, POINT_RADIUS, "Guide Point", colors::BLACK);
                            if (!d.guides[g].from)
                                continue;
                            const Vec3 from = place.world.point(*d.guides[g].from);
                            const double reach = distance(from, p);
                            if (reach <= TOLERANCE)
                                continue;
                            const Vec3 way = (p - from) / reach;
                            if (const auto on = pointOn(projection, ray, from, way); on && dot(*on - from, way) >= 0 && dot(*on - from, way) <= reach)
                                if (const auto pixels = pixelsTo(projection, *on, request.pixel); pixels && *pixels <= LINE_RADIUS)
                                    guides.emplace_back(*on, way);
                        }
                        else if (const Vec3 direction = normalized(place.world.vector(d.guides[g].direction)); true)
                            if (const auto on = pointOn(projection, ray, p, direction))
                                if (const auto pixels = pixelsTo(projection, *on, request.pixel); pixels && *pixels <= LINE_RADIUS)
                                    guides.emplace_back(*on, direction);
                    }
                }
            for (std::size_t i = 0; i < guides.size(); ++i)
            {
                for (std::size_t k = 0; k < i; ++k)
                    if (const auto near = nearestOfLines(guides[i].first, guides[i].second, guides[k].first, guides[k].second))
                    {
                        const Vec3 p = guides[i].first + guides[i].second * near->first;
                        if (same(p, guides[k].first + guides[k].second * near->second))
                            offer(p, Snap::Kind::Intersection, POINT_RADIUS, "Intersection", colors::BLACK);
                    }
                for (const EdgeHit& e : edges)
                    if (const auto near = nearestOfLines(guides[i].first, guides[i].second, e.a, e.b - e.a); near && near->second >= 0 && near->second <= 1)
                    {
                        const Vec3 p = guides[i].first + guides[i].second * near->first;
                        if (same(p, lerp(e.a, e.b, near->second)))
                            offer(p, Snap::Kind::Intersection, POINT_RADIUS, "Intersection", colors::BLACK);
                    }
            }
        }
        // Better kinds first, but a corner that is far away does not beat a midpoint right under the mouse.
        std::ranges::stable_sort(candidates, {}, [](const Candidate& c) { return c.pixels - 3.0 * (static_cast<int>(c.kind) - static_cast<int>(Snap::Kind::Intersection)) / 5; });
        std::optional<Candidate> point;
        for (const Candidate& c : candidates)
            if (view.isVisible(c.point))
            {
                point = c;
                break;
            }
        const EdgeHit* edge = nullptr;
        for (const EdgeHit& e : edges)
            if (e.pixels <= EDGE_RADIUS && view.isVisible(e.point))
            {
                edge = &e;
                break;
            }
        const auto face = view.faceAt(request.pixel);

        const auto fromPoint = [](const Candidate& c) {
            Snap snap;
            snap.kind = c.kind;
            snap.point = c.point;
            snap.tip = c.tip;
            snap.color = c.color;
            return snap;
        };
        const auto fromEdge = [&](const EdgeHit& e) {
            Snap snap;
            snap.kind = Snap::Kind::Edge;
            snap.point = e.point;
            snap.tip = named(e.place, "On Edge");
            snap.color = e.isActive() ? colors::RED : colors::VIOLET;
            snap.direction = normalized(e.b - e.a);
            snap.edge = {e.a, e.b};
            return snap;
        };
        const auto fromFace = [&](const FaceHit& f) {
            Snap snap;
            snap.kind = Snap::Kind::Face;
            snap.point = f.point;
            snap.tip = named(f.place, "On Face");
            snap.color = f.isActive() ? colors::BLUE : colors::VIOLET;
            snap.plane = f.plane;
            snap.face = f.isActive() ? f.face : NONE;
            return snap;
        };

        const auto remembered = [&] {
            std::vector<Vec3> all(points_.begin(), points_.end());
            for (const Vec3 p : ends_)
                if (std::ranges::none_of(all, [&](Vec3 k) { return same(k, p); }))
                    all.push_back(p);
            if (request.base)
                std::erase_if(all, [&](Vec3 p) { return same(p, *request.base); });
            return all;
        };

        // ---- with a restriction, what is under the mouse only says how far ----
        if (request.lock || (request.planeOnly && request.plane))
        {
            const Lock lock = request.lock ? *request.lock : Lock{Lock::Kind::Plane, request.plane->normal * request.plane->offset, request.plane->normal, colors::BLACK, ""};
            Snap snap;
            snap.color = lock.color;
            snap.tip = lock.name;
            const auto bring = [&](Vec3 p) {
                if (lock.kind == Lock::Kind::Plane)
                    return Plane::through(lock.point, lock.direction).project(p);
                const Vec3 d = normalized(lock.direction);
                return lock.point + d * dot(p - lock.point, d);
            };
            if (lock.kind == Lock::Kind::Line)
            {
                snap.kind = Snap::Kind::Direction;
                snap.from = lock.point;
                snap.direction = normalized(lock.direction);
            }
            else
            {
                snap.kind = Snap::Kind::Plane;
                snap.plane = Plane::through(lock.point, lock.direction);
            }
            if (point)
            {
                visit(point->point);
                snap.refers = true;
                const bool on = same(bring(point->point), point->point);
                snap.point = bring(point->point);
                snap.tip = on ? point->tip : (lock.name.empty() ? "" : lock.name + ", ") + "From " + point->tip;
                snap.color = on ? point->color : lock.color;
                if (on)
                    snap.kind = point->kind;
                return snap;
            }
            if (edge)
            {
                edge_ = normalized(edge->b - edge->a);
                ends_ = {edge->a, edge->b};
                // Where the edge meets the line or the plane, if it does near the mouse.
                std::optional<Vec3> meeting;
                if (lock.kind == Lock::Kind::Plane)
                {
                    if (const auto t = snap.plane->hit({edge->a, edge->b - edge->a}); t && *t >= 0 && *t <= 1)
                        meeting = edge->a + (edge->b - edge->a) * *t;
                    else if (snap.plane->contains(edge->a) && snap.plane->contains(edge->b))
                        meeting = edge->point;
                }
                else if (const auto near = nearestOfLines(lock.point, snap.direction, edge->a, edge->b - edge->a); near && near->second >= 0 && near->second <= 1)
                    if (const Vec3 p = lock.point + snap.direction * near->first; same(p, lerp(edge->a, edge->b, near->second)))
                        meeting = p;
                if (meeting)
                    if (const auto pixels = pixelsTo(projection, *meeting, request.pixel); pixels && *pixels <= POINT_RADIUS)
                    {
                        snap.point = *meeting;
                        snap.kind = Snap::Kind::Edge;
                        snap.tip = "On Edge";
                        snap.color = colors::RED;
                        return snap;
                    }
            }
            if (lock.kind == Lock::Kind::Line)
            {
                if (request.lock && face && !parallel(face->plane.normal, snap.direction, 1e-9) && std::abs(dot(face->plane.normal, snap.direction)) > 1e-3)
                {
                    // Up to the plane of a face, as when drawing something as high as another thing.
                    const auto on = pointOn(projection, ray, lock.point, snap.direction);
                    const auto t = face->plane.hit({lock.point, snap.direction});
                    const auto pixels = on ? pixelsTo(projection, *on, request.pixel) : std::nullopt;
                    if (t && (!pixels || *pixels > 3 * POINT_RADIUS))
                    {
                        snap.point = lock.point + snap.direction * *t;
                        snap.tip = lock.name + ", To Face";
                        snap.refers = true;
                        return snap;
                    }
                }
                const auto on = pointOn(projection, ray, lock.point, snap.direction);
                snap.point = on ? *on : lock.point;
            }
            else
            {
                const auto t = snap.plane->hit(ray);
                if (t && (*t > 0 || !projection.camera().perspective))
                    snap.point = ray.at(*t);
                else
                    snap.point = request.base ? *request.base : lock.point;
                // Directions within the plane are offered as elsewhere.
                if (request.base && snap.plane->contains(*request.base))
                    for (int i = 0; i < 3; ++i)
                        if (std::abs(dot(axes[i], snap.plane->normal)) < 1e-6)
                            if (const auto on = pointOn(projection, ray, *request.base, axes[i]))
                                if (const auto pixels = pixelsTo(projection, *on, request.pixel); pixels && *pixels <= LINE_RADIUS)
                                {
                                    snap.kind = Snap::Kind::Direction;
                                    snap.point = *on;
                                    snap.from = request.base;
                                    snap.direction = axes[i];
                                    snap.color = axisColors[i];
                                    snap.tip = std::string("On ") + axisNames[i] + " Axis";
                                }
                // So are lines from other points that lie in it.
                if (request.aligns && snap.kind == Snap::Kind::Plane)
                {
                    double least = LINE_RADIUS;
                    for (const Vec3 p : remembered())
                        for (int i = 0; i < 3 && snap.plane->contains(p); ++i)
                            if (std::abs(dot(axes[i], snap.plane->normal)) < 1e-6)
                                if (const auto on = pointOn(projection, ray, p, axes[i]))
                                    if (const auto pixels = pixelsTo(projection, *on, request.pixel); pixels && *pixels < least)
                                    {
                                        least = *pixels;
                                        snap.kind = Snap::Kind::Aligned;
                                        snap.point = *on;
                                        snap.from = p;
                                        snap.direction = axes[i];
                                        snap.color = axisColors[i];
                                        snap.tip = std::string("On ") + axisNames[i] + " Axis from Point";
                                    }
                }
            }
            return snap;
        }

        if (point)
        {
            visit(point->point);
            return fromPoint(*point);
        }

        // ---- lines that are offered ----
        std::vector<Line> lines;
        if (request.base)
        {
            for (int i = 0; i < 3; ++i)
                lines.push_back({*request.base, axes[i], axisColors[i], std::string("On ") + axisNames[i] + " Axis"});
            if (edge_ && !edge)
            {
                const auto isAxis = [&](Vec3 d) { return std::ranges::any_of(axes, [&](Vec3 a) { return parallel(a, d, 1e-4); }); };
                if (!isAxis(*edge_))
                    lines.push_back({*request.base, *edge_, colors::MAGENTA, "Parallel to Edge"});
                const Plane plane = face ? face->plane : request.plane ? *request.plane : planeBehind(projection, request.pixel, *request.base, request.axes);
                if (const Vec3 across = normalized(cross(plane.normal, *edge_)); length(across) > 0.5 && std::abs(dot(plane.normal, *edge_)) < 1e-6 && !isAxis(across))
                    lines.push_back({*request.base, across, colors::MAGENTA, "Perpendicular to Edge"});
            }
        }
        const std::size_t fromBase = lines.size();
        const std::vector<Vec3> known = remembered();
        for (const Vec3 p : known)
            for (int i = 0; i < 3; ++i)
                lines.push_back({p, axes[i], axisColors[i], std::string("On ") + axisNames[i] + " Axis from Point"});

        struct Near
        {
            const Line* line;
            Vec3 point;
            double pixels;
        };
        const auto nearest = [&](std::size_t from, std::size_t to, const Plane* within = nullptr) {
            std::optional<Near> best;
            for (std::size_t i = from; i < to; ++i)
                if (within != nullptr && (!within->contains(lines[i].origin) || std::abs(dot(within->normal, lines[i].direction)) >= 1e-6))
                    continue;
                else if (const auto on = pointOn(projection, ray, lines[i].origin, lines[i].direction))
                    if (const auto pixels = pixelsTo(projection, *on, request.pixel); pixels && *pixels <= LINE_RADIUS && (!best || *pixels < best->pixels - 1e-9))
                        best = Near{&lines[i], *on, *pixels};
            return best;
        };
        const auto along = nearest(0, fromBase);
        const auto aligned = nearest(fromBase, lines.size());
        const auto fromLine = [&](const Near& near, Snap::Kind kind) {
            Snap snap;
            snap.kind = kind;
            snap.point = near.point;
            snap.tip = near.line->tip;
            snap.color = near.line->color;
            snap.from = near.line->origin;
            snap.direction = near.line->direction;
            return snap;
        };
        /// Beside the plane that is meant, the line has to be nearer, and where it is must be seen. Nothing begins there: who points at the
        /// ground or at a face means it, and many tools want to know which face it is.
        const auto inTheAir = [&]() -> std::optional<Snap> {
            if (!request.base || request.plane || !aligned || aligned->pixels > ALIGNED_RADIUS || !view.isVisible(aligned->point))
                return std::nullopt;
            const Vec3 way = aligned->point - *request.base;
            if (request.air == Request::Air::Never || (request.air == Request::Air::AxisPlanes && std::ranges::none_of(axes, [&](Vec3 axis) { return std::abs(dot(way, axis)) <= TOLERANCE; })))
                return std::nullopt;
            return fromLine(*aligned, Snap::Kind::Aligned);
        };
        const auto cross2 = [&](Vec3 a, Vec3 u, Vec3 b, Vec3 v) -> std::optional<Vec3> {
            const auto near = nearestOfLines(a, u, b, v);
            if (!near)
                return std::nullopt;
            const Vec3 p = a + u * near->first;
            const auto pixels = pixelsTo(projection, p, request.pixel);
            return same(p, b + v * near->second) && pixels && *pixels <= POINT_RADIUS ? std::optional(p) : std::nullopt;
        };

        if (edge)
        {
            edge_ = normalized(edge->b - edge->a);
            ends_ = {edge->a, edge->b};
            for (const auto& near : {along, aligned})
                if (near)
                    if (const auto p = cross2(near->line->origin, near->line->direction, edge->a, edge->b - edge->a))
                    {
                        Snap snap = fromLine(*near, Snap::Kind::Edge);
                        snap.point = *p;
                        snap.tip = "On Edge, " + near->line->tip;
                        return snap;
                    }
            // At a right angle to the edge from the point before.
            if (request.base)
            {
                const Vec3 foot = edge->a + *edge_ * dot(*request.base - edge->a, *edge_);
                const double t = dot(foot - edge->a, *edge_) / std::max(1e-12, distance(edge->a, edge->b));
                if (const auto pixels = pixelsTo(projection, foot, request.pixel); pixels && *pixels <= LINE_RADIUS && t >= 0 && t <= 1 && !same(foot, *request.base))
                {
                    Snap snap = fromEdge(*edge);
                    snap.point = foot;
                    snap.tip = "Perpendicular to Edge";
                    snap.color = colors::MAGENTA;
                    snap.from = request.base;
                    return snap;
                }
            }
            return fromEdge(*edge);
        }
        for (const auto& [p, direction] : guides)
        {
            Snap snap;
            snap.kind = Snap::Kind::Guide;
            snap.point = p;
            snap.tip = "On Guide";
            snap.direction = direction;
            if (along)
                if (const auto crossing = cross2(along->line->origin, along->line->direction, p, direction))
                {
                    snap.point = *crossing;
                    snap.tip = "On Guide, " + along->line->tip;
                    snap.from = along->line->origin;
                    snap.color = along->line->color;
                }
            if (view.isVisible(snap.point))
                return snap;
        }
        if (along)
        {
            // Together with a line from another point it gives a corner, as the last one of a rectangle.
            for (std::size_t i = fromBase; i < lines.size(); ++i)
                if (const auto p = cross2(along->line->origin, along->line->direction, lines[i].origin, lines[i].direction))
                {
                    Snap snap = fromLine(*along, Snap::Kind::Direction);
                    snap.point = *p;
                    snap.tip += ", From Point";
                    snap.trace = {lines[i].origin, lines[i].color};
                    snap.refers = true;
                    return snap;
                }
            // As high, or as far along the line, as another point; of several the one visited last.
            std::optional<Vec3> level;
            double least = ALIGNED_RADIUS + 0.5;
            for (const Vec3 p : known)
            {
                const Vec3 foot = along->line->origin + along->line->direction * dot(p - along->line->origin, along->line->direction);
                if (const auto pixels = pixelsTo(projection, foot, request.pixel); pixels && *pixels < least - 0.5 && !same(foot, along->line->origin) && !same(foot, p))
                {
                    least = *pixels;
                    level = p;
                }
            }
            if (level)
            {
                Snap snap = fromLine(*along, Snap::Kind::Direction);
                snap.point = along->line->origin + along->line->direction * dot(*level - along->line->origin, along->line->direction);
                snap.tip += ", Level with Point";
                snap.trace = {*level, colors::BLACK};
                snap.refers = true;
                return snap;
            }
            // Where the line meets a face under the mouse.
            if (face && std::abs(dot(face->plane.normal, along->line->direction)) > 1e-3)
                if (const auto t = face->plane.hit({along->line->origin, along->line->direction}))
                    if (const Vec3 p = along->line->origin + along->line->direction * *t; pixelsTo(projection, p, request.pixel).value_or(1e9) <= POINT_RADIUS && *t != 0)
                    {
                        Snap snap = fromLine(*along, Snap::Kind::Direction);
                        snap.point = p;
                        snap.tip += ", On Face";
                        snap.plane = face->plane;
                        return snap;
                    }
            // A line that goes through a body is not meant.
            if (!face || face->plane.contains(along->point) || view.isVisible(along->point))
                return fromLine(*along, Snap::Kind::Direction);
        }
        // Where lines from two points meet.
        if (aligned && request.base)
            for (std::size_t i = fromBase; i < lines.size(); ++i)
                if (const auto p = same(lines[i].origin, aligned->line->origin) ? std::nullopt : cross2(aligned->line->origin, aligned->line->direction, lines[i].origin, lines[i].direction);
                    p && request.air == Request::Air::Anywhere && view.isVisible(*p) && (!request.plane || request.plane->contains(*p)))
                {
                    Snap snap = fromLine(*aligned, Snap::Kind::Aligned);
                    snap.point = *p;
                    snap.tip = "From Two Points";
                    snap.trace = {lines[i].origin, lines[i].color};
                    return snap;
                }
        if (face)
        {
            Snap snap = fromFace(*face);
            if (const auto within = nearest(fromBase, lines.size(), &face->plane))
            {
                snap.point = within->point;
                snap.from = within->line->origin;
                snap.direction = within->line->direction;
                snap.color = within->line->color;
                snap.tip = "On Face, " + within->line->tip;
                snap.refers = true;
                return snap;
            }
            return inTheAir().value_or(snap);
        }
        const Plane plane = request.plane ? *request.plane : planeBehind(projection, request.pixel, request.base.value_or(origin), request.axes);
        Snap snap;
        snap.plane = plane;
        if (const auto within = nearest(fromBase, lines.size(), &plane))
        {
            snap = fromLine(*within, Snap::Kind::Aligned);
            snap.plane = plane;
            return snap;
        }
        if (const auto air = inTheAir())
            return *air;
        const auto t = plane.hit(ray);
        snap.point = t && (*t > 0 || !projection.camera().perspective) ? ray.at(*t) : ray.at(projection.camera().perspective ? distance(projection.camera().eye, projection.camera().target) : 0);
        return snap;
    }
}
