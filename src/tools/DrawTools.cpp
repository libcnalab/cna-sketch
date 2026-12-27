// SPDX-License-Identifier: MIT
#include "tools/DrawTools.hpp"

#include <tuple>
#include <utility>

namespace sketch
{
    std::optional<int> parseSegments(const std::string& text)
    {
        if (text.empty() || (text.back() != 's' && text.back() != 'S'))
            return std::nullopt;
        const auto value = parseNumber(std::string_view(text).substr(0, text.size() - 1));
        if (!value || *value != std::floor(*value) || *value < 1 || *value > 999)
            return std::nullopt;
        return static_cast<int>(*value);
    }

    std::optional<Vec3> parsePoint(const std::string& text, const Transform& axes, Vec3 base, const Units& units)
    {
        if (text.size() < 2 || !((text.front() == '[' && text.back() == ']') || (text.front() == '<' && text.back() == '>')))
            return std::nullopt;
        const auto parts = splitList(std::string_view(text).substr(1, text.size() - 2));
        if (parts.size() != 3)
            return std::nullopt;
        double values[3];
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto value = parseLength(parts[i], units);
            if (!value)
                return std::nullopt;
            values[i] = *value;
        }
        const Vec3 p = axes.x * values[0] + axes.y * values[1] + axes.z * values[2];
        return (text.front() == '[' ? axes.t : base) + p;
    }

    // ---- what they have in common ------------------------------------------------------------------

    Mesh::Change DrawTool::drawPath(const std::string& name, const std::vector<Vec3>& points, bool closed, const std::optional<Curve>& curve)
    {
        const Transform back = editor_.document.activeTransform().inverse();
        std::vector<Vec3> inside;
        for (const Vec3 p : points)
            inside.push_back(back.point(p));
        auto drawing = editor_.drawing();
        editor_.document.begin(name);
        Mesh& mesh = editor_.document.mesh();
        if (curve)
        {
            Curve local = *curve;
            local.center = back.point(curve->center);
            local.normal = back.normal(curve->normal);
            local.radius = inside.empty() ? 0 : distance(local.center, inside.front());
            drawing.curve = mesh.curves.add(local);
        }
        auto change = mesh.addPath(inside, closed, drawing);
        editor_.document.commit();
        remember();
        return change;
    }

    void DrawTool::remember() { made_ = editor_.document.revision(); }
    bool DrawTool::canRepeat() const { return made_ != 0 && made_ == editor_.document.revision() && editor_.document.canUndo(); }
    void DrawTool::takeBackLast() { editor_.document.undo(); }

    Plane DrawTool::planeFor(const Snap& snap) const
    {
        if (normal_)
            return Plane::through(snap.point, *normal_);
        if (snap.plane)
            return Plane::through(snap.point, snap.plane->normal);
        // On an edge or a corner: the face under the mouse beside it.
        if (const auto face = editor_.view().faceAt(pixel_); face && face->plane.contains(snap.point))
            return face->plane;
        return planeBehind(editor_.projection(), pixel_, snap.point, editor_.axes());
    }

    void DrawTool::togglePlane(Key key)
    {
        const int axis = key == Key::Right ? 0 : key == Key::Left ? 1 : key == Key::Up ? 2 : -1;
        if (axis < 0 || axis == normalAxis_)
        {
            normal_.reset();
            normalAxis_ = -1;
            normalColor_ = colors::BLACK;
            return;
        }
        const Transform axes = editor_.axes();
        normal_ = axis == 0 ? axes.x : axis == 1 ? axes.y : axes.z;
        normalColor_ = axis == 0 ? colors::RED : axis == 1 ? colors::GREEN : colors::BLUE;
        normalAxis_ = axis;
    }

    // ---- Line --------------------------------------------------------------------------------------

    void LineTool::clicked()
    {
        if (!start_)
        {
            start_ = first_ = snap_.point;
            return;
        }
        if (!same(*start_, snap_.point))
            drawTo(snap_.point);
    }

    void LineTool::drawTo(Vec3 point)
    {
        releaseLock();
        const auto change = drawPath("Line", {*start_, point}, false);
        // A face or the way back to the beginning ends the chain.
        if (!change.faces.empty() || (first_ && same(*first_, point)) || !editor_.habits.goOn)
        {
            start_.reset();
            first_.reset();
        }
        else
            start_ = point;
        if (start_)
            find();
    }

    void LineTool::up(Vec2 pixel, Modifiers modifiers)
    {
        using Lines = Editor::Habits::Lines;
        if (editor_.habits.lines == Lines::Click)
        {
            isDown_ = false; // only clicks count
            return;
        }
        const bool wasDown = isDown_;
        PointTool::up(pixel, modifiers);
        if (editor_.habits.lines == Lines::Drag && wasDown)
            cancel(); // the next one is dragged from where the user wants
    }

    bool LineTool::enter(const std::string& text)
    {
        if (!start_)
            return false;
        if (const auto point = parsePoint(text, editor_.axes(), *start_, editor_.units()))
        {
            if (same(*point, *start_))
                return false;
            drawTo(*point);
            return true;
        }
        const auto length = parseLength(text, editor_.units());
        const Vec3 direction = normalized(snap_.point - *start_);
        if (!length || std::abs(*length) <= TOLERANCE || direction == Vec3{})
            return false;
        drawTo(*start_ + direction * *length);
        return true;
    }

    void LineTool::cancel()
    {
        PointTool::cancel();
        start_.reset();
        first_.reset();
    }

    std::string LineTool::status() const
    {
        return start_ ? "Click the end point or type a length. Arrow keys lock an axis, Shift locks the direction, Esc ends the line." : "Click the start point.";
    }
    std::string LineTool::measure() const { return start_ ? formatLength(distance(*start_, snap_.point), editor_.units()) : ""; }

    void LineTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!start_)
            return;
        const Color color = snap_.from && same(*snap_.from, *start_) ? snap_.color : colors::BLACK;
        overlay.lines.push_back({*start_, snap_.point, color, lock_ ? 3.0 : 2.0, false});
    }

    // ---- Rectangle ---------------------------------------------------------------------------------

    void RectangleTool::prepare(Inference::Request& request) const
    {
        if (corner_ && normal_)
        {
            request.plane = Plane::through(*corner_, *normal_);
            request.planeOnly = true;
        }
        else if (corner_ && facePlane_)
            request.plane = facePlane_;
        request.air = Inference::Request::Air::AxisPlanes; // else the corner would not be where the mouse is
        request.aligns = true;
    }

    void RectangleTool::moved()
    {
        hint_ = "";
        if (!corner_)
            return;
        const Transform axes = editor_.axes();
        const Vec3 d = snap_.point - *corner_;
        if (normal_)
            plane_ = Plane::through(*corner_, *normal_);
        else if (facePlane_ && facePlane_->contains(snap_.point))
            plane_ = *facePlane_;
        else
        {
            // The plane of two axes that the other corner is in, or nearly.
            const Vec3 directions[] = {normalized(axes.z), normalized(axes.y), normalized(axes.x)};
            Vec3 best = directions[0];
            for (const Vec3 n : directions)
                if (std::abs(dot(d, n)) < std::abs(dot(d, best)) - TOLERANCE)
                    best = n;
            plane_ = Plane::through(*corner_, best);
        }
        const PlaneFrame frame(plane_);
        size_ = frame.to2D(snap_.point) - frame.to2D(*corner_);
        size_ = {rounded(size_.x), rounded(size_.y)};
        if (snap_.kind != Snap::Kind::Free && snap_.kind != Snap::Kind::Face && snap_.kind != Snap::Kind::Plane)
            return;
        const double w = std::abs(size_.x), h = std::abs(size_.y), golden = std::numbers::phi;
        const double room = 6 * editor_.projection().pixelSize(snap_.point);
        const auto near = [&](double a, double b) { return std::min(a, b) > 3 * room && std::abs(a - b) < room; };
        if (near(w, h))
        {
            size_.y = std::copysign(w, size_.y);
            hint_ = "Square";
        }
        else if (near(w, h * golden) || near(h, w * golden))
        {
            size_.y = std::copysign(w > h ? w / golden : w * golden, size_.y);
            hint_ = "Golden Section";
        }
    }

    std::vector<Vec3> RectangleTool::corners() const
    {
        const PlaneFrame frame(plane_);
        const Vec3 c = corner_ ? *corner_ : *lastCorner_, u = frame.u * size_.x, v = frame.v * size_.y;
        return {c, c + u, c + u + v, c + v};
    }

    void RectangleTool::clicked()
    {
        if (!corner_)
        {
            const Plane plane = planeFor(snap_);
            corner_ = snap_.point;
            facePlane_ = snap_.kind == Snap::Kind::Free ? std::nullopt : std::optional(plane);
            size_ = {};
            return;
        }
        if (std::abs(size_.x) > TOLERANCE && std::abs(size_.y) > TOLERANCE)
            make();
    }

    void RectangleTool::make()
    {
        const auto points = corners();
        drawPath("Rectangle", points, true);
        lastCorner_ = points.front();
        corner_.reset();
        facePlane_.reset();
        releaseLock();
    }

    bool RectangleTool::enter(const std::string& text)
    {
        const bool again = !corner_ && lastCorner_ && canRepeat();
        if (!corner_ && !again)
            return false;
        const auto parts = splitList(text);
        if (parts.size() > 2 || parts.empty() || (parts.size() == 1 && parts[0].empty()))
            return false;
        Vec2 size = size_;
        double* values[] = {&size.x, &size.y};
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            if (parts[i].empty())
                continue; // stays as it is
            const auto value = parseLength(parts[i], editor_.units());
            if (!value || std::abs(*value) <= TOLERANCE)
                return false;
            *values[i] = *value * (*values[i] < 0 ? -1 : 1);
        }
        if (std::abs(size.x) <= TOLERANCE || std::abs(size.y) <= TOLERANCE)
            return false;
        if (again)
        {
            takeBackLast();
            corner_ = lastCorner_;
        }
        size_ = size;
        make();
        return true;
    }

    bool RectangleTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (pressed && (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down))
        {
            togglePlane(key);
            if (hasSnap_)
                find();
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    void RectangleTool::cancel()
    {
        PointTool::cancel();
        corner_.reset();
        facePlane_.reset();
        lastCorner_.reset();
        normal_.reset();
    }

    std::string RectangleTool::status() const
    {
        return corner_ ? "Click the opposite corner or type width, height." : "Click the first corner. Arrow keys choose the plane.";
    }
    std::string RectangleTool::measure() const
    {
        return corner_ || lastCorner_ ? formatLength(std::abs(size_.x), editor_.units()) + ", " + formatLength(std::abs(size_.y), editor_.units()) : "";
    }

    void RectangleTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!corner_)
            return;
        overlay.add(corners(), true, normal_ ? normalColor_ : colors::BLACK, 2);
        if (*hint_ != '\0')
        {
            const auto c = corners();
            overlay.lines.push_back({c[0], c[2], colors::BLACK, 1, true});
            overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, hint_};
        }
    }

    // ---- Circle and Polygon ------------------------------------------------------------------------

    void CircleTool::prepare(Inference::Request& request) const
    {
        if (!center_)
            return;
        request.plane = plane_;
        request.planeOnly = true;
        request.aligns = true;
    }

    void CircleTool::moved()
    {
        if (!center_)
        {
            plane_ = planeFor(snap_);
            return;
        }
        Vec3 d = plane_.project(snap_.point) - plane_.project(*center_);
        if (const double r = rounded(length(d)); r > TOLERANCE)
            d = normalized(d) * r;
        if (length(d) > TOLERANCE)
        {
            to_ = d;
            radius_ = length(d);
        }
    }

    std::vector<Vec3> CircleTool::points(Vec3 center, Vec3 to) const
    {
        const Vec3 v = cross(plane_.normal, to);
        std::vector<Vec3> all;
        const int n = std::max(3, sides());
        for (int i = 0; i < n; ++i)
        {
            const double a = 2 * std::numbers::pi * i / n;
            all.push_back(center + to * std::cos(a) + v * std::sin(a));
        }
        return all;
    }

    void CircleTool::clicked()
    {
        if (!center_)
        {
            center_ = snap_.point;
            radius_ = 0;
            to_ = {};
        }
        else if (radius_ > TOLERANCE && length(to_) > TOLERANCE)
            make();
    }

    void CircleTool::make()
    {
        Curve curve;
        curve.kind = polygon_ ? Curve::Kind::Polygon : Curve::Kind::Circle;
        curve.center = *center_;
        curve.normal = plane_.normal;
        curve.radius = radius_;
        curve.segments = std::max(3, sides());
        drawPath(polygon_ ? "Polygon" : "Circle", points(*center_, to_), true, curve);
        lastCenter_ = *center_;
        center_.reset();
    }

    bool CircleTool::enter(const std::string& text)
    {
        const bool again = !center_ && radius_ > 0 && canRepeat();
        auto count = parseSegments(text);
        if (!count && !center_ && !again)
            if (const auto number = parseNumber(text); number && *number == std::floor(*number) && *number < 1000)
                count = static_cast<int>(*number); // before the centre a plain number means the sides
        if (count)
        {
            if (*count < 3)
                return false;
            sides() = *count;
            if (again)
            {
                takeBackLast();
                center_ = lastCenter_;
                make();
            }
            return true;
        }
        const auto radius = parseLength(text, editor_.units());
        if ((!center_ && !again) || !radius || *radius <= TOLERANCE)
            return false;
        if (again)
        {
            takeBackLast();
            center_ = lastCenter_;
        }
        const Vec3 direction = to_ == Vec3{} ? PlaneFrame(plane_).u : normalized(to_);
        to_ = direction * *radius;
        radius_ = *radius;
        make();
        return true;
    }

    bool CircleTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (pressed && (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down))
        {
            togglePlane(key);
            if (center_)
            {
                Snap at;
                at.point = *center_;
                plane_ = planeFor(at);
            }
            if (hasSnap_)
                find();
            return true;
        }
        if (key == Key::Shift && !center_)
        {
            // Keeps the orientation while the centre is looked for elsewhere.
            if (pressed && !normal_)
            {
                normal_ = plane_.normal;
                shiftLocked_ = true;
            }
            else if (!pressed && std::exchange(shiftLocked_, false))
                normal_.reset();
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    void CircleTool::cancel()
    {
        PointTool::cancel();
        center_.reset();
        normal_.reset();
        radius_ = 0;
    }

    std::string CircleTool::status() const
    {
        return center_ ? "Click a point on the edge or type a radius. \"24s\" sets the number of sides." : "Click the center or type the number of sides. Arrow keys choose the plane.";
    }
    std::string CircleTool::measure() const { return center_ || radius_ > 0 ? formatLength(radius_, editor_.units()) : std::to_string(sides()); }

    void CircleTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!hasSnap_)
            return;
        // The color of the axis that stands on it.
        const Transform axes = editor_.axes();
        const auto along = [&](Vec3 axis) { return parallel(plane_.normal, axis, 1e-3); };
        const Color color = along(axes.x) ? colors::RED : along(axes.y) ? colors::GREEN : along(axes.z) ? colors::BLUE : colors::BLACK;
        if (center_)
        {
            overlay.add(points(*center_, to_), true, color, 2);
            overlay.lines.push_back({*center_, *center_ + to_, color, 1, true});
        }
        else
            // How it would lie, the same size on the screen everywhere.
            overlay.add(points(snap_.point, PlaneFrame(plane_).u * (28 * editor_.projection().pixelSize(snap_.point))), true, color, 1);
    }

    // ---- Arc ---------------------------------------------------------------------------------------

    std::vector<Vec3> ArcTool::points(Vec3 a, Vec3 b, Vec3 bulge, Curve* curve) const
    {
        const double h = length(bulge), half = distance(a, b) / 2;
        if (h <= TOLERANCE || half <= TOLERANCE)
            return {a, b};
        const Vec3 up = bulge / h, along = (b - a) / (2 * half), middle = lerp(a, b, 0.5);
        const double r = (half * half + h * h) / (2 * h);
        const Vec3 center = middle + up * (h - r);
        // Seen from the centre, the arc goes from one end over the top of the bulge to the other.
        const double angle = std::atan2(half, r - h);
        const int n = std::max(1, editor_.arcSegments);
        std::vector<Vec3> all{a};
        for (int i = 1; i < n; ++i)
        {
            const double t = angle * (2.0 * i / n - 1);
            all.push_back(center + along * (r * std::sin(t)) + up * (r * std::cos(t)));
        }
        all.push_back(b);
        if (curve != nullptr)
            *curve = {Curve::Kind::Arc, center, normalized(cross(up, along)), r, n};
        return all;
    }

    void ArcTool::prepare(Inference::Request& request) const
    {
        if (b_)
            request.air = Inference::Request::Air::Never; // or it would stand up all of a sudden
    }

    void ArcTool::leanOnAxis(Vec3 middle, Vec3 along)
    {
        if (lock_ || (snap_.kind != Snap::Kind::Free && snap_.kind != Snap::Kind::Plane && snap_.kind != Snap::Kind::Face))
            return;
        const Projection projection = editor_.projection();
        const auto from = projection.toPixel(middle);
        if (!from || length(pixel_ - *from) < 6)
            return;
        const Vec2 mouse = pixel_ - *from;
        // The angle on the screen between the mouse and a direction, whichever way along it.
        const auto away = [&](Vec3 direction) {
            const auto to = projection.toPixel(middle + direction * (40 * projection.pixelSize(middle)));
            const Vec2 way = to ? *to - *from : Vec2{};
            return length(way) < 6 ? 90.0 : std::acos(std::min(1.0, std::abs(dot(way, mouse)) / (length(way) * length(mouse)))) * 180 / std::numbers::pi;
        };
        const Vec3 d = snap_.point - middle, flat = normalized(d - along * dot(d, along));
        double best = std::min(35.0, flat == Vec3{} ? 90.0 : away(flat) - 8); // lying in the plane has the precedence
        const Transform axes = editor_.axes();
        const Ray ray = projection.ray(pixel_);
        const Vec3 look = normalized(ray.direction);
        for (const auto& [axis, color, name] : {std::tuple{axes.x, colors::RED, "On Red Axis"}, std::tuple{axes.y, colors::GREEN, "On Green Axis"}, std::tuple{axes.z, colors::BLUE, "On Blue Axis"}})
        {
            const double angle = std::abs(dot(axis, along)) < 1e-6 ? away(axis) : 90, beside = 1 - dot(axis, look) * dot(axis, look);
            if (angle >= best || beside < 1e-6)
                continue;
            best = angle;
            const Vec3 w = middle - ray.origin;
            snap_.kind = Snap::Kind::Direction;
            snap_.point = middle + axis * ((dot(axis, look) * dot(look, w) - dot(axis, w)) / beside);
            snap_.from = middle;
            snap_.direction = axis;
            snap_.color = color;
            snap_.tip = name;
            snap_.plane.reset();
            snap_.face = NONE;
        }
    }

    void ArcTool::moved()
    {
        hint_ = "";
        if (!a_ || !b_)
            return;
        const Vec3 middle = lerp(*a_, *b_, 0.5), along = normalized(*b_ - *a_);
        leanOnAxis(middle, along);
        const Vec3 d = snap_.point - middle;
        bulge_ = d - along * dot(d, along);
        if (const double round = rounded(length(bulge_)); round > TOLERANCE)
            bulge_ = normalized(bulge_) * round;
        const double h = length(bulge_), half = distance(*a_, *b_) / 2;
        const double room = 6 * editor_.projection().pixelSize(snap_.point);
        if (h <= TOLERANCE)
            return;
        if (std::abs(h - half) < room)
        {
            bulge_ = bulge_ * (half / h);
            hint_ = "Half Circle";
            return;
        }
        // Goes on smoothly from an edge at one of the ends: the angle between chord and tangent is half the arc.
        const Mesh& mesh = editor_.document.activeContent().mesh;
        for (const Vec3 end : {*a_, *b_})
        {
            const Id v = mesh.findVertex(local(end));
            if (v == NONE)
                continue;
            for (const Id e : mesh.vertices[v].edges)
            {
                const Vec3 away = normalized(end - editor_.toWorld(mesh.position(mesh.edges[e].other(v)))); // out of the edge
                const Vec3 inwards = same(end, *a_) ? along : -along, up = bulge_ / h;
                if (std::abs(dot(away, cross(up, along))) > 1e-6 || dot(away, up) <= 1e-6)
                    continue;
                const double angle = std::atan2(dot(away, up), dot(away, inwards)), tangent = half * std::tan(angle / 2);
                if (std::abs(tangent - h) < room)
                {
                    bulge_ = up * tangent;
                    hint_ = "Tangent to Edge";
                    return;
                }
            }
        }
    }

    void ArcTool::clicked()
    {
        if (!a_)
            a_ = snap_.point;
        else if (!b_)
        {
            if (same(*a_, snap_.point))
                return;
            b_ = snap_.point;
            bulge_ = {};
            releaseLock();
        }
        else if (length(bulge_) > TOLERANCE)
            make();
    }

    void ArcTool::make()
    {
        Curve curve;
        const auto path = points(*a_, *b_, bulge_, &curve);
        drawPath("Arc", path, false, curve);
        lastA_ = *a_;
        lastB_ = *b_;
        a_.reset();
        b_.reset();
        releaseLock();
    }

    bool ArcTool::enter(const std::string& text)
    {
        const bool again = !a_ && canRepeat();
        const auto count = parseSegments(text);
        if (count)
        {
            editor_.arcSegments = std::max(1, *count);
            if (again)
            {
                takeBackLast();
                a_ = lastA_;
                b_ = lastB_;
                make();
            }
            return true;
        }
        if (!a_ && !again)
            return false;
        std::string number = text;
        const bool radius = !number.empty() && (number.back() == 'r' || number.back() == 'R');
        if (radius)
            number.pop_back();
        const auto value = parseLength(number, editor_.units());
        if (!value || std::abs(*value) <= TOLERANCE)
            return false;
        if (a_ && !b_)
        {
            const Vec3 direction = normalized(snap_.point - *a_);
            if (radius || direction == Vec3{})
                return false;
            b_ = *a_ + direction * *value;
            bulge_ = {};
            releaseLock();
            find();
            return true;
        }
        const Vec3 a = again ? lastA_ : *a_, b = again ? lastB_ : *b_;
        const double half = distance(a, b) / 2;
        double height = *value;
        if (radius)
        {
            if (*value < half)
                return false;
            height = *value - std::sqrt(*value * *value - half * half);
        }
        Vec3 up = normalized(bulge_);
        if (up == Vec3{})
            up = normalized(cross(planeBehind(editor_.projection(), pixel_, a, editor_.axes()).normal, b - a));
        if (up == Vec3{})
            return false;
        if (again)
        {
            takeBackLast();
            a_ = a;
            b_ = b;
        }
        bulge_ = up * height;
        make();
        return true;
    }

    void ArcTool::cancel()
    {
        PointTool::cancel();
        a_.reset();
        b_.reset();
    }

    std::string ArcTool::status() const
    {
        return !a_ ? "Click the start point." : !b_ ? "Click the end point or type a length." : "Click to set the bulge or type it. \"500r\" is a radius, \"12s\" the number of segments.";
    }
    std::string ArcTool::measureLabel() const { return b_ || (!a_ && canRepeat()) ? "Bulge" : "Length"; }
    std::string ArcTool::measure() const
    {
        if (!a_)
            return canRepeat() ? formatLength(length(bulge_), editor_.units()) : ""; // of the one that was drawn last
        return formatLength(b_ ? length(bulge_) : distance(*a_, snap_.point), editor_.units());
    }

    void ArcTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!a_)
            return;
        if (!b_)
        {
            overlay.lines.push_back({*a_, snap_.point, snap_.from && same(*snap_.from, *a_) ? snap_.color : colors::BLACK, 2, false});
            return;
        }
        const Vec3 middle = lerp(*a_, *b_, 0.5);
        overlay.lines.push_back({middle, middle + bulge_, snap_.from && same(*snap_.from, middle) ? snap_.color : colors::BLACK, 1.5, false});
        overlay.add(points(*a_, *b_, bulge_), false, *hint_ != '\0' ? colors::CYAN : colors::BLACK, 2);
        if (*hint_ != '\0')
            overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, hint_};
    }

    // ---- Freehand ----------------------------------------------------------------------------------

    void FreehandTool::prepare(Inference::Request& request) const
    {
        request.edges = path_.empty();
        if (path_.empty())
            return;
        request.plane = plane_;
        request.planeOnly = true;
    }

    void FreehandTool::down(Vec2 pixel, Modifiers modifiers)
    {
        PointTool::down(pixel, modifiers);
        plane_ = planeFor(snap_);
        path_ = {snap_.point};
    }

    void FreehandTool::moved()
    {
        if (!path_.empty() && distance(path_.back(), snap_.point) > 3 * editor_.projection().pixelSize(snap_.point))
            path_.push_back(snap_.point);
    }

    void FreehandTool::up(Vec2, Modifiers)
    {
        if (path_.empty())
            return;
        isDown_ = false;
        const double pixel = editor_.projection().pixelSize(path_.front());
        const bool closed = path_.size() > 6 && distance(path_.front(), path_.back()) < 10 * pixel;
        if (closed)
            path_.pop_back();
        // Only the points that make a difference on the screen.
        std::vector<bool> keep(path_.size(), false);
        keep.front() = keep.back() = true;
        const auto thin = [&](const auto& self, std::size_t from, std::size_t to) -> void {
            double worst = 1.2 * pixel;
            std::size_t at = 0;
            for (std::size_t i = from + 1; i < to; ++i)
                if (const double d = distance(path_[i], lerp(path_[from], path_[to], nearestOnSegment(path_[from], path_[to], path_[i]))); d > worst)
                {
                    worst = d;
                    at = i;
                }
            if (at == 0)
                return;
            keep[at] = true;
            self(self, from, at);
            self(self, at, to);
        };
        thin(thin, 0, path_.size() - 1);
        std::vector<Vec3> points;
        for (std::size_t i = 0; i < path_.size(); ++i)
            if (keep[i])
                points.push_back(path_[i]);
        path_.clear();
        if (points.size() > (closed ? 2U : 1U))
        {
            Curve curve;
            curve.segments = static_cast<int>(points.size());
            drawPath("Freehand", points, closed, curve);
        }
    }

    void FreehandTool::cancel()
    {
        PointTool::cancel();
        path_.clear();
    }

    void FreehandTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        overlay.add(path_, false, colors::BLACK, 2);
    }
}
