// SPDX-License-Identifier: MIT
#include "tools/ShapeTools.hpp"

#include <algorithm>
#include <map>
#include <queue>
#include <utility>

#include "core/Edit.hpp"

namespace sketch
{
    // ---- Offset ------------------------------------------------------------------------------------

    double OffsetTool::scale() const { return length(editor_.document.activeTransform().vector(path_ ? anyPerpendicular(path_->plane.normal) : X_AXIS)); }

    void OffsetTool::prepare(Inference::Request& request) const
    {
        if (!path_)
            return;
        request.plane = editor_.document.activeTransform().plane(path_->plane);
        request.planeOnly = true;
    }

    std::optional<OffsetTool::Path> OffsetTool::pathOfSelection() const
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const auto chosen = editor_.document.selected(Entity::Kind::Edge);
        if (chosen.size() < 2 || !editor_.document.selected(Entity::Kind::Face).empty())
            return std::nullopt;
        // One chain without forks, in one plane.
        std::map<Id, std::vector<Id>> at;
        for (const Id e : chosen)
        {
            at[mesh.edges[e].a].push_back(e);
            at[mesh.edges[e].b].push_back(e);
        }
        std::vector<Id> ends;
        for (const auto& [v, some] : at)
            if (some.size() == 1)
                ends.push_back(v);
            else if (some.size() != 2)
                return std::nullopt;
        if (!ends.empty() && ends.size() != 2)
            return std::nullopt;
        Path path;
        path.closed = ends.empty();
        Id v = ends.empty() ? at.begin()->first : ends[0], last = NONE;
        const Id first = v;
        do
        {
            path.points.push_back(mesh.position(v));
            Id e = NONE;
            for (const Id one : at[v])
                if (one != last)
                    e = one;
            if (e == NONE)
                break;
            const Id curve = mesh.edges[e].curve;
            path.curves.push_back(curve);
            path.radii.push_back(curve != NONE && mesh.curves.has(curve) ? mesh.curves[curve].radius : 0);
            v = mesh.edges[e].other(v);
            last = e;
        } while (v != first);
        if (path.curves.size() != chosen.size())
            return std::nullopt; // several chains
        const Vec3 normal = loopNormal(path.points);
        if (length(normal) < TOLERANCE)
            return std::nullopt;
        path.plane = Plane::through(path.points[0], normal);
        return std::ranges::all_of(path.points, [&](Vec3 p) { return path.plane.contains(p); }) ? std::optional(path) : std::nullopt;
    }

    std::optional<OffsetTool::Path> OffsetTool::pathAt(const Snap& snap) const
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const auto hit = editor_.view().faceAt(pixel_);
        Id face = snap.face;
        if (face == NONE && hit && hit->isActive())
            face = hit->face;
        if (face == NONE || !mesh.faces.has(face))
            return std::nullopt;
        // The border that is nearest: the outer one or that of a hole.
        const Vec3 at = local(hit && hit->isActive() && hit->face == face ? hit->point : snap.point);
        const Face& of = mesh.faces[face];
        const Loop* best = &of.outer;
        double nearest = INFINITY;
        const auto look = [&](const Loop& loop) {
            for (std::size_t i = 0; i < loop.size(); ++i)
            {
                const Vec3 a = mesh.position(loop[i]), b = mesh.position(loop[(i + 1) % loop.size()]);
                if (const double d = distance(at, lerp(a, b, nearestOnSegment(a, b, at))); d < nearest)
                {
                    nearest = d;
                    best = &loop;
                }
            }
        };
        look(of.outer);
        for (const auto& hole : of.holes)
            look(hole);
        Path path;
        path.plane = of.plane;
        path.points = mesh.points(*best);
        for (const Id e : mesh.loopEdges(*best))
        {
            const Id curve = mesh.edges[e].curve;
            path.curves.push_back(curve);
            path.radii.push_back(curve != NONE && mesh.curves.has(curve) ? mesh.curves[curve].radius : 0);
        }
        return path;
    }

    void OffsetTool::moved()
    {
        if (!path_)
        {
            const auto hit = editor_.view().faceAt(pixel_);
            hovered_ = hit && hit->isActive() ? hit->face : NONE;
            auto path = pathOfSelection();
            if (path)
                hovered_ = NONE;
            else
                path = pathAt(snap_);
            start_.reset();
            if (path)
                start_ = editor_.toWorld(nearestOn(*path, local(hit ? hit->point : snap_.point)));
            return;
        }
        const Vec3 at = path_->plane.project(local(snap_.point));
        const auto& points = path_->points;
        double nearest = INFINITY, side = 0;
        for (std::size_t i = 0; i + (path_->closed ? 0 : 1) < points.size(); ++i)
        {
            const Vec3 a = points[i], b = points[(i + 1) % points.size()];
            const double d = distance(at, lerp(a, b, nearestOnSegment(a, b, at)));
            // At a corner, where two are as near, the one that is seen more from the side.
            const double s = dot(cross(normalized(b - a), path_->plane.normal), at - a);
            if (d < nearest - TOLERANCE || (d < nearest + TOLERANCE && std::abs(s) > std::abs(side)))
            {
                nearest = std::min(nearest, d);
                side = s;
            }
        }
        by_ = rounded(std::copysign(std::isfinite(nearest) ? nearest : 0, side) * scale());
    }

    Vec3 OffsetTool::nearestOn(const Path& path, Vec3 at) const
    {
        Vec3 best = path.points.front();
        for (std::size_t i = 0; i + (path.closed ? 0 : 1) < path.points.size(); ++i)
        {
            const Vec3 a = path.points[i], b = path.points[(i + 1) % path.points.size()], p = lerp(a, b, nearestOnSegment(a, b, at));
            if (distance(at, p) < distance(at, best))
                best = p;
        }
        return best;
    }

    std::vector<OffsetPath> OffsetTool::result() const
    {
        const PlaneFrame frame(path_->plane);
        std::vector<Vec2> flat;
        for (const Vec3 p : path_->points)
            flat.push_back(frame.to2D(p));
        return offsetPath(flat, path_->closed, by_ / scale());
    }

    void OffsetTool::clicked()
    {
        doubled_ = false;
        if (path_)
        {
            const double before = last_;
            doubled_ = make() && length(pixel_ - begun_) < 4;
            repeated_ = before;
            return;
        }
        begun_ = pixel_;
        path_ = pathOfSelection();
        if (!path_)
            path_ = pathAt(snap_);
        if (!path_)
            editor_.tell("Click a face, or select two or more edges in one plane first.");
        by_ = 0;
    }

    bool OffsetTool::make()
    {
        const auto paths = result();
        lastPath_ = path_;
        if (paths.empty())
        {
            if (std::abs(by_) > TOLERANCE)
                editor_.tell("Nothing is left at that distance.");
            path_.reset();
            return false;
        }
        const PlaneFrame frame(path_->plane);
        editor_.document.begin("Offset");
        Mesh& mesh = editor_.document.mesh();
        Mesh::Drawing drawing = editor_.drawing();
        std::vector<Id> all;
        for (const OffsetPath& one : paths)
        {
            const std::size_t count = one.sources.size();
            const auto curveOf = [&](std::size_t i) { return path_->curves[static_cast<std::size_t>(one.sources[i % count])]; };
            // Pieces beside one arc are an arc again. A loop is begun where one of them begins.
            std::size_t start = 0;
            if (one.closed)
                while (start < count && curveOf(start) != NONE && curveOf(start) == curveOf(start + count - 1))
                    ++start;
            start %= count;
            for (std::size_t i = 0; i < count;)
            {
                const Id curve = curveOf(start + i);
                std::vector<Vec3> run{frame.to3D(one.points[(start + i) % one.points.size()])};
                std::size_t k = i;
                do
                    run.push_back(frame.to3D(one.points[(start + ++k) % one.points.size()]));
                while (k < count && curve != NONE && curveOf(start + k) == curve);
                Mesh::Drawing line = drawing;
                line.makeFaces = false;
                if (curve != NONE && mesh.curves.has(curve))
                {
                    Curve beside = mesh.curves[curve];
                    // The corners of a circle go outwards farther than its sides.
                    beside.radius = beside.kind == Curve::Kind::Freehand ? 0 : distance(run[0], beside.center);
                    line.curve = mesh.curves.add(beside);
                }
                for (const Id e : mesh.addPath(run, false, line).edges)
                    all.push_back(e);
                i = k;
            }
        }
        std::erase_if(all, [&](Id e) { return !mesh.edges.has(e); });
        drawing.makeFaces = path_->closed; // a line only divides what is there
        mesh.findFaces(all, drawing);
        editor_.document.commit();
        last_ = by_;
        made_ = editor_.document.revision();
        path_.reset();
        return true;
    }

    void OffsetTool::multiClick(Vec2, int clicks, Modifiers)
    {
        // The two clicks have made lines where the mouse is. What was meant is the distance of the time before.
        if (const bool doubled = std::exchange(doubled_, false); clicks == 2 && doubled && made_ == editor_.document.revision())
        {
            if (repeated_ == 0)
                return;
            editor_.document.undo();
            path_ = lastPath_;
            by_ = repeated_;
            (void)make();
            return;
        }
        if (clicks != 2 || last_ == 0)
            return;
        if (!path_)
        {
            path_ = pathAt(snap_);
            if (!path_)
                return;
        }
        by_ = last_;
        (void)make();
    }

    bool OffsetTool::enter(const std::string& text)
    {
        const auto value = parseLength(text, editor_.units());
        if (!value || std::abs(*value) <= TOLERANCE)
            return false;
        if (!path_)
        {
            if (made_ == 0 || made_ != editor_.document.revision() || !editor_.document.canUndo() || !lastPath_)
                return false;
            editor_.document.undo();
            path_ = lastPath_;
            by_ = last_;
        }
        by_ = by_ < 0 ? -*value : *value;
        (void)make();
        return true;
    }

    bool OffsetTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key != Key::Escape)
            return false; // there are no directions to keep
        return PointTool::key(key, pressed, modifiers);
    }

    void OffsetTool::cancel()
    {
        PointTool::cancel();
        start_.reset();
        path_.reset();
    }

    std::string OffsetTool::measure() const { return path_ ? formatLength(std::abs(by_), editor_.units()) : last_ != 0 ? formatLength(std::abs(last_), editor_.units()) : ""; }

    void OffsetTool::draw(Overlay& overlay) const
    {
        const Transform world = editor_.document.activeTransform();
        if (start_)
            overlay.dots.push_back({*start_, colors::RED, Overlay::Dot::Shape::Square, 9});
        if (hovered_ != NONE)
            overlay.hovered = {{Entity::Kind::Face, hovered_}};
        if (path_)
        {
            const PlaneFrame frame(path_->plane);
            if (start_ && by_ != 0)
                overlay.lines.push_back({*start_, snap_.point, colors::BLACK, 1, true});
            for (const auto& one : result())
            {
                std::vector<Vec3> points;
                for (const Vec2 p : one.points)
                    points.push_back(world.point(frame.to3D(p)));
                overlay.add(points, one.closed, colors::BLACK, 1.5);
            }
            if (!snap_.tip.empty() && snap_.kind != Snap::Kind::Plane)
                PointTool::draw(overlay);
            return;
        }
        if (start_)
            overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, "On Edge"};
    }

    // ---- Follow Me ---------------------------------------------------------------------------------

    std::optional<FollowMeTool::Way> FollowMeTool::chain(const Mesh& mesh, const std::set<Id>& edges)
    {
        if (edges.empty())
            return std::nullopt;
        std::map<Id, std::vector<Id>> at;
        for (const Id e : edges)
        {
            at[mesh.edges[e].a].push_back(e);
            at[mesh.edges[e].b].push_back(e);
        }
        Id v = NONE;
        std::size_t ends = 0;
        for (const auto& [vertex, some] : at)
        {
            if (some.size() > 2)
                return std::nullopt;
            if (some.size() == 1)
            {
                ++ends;
                v = v == NONE ? vertex : v;
            }
        }
        if (ends != 0 && ends != 2)
            return std::nullopt;
        Way way;
        way.closed = ends == 0;
        if (v == NONE)
            v = at.begin()->first;
        const Id first = v;
        Id last = NONE;
        std::size_t count = 0;
        do
        {
            const auto& some = at[v];
            way.points.push_back(mesh.position(v));
            const Id curve = mesh.edges[some[0]].curve;
            way.soft.push_back(some.size() == 2 && curve != NONE && curve == mesh.edges[some[1]].curve && mesh.curves.has(curve) && mesh.curves[curve].kind != Curve::Kind::Polygon ? 1 : 0);
            Id e = NONE;
            for (const Id one : some)
                if (one != last)
                    e = one;
            if (e == NONE)
                break;
            ++count;
            v = mesh.edges[e].other(v);
            last = e;
        } while (v != first);
        return count == edges.size() ? std::optional(way) : std::nullopt;
    }

    std::optional<FollowMeTool::Route> FollowMeTool::routeTo(Id edge) const
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const Face& profile = mesh.faces[profile_];
        const auto own = mesh.faceEdges(profile_);
        const std::set<Id> border(own.begin(), own.end());
        if (border.contains(edge))
            return std::nullopt;
        if (const auto at = std::ranges::find(route_.edges, edge); at != route_.edges.end())
            return Route{route_.start, {route_.edges.begin(), at + 1}};
        std::map<Id, std::size_t> passed; // vertices of the route until now, and how many edges lead to them
        if (!route_.edges.empty())
        {
            Id v = route_.start;
            passed.emplace(v, 0);
            for (std::size_t i = 0; i < route_.edges.size(); ++i)
                passed.emplace(v = mesh.edges[route_.edges[i]].other(v), i + 1);
        }
        // From both ends of the edge to the route, or to the corners in the plane of the profile, of which the nearest to it is best.
        std::map<Id, double> away;
        std::map<Id, Id> cameBy;
        using Entry = std::pair<double, Id>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        const Edge& to = mesh.edges[edge];
        for (const Id v : {to.a, to.b})
        {
            away[v] = 0;
            cameBy[v] = NONE;
            open.emplace(0, v);
        }
        Id begin = NONE;
        std::optional<std::size_t> goesOn;
        double best = INFINITY;
        const std::vector<Vec3> corners = mesh.points(profile.outer);
        while (!open.empty())
        {
            const auto [d, v] = open.top();
            open.pop();
            if (d > away[v] || d > best)
                continue;
            if (const auto at = passed.find(v); at != passed.end())
            {
                if (d < best || !goesOn || at->second > *goesOn)
                {
                    best = d;
                    begin = v;
                    goesOn = at->second;
                }
                continue;
            }
            if (const Vec3 p = mesh.position(v); profile.plane.contains(p))
            {
                double beside = INFINITY;
                for (std::size_t i = 0; i < corners.size(); ++i)
                {
                    const Vec3 a = corners[i], b = corners[(i + 1) % corners.size()];
                    beside = std::min(beside, distance(p, lerp(a, b, nearestOnSegment(a, b, p))));
                }
                if (d + 4 * beside < best)
                {
                    best = d + 4 * beside;
                    begin = v;
                    goesOn.reset();
                }
                continue; // the way leaves the plane of the profile at once
            }
            for (const Id e : mesh.vertices[v].edges)
            {
                if (border.contains(e) || e == edge)
                    continue;
                const Id next = mesh.edges[e].other(v);
                const double further = d + mesh.edgeLength(e);
                if (const auto known = away.find(next); known == away.end() || further < known->second)
                {
                    away[next] = further;
                    cameBy[next] = e;
                    open.emplace(further, next);
                }
            }
        }
        if (begin == NONE)
            return std::nullopt;
        Route route{begin, {}};
        if (goesOn)
            route = {route_.start, {route_.edges.begin(), route_.edges.begin() + static_cast<std::ptrdiff_t>(*goesOn)}};
        for (Id v = begin; cameBy[v] != NONE;)
        {
            const Id e = cameBy[v];
            route.edges.push_back(e);
            v = mesh.edges[e].other(v);
        }
        route.edges.push_back(edge);
        return route;
    }

    std::optional<FollowMeTool::Way> FollowMeTool::wayAlong(const Mesh& mesh, const Route& route, Vec3 upTo)
    {
        const auto isSmooth = [&](Id a, Id b) {
            const Id curve = mesh.edges[a].curve;
            return static_cast<char>(curve != NONE && curve == mesh.edges[b].curve && mesh.curves.has(curve) && mesh.curves[curve].kind != Curve::Kind::Polygon ? 1 : 0);
        };
        Way way{{mesh.position(route.start)}, {0}, false};
        Id v = route.start;
        for (std::size_t i = 0; i + 1 < route.edges.size(); ++i)
        {
            v = mesh.edges[route.edges[i]].other(v);
            way.points.push_back(mesh.position(v));
            way.soft.push_back(isSmooth(route.edges[i], route.edges[i + 1]));
        }
        if (same(upTo, way.points.back()))
            way.soft.back() = 0;
        else if (way.points.size() > 2 && mesh.edges[route.edges.back()].other(v) == route.start && same(upTo, way.points.front()))
        {
            way.closed = true;
            way.soft.front() = isSmooth(route.edges.back(), route.edges.front());
        }
        else
        {
            way.points.push_back(upTo);
            way.soft.push_back(0);
        }
        return way.points.size() > 1 ? std::optional(std::move(way)) : std::nullopt;
    }

    void FollowMeTool::moved()
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const auto hit = editor_.view().faceAt(pixel_);
        if (profile_ == NONE)
        {
            hovered_ = hit && hit->isActive() ? hit->face : NONE;
            return;
        }
        if (modifiers_.alt && hit && hit->isActive() && hit->face != profile_ && mesh.faces.has(hit->face))
        {
            // Once around the face under the mouse.
            const auto border = mesh.loopEdges(mesh.faces[hit->face].outer);
            way_ = chain(mesh, {border.begin(), border.end()});
            return;
        }
        for (const EdgeHit& edge : editor_.view().edgesNear(pixel_, 14))
            if (edge.isActive() && editor_.view().isVisible(edge.point))
                if (auto route = routeTo(edge.edge))
                {
                    // Corners and middles of edges draw the mouse to them here, too.
                    const Vec3 a = mesh.position(mesh.edges[edge.edge].a), b = mesh.position(mesh.edges[edge.edge].b);
                    const Vec3 seen = local(edge.point), found = local(snap_.point);
                    const auto on = [&](Vec3 p) { return lerp(a, b, nearestOnSegment(a, b, p)); };
                    way_ = wayAlong(mesh, *route, hasSnap_ && same(on(found), found) ? on(found) : on(seen));
                    route_ = std::move(*route);
                    return;
                }
    }

    void FollowMeTool::clicked()
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        if (profile_ != NONE)
        {
            if (way_)
                make(*way_);
            else
                editor_.tell("Move along edges that begin at the profile.");
            return;
        }
        if (hovered_ == NONE)
        {
            editor_.tell("Click the face that is to follow a path.");
            return;
        }
        profile_ = hovered_;
        way_.reset();
        route_ = {};
        // What is selected already is the path: edges, or the border of a face.
        std::set<Id> edges = editor_.document.selected(Entity::Kind::Edge);
        const auto faces = editor_.document.selected(Entity::Kind::Face);
        if (faces.size() == 1 && *faces.begin() != profile_)
        {
            const auto border = mesh.loopEdges(mesh.faces[*faces.begin()].outer);
            edges = {border.begin(), border.end()};
        }
        if (faces.contains(profile_) || edges.empty())
            return;
        if (std::ranges::all_of(mesh.faceEdges(profile_), [&](Id e) { return edges.contains(e); }))
            return; // the profile itself is selected
        if (const auto way = chain(mesh, edges))
            make(*way);
        else
        {
            editor_.tell("The selected edges are not one path.");
            profile_ = NONE;
        }
    }

    void FollowMeTool::up(Vec2 pixel, Modifiers modifiers)
    {
        // Dragging along the edges ends where the button is let go.
        const bool dragged = isDown_ && length(pixel - pressed_) >= 6;
        isDown_ = false;
        if (!dragged || profile_ == NONE)
            return;
        move(pixel, modifiers);
        if (way_)
            make(*way_);
    }

    void FollowMeTool::make(const Way& way)
    {
        const Id profile = std::exchange(profile_, NONE);
        editor_.document.begin("Follow Me");
        editor_.document.clearSelection();
        const std::string problem = editor_.document.mesh().sweep(profile, way.points, way.closed, way.soft);
        if (problem.empty())
            editor_.document.commit();
        else
        {
            editor_.document.abort();
            editor_.tell(problem);
        }
        way_.reset();
        route_ = {};
        hovered_ = NONE;
    }

    void FollowMeTool::cancel()
    {
        PointTool::cancel();
        profile_ = NONE;
        way_.reset();
        route_ = {};
    }

    std::string FollowMeTool::measure() const
    {
        if (profile_ == NONE || !way_)
            return "";
        double all = 0;
        for (std::size_t i = 0; i + (way_->closed ? 0 : 1) < way_->points.size(); ++i)
            all += distance(way_->points[i], way_->points[(i + 1) % way_->points.size()]);
        return formatLength(all, editor_.units());
    }

    std::string FollowMeTool::status() const
    {
        return profile_ == NONE ? "Click the face to carry along a path. Edges that are selected already are the path."
                                : "Move along the edges to follow and click where to end. Alt = all around the face under the mouse.";
    }

    void FollowMeTool::draw(Overlay& overlay) const
    {
        const Transform world = editor_.document.activeTransform();
        if (const Id face = profile_ != NONE ? profile_ : hovered_; face != NONE)
            overlay.hovered = {{Entity::Kind::Face, face}};
        if (profile_ == NONE || !way_)
            return;
        const auto placed = [&](std::vector<Vec3> points) {
            for (Vec3& p : points)
                p = world.point(p);
            return points;
        };
        // What it is going to be: the profile at every corner, and its corners along the way.
        const Mesh::Sweep plan = editor_.document.activeContent().mesh.planSweep(profile_, way_->points, way_->closed, way_->soft);
        for (std::size_t s = 1; s < plan.sections.size(); ++s)
        {
            const auto before = placed(plan.sections[s - 1]), here = placed(plan.sections[s]);
            for (std::size_t i = 0; i < here.size(); ++i)
            {
                overlay.lines.push_back({before[i], here[i], colors::BLACK, 1});
                overlay.lines.push_back({here[i], here[plan.next[i]], colors::BLACK, 1});
            }
        }
        const auto points = placed(way_->points);
        overlay.add(points, way_->closed, colors::RED, 2.5);
        if (!way_->closed)
            overlay.dots.push_back({points.back(), colors::RED, Overlay::Dot::Shape::Square});
    }

    // ---- Tape Measure ------------------------------------------------------------------------------

    void TapeMeasureTool::moved()
    {
        if (!from_)
            return;
        by_ = snap_.point - *from_;
        if (along_)
        {
            by_ = by_ - *along_ * dot(by_, *along_); // a parallel is beside, not farther along
            if (const double to = rounded(length(by_)); to > TOLERANCE)
                by_ = normalized(by_) * to;
        }
    }

    void TapeMeasureTool::clicked()
    {
        if (!from_)
        {
            from_ = snap_.point;
            by_ = {};
            lastWasMeasure_ = false;
            along_ = guides_ && (snap_.kind == Snap::Kind::Edge || snap_.kind == Snap::Kind::Guide) && snap_.direction != Vec3{} ? std::optional(normalized(snap_.direction)) : std::nullopt;
            return;
        }
        if (length(by_) <= TOLERANCE)
            return;
        lastFrom_ = *from_;
        lastBy_ = by_;
        lastAlong_ = along_;
        // From one point of the model to another it only measures.
        if (guides_ && (along_ || !snap_.isPoint()))
            makeGuide(length(by_));
        else
            lastWasMeasure_ = true;
        made_ = editor_.document.revision();
        from_.reset();
        along_.reset();
        releaseLock();
    }

    void TapeMeasureTool::makeGuide(double length)
    {
        const Transform back = editor_.document.activeTransform().inverse();
        editor_.document.begin("Guide");
        editor_.document.active().guides.add({back.point(lastFrom_ + normalized(lastBy_) * length), lastAlong_ ? normalized(back.vector(*lastAlong_)) : Vec3{}, {}, lastAlong_ ? std::nullopt : std::optional(back.point(lastFrom_))});
        editor_.document.commit();
        lastBy_ = normalized(lastBy_) * length;
        lastWasMeasure_ = false;
        made_ = editor_.document.revision();
    }

    bool TapeMeasureTool::enter(const std::string& text)
    {
        const auto value = parseLength(text, editor_.units());
        if (!value || std::abs(*value) <= TOLERANCE)
            return false;
        if (from_)
        {
            if (length(by_) <= TOLERANCE)
                return false;
            lastFrom_ = *from_;
            lastBy_ = by_;
            lastAlong_ = along_;
            from_.reset();
            along_.reset();
            releaseLock();
            makeGuide(*value);
            return true;
        }
        if (made_ == 0 || made_ != editor_.document.revision())
            return false;
        if (lastWasMeasure_)
        {
            resizeTo(*value);
            return true;
        }
        if (!editor_.document.canUndo())
            return false;
        editor_.document.undo();
        makeGuide(*value);
        return true;
    }

    void TapeMeasureTool::resizeTo(double length)
    {
        const double factor = length / sketch::length(lastBy_);
        if (factor <= 0 || !editor_.confirm)
            return;
        editor_.confirm(editor_.document.path().empty() ? "Resize the whole model, so that what was measured is " + formatLength(length, editor_.units()) + "?"
                                                        : "Resize the open group, so that what was measured is " + formatLength(length, editor_.units()) + "?",
                        [&editor = editor_, factor] {
                            editor.document.begin("Resize");
                            Selection all;
                            const Definition& d = editor.document.activeContent();
                            const auto add = [&](Entity::Kind kind, const auto& slots) {
                                for (const Id id : slots.ids())
                                    all.insert({kind, id});
                            };
                            add(Entity::Kind::Edge, d.mesh.edges);
                            add(Entity::Kind::Face, d.mesh.faces);
                            add(Entity::Kind::Instance, d.instances);
                            add(Entity::Kind::Guide, d.guides);
                            add(Entity::Kind::Note, d.notes);
                            add(Entity::Kind::Dimension, d.dimensions);
                            add(Entity::Kind::Section, d.sections);
                            transformEntities(editor.document, all, Transform::scaling({}, {factor, factor, factor}));
                            for (const Id s : editor.document.active().sections.ids())
                                editor.document.active().sections[s].size *= factor;
                            editor.document.commit();
                            editor.zoomExtents();
                        });
    }

    bool TapeMeasureTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Ctrl && pressed)
        {
            guides_ = !guides_;
            if (!guides_)
                along_.reset();
            if (hasSnap_)
                find();
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    void TapeMeasureTool::cancel()
    {
        PointTool::cancel();
        from_.reset();
        along_.reset();
    }

    std::string TapeMeasureTool::status() const
    {
        if (from_)
            return along_ ? "Click where the parallel guide goes, or type its distance." : "Click where to measure to, or type a distance for a guide point.";
        return guides_ ? "Click a point to measure from, or an edge for a guide beside it. Ctrl = only measure. Typing a length after measuring resizes the model."
                       : "Click a point to measure from. Ctrl = make guides, too.";
    }

    std::string TapeMeasureTool::measure() const
    {
        const Vec3 by = from_ ? by_ : lastBy_;
        return by == Vec3{} ? "" : formatLength(length(by), editor_.units());
    }

    void TapeMeasureTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!from_ || length(by_) <= TOLERANCE)
            return;
        const Vec3 to = *from_ + by_;
        const Color color = colorAlong(editor_.axes(), by_);
        overlay.lines.push_back({*from_, to, color, 1.5, false});
        // An arrow at both ends, as large as it looks best; beside the line as the viewer sees it.
        const Projection projection = editor_.projection();
        const Vec3 way = normalized(by_), aside = normalized(cross(way, editor_.camera().forward()));
        for (const auto& [end, back] : {std::pair{*from_, way}, {to, -way}})
        {
            const double size = std::min(9 * projection.pixelSize(end), length(by_) / 3);
            for (const double side : {-0.5, 0.5})
                overlay.lines.push_back({end, end + (back + aside * side) * size, color, 1.5, false});
        }
        if (along_)
            overlay.lines.push_back({to, to + *along_, colors::PREVIEW, 1, true, true});
        overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, formatLength(length(by_), editor_.units()) + (snap_.tip.empty() ? "" : " - " + snap_.tip)};
    }
}
