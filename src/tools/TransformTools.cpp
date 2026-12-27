// SPDX-License-Identifier: MIT
#include "tools/TransformTools.hpp"

#include <algorithm>
#include <array>
#include <numbers>
#include <tuple>
#include <utility>

#include "core/Edit.hpp"
#include "core/Openings.hpp"
#include "tools/SelectTools.hpp"

namespace sketch
{
    namespace
    {
        constexpr double DEGREE = std::numbers::pi / 180;
        constexpr double DISC = 150; ///< pixels from the centre of the protractor to its border

        /// "12", "-12.5" as degrees, "3:12" as a slope.
        std::optional<double> parseAngle(const std::string& text)
        {
            if (const auto colon = text.find(':'); colon != std::string::npos)
            {
                const auto rise = parseNumber(std::string_view(text).substr(0, colon)), run = parseNumber(std::string_view(text).substr(colon + 1));
                return rise && run && (*rise != 0 || *run != 0) ? std::optional(std::atan2(*rise, *run)) : std::nullopt;
            }
            const auto degrees = parseNumber(text);
            return degrees ? std::optional(*degrees * DEGREE) : std::nullopt;
        }

        /// The angle from the arm to where the mouse is, around the normal. On the disc the marks catch, outside every
        /// angle is possible.
        double angleTo(const Editor& editor, const Plane& plane, Vec3 center, Vec3 arm, const Snap& snap, Vec2 pixel)
        {
            const Vec3 to = plane.project(snap.point) - center;
            if (length(to) <= TOLERANCE)
                return 0;
            const double angle = std::atan2(dot(cross(arm, to), plane.normal), dot(arm, to));
            const auto middle = editor.projection().toPixel(center);
            const double step = editor.units().angleStep * DEGREE;
            return step > 0 && middle && length(pixel - *middle) < DISC * 1.35 && !snap.isPoint() ? std::round(angle / step) * step : angle;
        }

        /// A protractor in the color of the axis around which it turns.
        void addDisc(Overlay& overlay, const Editor& editor, const PlaneFrame& frame)
        {
            const Vec3 center = frame.to3D({0, 0}), normal = cross(frame.u, frame.v);
            const double radius = DISC * editor.projection().pixelSize(center);
            const Color color = colorAlong(editor.axes(), normal);
            const auto on = [&](double r, double angle) { return frame.to3D({r * std::cos(angle), r * std::sin(angle)}); };
            for (const double part : {1.0, 0.68})
            {
                std::vector<Vec3> ring;
                for (int i = 0; i < 48; ++i)
                    ring.push_back(on(radius * part, i * std::numbers::pi / 24));
                overlay.add(ring, true, color, 1.5);
            }
            for (int i = 0; i < 24; ++i)
                overlay.lines.push_back({on(radius * (i % 6 == 0 ? 0.68 : 0.86), i * 15 * DEGREE), on(radius, i * 15 * DEGREE), color, 1, false});
            std::vector<Vec3> fill;
            for (int i = 0; i < 24; ++i)
                fill.insert(fill.end(), {center, on(radius, i * 15 * DEGREE), on(radius, (i + 1) * 15 * DEGREE)});
            overlay.fills.emplace_back(std::move(fill), Color{color.r, color.g, color.b, 28});
        }
    }

    // ---- what they have in common ------------------------------------------------------------------

    bool TransformTool::hasSomething() { return !editor_.document.selection().empty() || editor_.view().pick(pixel_).has_value(); }

    bool TransformTool::take(const std::string& name)
    {
        Selection chosen = editor_.document.selection();
        wasSelected_ = !chosen.empty();
        corner_ = name == "Move" ? cornerUnderMouse() : std::nullopt;
        if (!wasSelected_ && !corner_)
        {
            chosen = underMouse(name == "Rotate");
            if (chosen.empty())
            {
                editor_.tell("Select what to " + std::string(name == "Move" ? "move" : name == "Rotate" ? "rotate" : "scale") + " first, or click it.");
                return false;
            }
        }
        const auto& instances = editor_.document.activeContent().instances;
        const auto locked = [&](const Entity& e) { return e.kind == Entity::Kind::Instance && instances[e.id].locked; };
        if (std::ranges::any_of(chosen, locked))
        {
            std::erase_if(chosen, locked);
            editor_.tell("What is locked stays where it is.");
            if (chosen.empty())
                return false;
        }
        taken_ = std::move(chosen);
        name_ = name;
        row_ = 1;
        between_ = false;
        editor_.document.begin(copies_ ? "Copy" : name);
        editor_.document.select(taken_);
        isRunning_ = true;
        return true;
    }

    Selection TransformTool::underMouse(bool corners)
    {
        const auto hit = editor_.view().pick(pixel_);
        const Mesh& mesh = editor_.document.activeContent().mesh;
        if (corners && hasSnap_ && snap_.kind == Snap::Kind::Endpoint && (!hit || hit->kind == Entity::Kind::Edge || hit->kind == Entity::Kind::Face))
            if (const Id vertex = mesh.findVertex(local(snap_.point)); vertex != NONE && std::ranges::all_of(mesh.vertices[vertex].edges, [&](Id e) { return mesh.edges[e].curve == NONE && !mesh.edges[e].soft; }))
            {
                Selection edges;
                for (const Id e : mesh.vertices[vertex].edges)
                    edges.insert({Entity::Kind::Edge, e});
                return edges;
            }
        return hit ? wholeOf(mesh, *hit) : Selection{};
    }

    std::optional<Id> TransformTool::cornerUnderMouse()
    {
        if (copies_ || !editor_.document.selection().empty() || !hasSnap_ || snap_.kind != Snap::Kind::Endpoint)
            return std::nullopt;
        if (const auto hit = editor_.view().pick(pixel_); hit && hit->kind != Entity::Kind::Edge && hit->kind != Entity::Kind::Face)
            return std::nullopt;
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const Id vertex = mesh.findVertex(local(snap_.point));
        return vertex != NONE && canPull(mesh, vertex) ? std::optional(vertex) : std::nullopt;
    }

    std::optional<Vec3> TransformTool::stickingTo(const Selection& what)
    {
        std::optional<Vec3> normal;
        const Definition& d = editor_.document.activeContent();
        for (const Entity& e : what)
        {
            const Id host = e.kind == Entity::Kind::Instance && d.instances.has(e.id) ? hostOf(editor_.document.model(), d, d.instances[e.id]) : NONE;
            if (host == NONE)
                return std::nullopt;
            const Vec3 n = editor_.document.activeTransform().normal(d.mesh.faces[host].plane.normal);
            if (normal && !parallel(*normal, n))
                return std::nullopt;
            normal = n;
        }
        return normal;
    }

    void TransformTool::beforeSnap()
    {
        if (isRunning_)
        {
            // What is looked for is where things were, not where they are shown.
            editor_.document.restart();
            editor_.document.select(taken_);
        }
    }

    void TransformTool::apply()
    {
        const Transform place = editor_.document.activeTransform(), back = place.inverse();
        const auto by = [&](double times) { return back * transformation(times) * place; };
        result_ = taken_;
        if (corner_)
        {
            if (const Mesh& mesh = editor_.document.activeContent().mesh; mesh.vertices.has(*corner_))
                if (const Transform t = by(1); !t.isIdentity())
                    result_ = pull(editor_.document, *corner_, t.point(mesh.position(*corner_)));
            return;
        }
        if (!copies_)
        {
            if (const Transform t = by(1); !t.isIdentity())
                transformEntities(editor_.document, taken_, t);
            return;
        }
        // The copies are made of what is there at first; the farthest is the one that stays selected.
        for (int i = 1; i <= row_; ++i)
            result_ = copyEntities(editor_.document, taken_, by(between_ ? static_cast<double>(i) / row_ : i));
        editor_.document.select(result_);
    }

    void TransformTool::finish()
    {
        const Transform t = transformation(1);
        isRunning_ = false;
        releaseLock();
        if (t.isIdentity())
        {
            editor_.document.abort();
            if (!wasSelected_)
                editor_.document.clearSelection();
            return;
        }
        if (!copies_)
            result_ = settle(editor_.document, corner_ ? result_ : taken_);
        editor_.document.select(wasSelected_ ? result_ : Selection{});
        editor_.document.commit();
        made_ = editor_.document.revision();
    }

    bool TransformTool::again()
    {
        if (made_ == 0 || made_ != editor_.document.revision() || !editor_.document.canUndo())
            return false;
        editor_.document.undo();
        editor_.document.begin(copies_ ? "Copy" : name_);
        editor_.document.select(taken_);
        isRunning_ = true;
        return true;
    }

    bool TransformTool::enterRow(const std::string& text)
    {
        if (!copies_ || text.size() < 2)
            return false;
        const auto isTimes = [](char c) { return c == 'x' || c == 'X' || c == '*'; };
        std::optional<double> count;
        bool between = false;
        if (isTimes(text.front()) || text.front() == '/')
        {
            count = parseNumber(std::string_view(text).substr(1));
            between = text.front() == '/';
        }
        else if (isTimes(text.back()) || text.back() == '/')
        {
            count = parseNumber(std::string_view(text).substr(0, text.size() - 1));
            between = text.back() == '/';
        }
        if (!count || *count < 1 || *count > 2000 || *count != std::floor(*count))
            return false;
        if (isRunning_)
            editor_.document.restart();
        else if (!again())
            return false;
        row_ = static_cast<int>(*count);
        between_ = between;
        apply();
        finish();
        return true;
    }

    void TransformTool::toggleCopy()
    {
        if (isRunning_ && corner_)
            return;
        copies_ = !copies_;
        if (isRunning_ && hasSnap_)
            find();
    }

    void TransformTool::cancel()
    {
        PointTool::cancel();
        if (std::exchange(isRunning_, false))
        {
            editor_.document.abort();
            if (!wasSelected_)
                editor_.document.clearSelection();
        }
    }

    // ---- Move --------------------------------------------------------------------------------------

    std::vector<std::pair<Vec3, MoveTool::Turn>> MoveTool::grips(std::optional<Entity> hit)
    {
        const Model& model = editor_.document.model();
        const Definition& d = editor_.document.activeContent();
        const Selection& selection = editor_.document.selection();
        if (selection.empty())
        {
            // The crosses may lie where the box is empty: then what was under the mouse before counts.
            if (hit)
                over_ = hit->kind == Entity::Kind::Instance ? hit->id : NONE;
        }
        else
            over_ = selection.size() == 1 && selection.begin()->kind == Entity::Kind::Instance ? selection.begin()->id : NONE;
        if (over_ == NONE || !d.instances.has(over_) || d.instances[over_].locked || model.definition(d.instances[over_].definition).facesCamera)
            return {};
        const Box box = model.bounds(d.instances[over_].definition, true);
        if (box.isEmpty())
            return {};
        const Transform world = editor_.document.activeTransform() * d.instances[over_].at, back = world.inverse();
        const Ray ray = editor_.projection().ray(pixel_);
        const Vec3 origin = back.point(ray.origin), way = back.vector(ray.direction), size = box.size(), middle = box.center();
        const auto part = [](const Vec3& v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; };
        const std::array<Vec3, 3> axes{X_AXIS, Y_AXIS, Z_AXIS};
        const auto sticks = stickingTo({{Entity::Kind::Instance, over_}});
        for (int axis = 0; axis < 3; ++axis)
        {
            const int u = (axis + 1) % 3, v = (axis + 2) % 3;
            if (std::abs(part(way, axis)) < 1e-12 || part(size, u) < 1e-3 || part(size, v) < 1e-3)
                continue;
            const double side = part(way, axis) < 0 ? 0.5 : -0.5; // the one that looks to the viewer
            const Vec3 center = middle + axes[static_cast<std::size_t>(axis)] * (part(size, axis) * side);
            const double t = (part(center, axis) - part(origin, axis)) / part(way, axis);
            const Vec3 at = origin + way * t;
            if (t <= 0 || std::abs(part(at, u) - part(middle, u)) > part(size, u) / 2 || std::abs(part(at, v) - part(middle, v)) > part(size, v) / 2)
                continue;
            const Vec3 normal = normalized(world.normal(axes[static_cast<std::size_t>(axis)] * (side * 2)));
            if (sticks && !parallel(*sticks, normal))
                return {};
            std::vector<std::pair<Vec3, Turn>> all;
            for (const int along : {u, v})
                for (const double way2 : {-0.4, 0.4})
                {
                    const Vec3 place = world.point(center + axes[static_cast<std::size_t>(along)] * (part(size, along) * way2)), c = world.point(center);
                    const Vec3 arm = place - c;
                    all.push_back({place, {c, normal, normalized(arm - normal * dot(arm, normal))}});
                }
            return all;
        }
        return {};
    }

    void MoveTool::cancel()
    {
        TransformTool::cancel();
        hovered_.reset();
        turning_.reset();
        sheet_.reset();
        pinned_.reset();
        grips_.clear();
        under_.clear();
        over_ = NONE;
    }

    void MoveTool::draw(Overlay& overlay) const
    {
        const auto& turn = turning_ ? turning_ : hovered_;
        if (!turn)
            PointTool::draw(overlay);
        if (!isRunning_)
            overlay.hovered = under_;
        const Projection projection = editor_.projection();
        if (!isRunning_)
            for (const auto& [at, one] : grips_)
            {
                const double half = 6 * projection.pixelSize(at);
                const Vec3 u = one.arm * half, v = cross(one.normal, one.arm) * half;
                overlay.lines.push_back({at - u, at + u, colors::RED, 2, false});
                overlay.lines.push_back({at - v, at + v, colors::RED, 2, false});
            }
        if (!turn)
            return;
        const PlaneFrame frame(turn->center, turn->normal, turn->arm);
        addDisc(overlay, editor_, frame);
        if (!turning_)
            return;
        const double reach = std::max(DISC * projection.pixelSize(turn->center), distance(turn->center, snap_.point));
        overlay.lines.push_back({turn->center, frame.to3D({reach, 0}), colors::BLACK, 1, true});
        overlay.lines.push_back({turn->center, frame.to3D({reach * std::cos(angle_), reach * std::sin(angle_)}), colors::BLACK, 1.5, false});
    }

    void MoveTool::prepare(Inference::Request& request) const
    {
        if (turning_)
        {
            request.plane = Plane::through(turning_->center, turning_->normal);
            request.planeOnly = true;
            return;
        }
        if (isRunning_ && sheet_)
        {
            request.plane = sheet_;
            request.planeOnly = true;
            request.edges = false;
            return;
        }
        if (!isRunning_)
            return;
        if (on_)
        {
            request.plane = Plane::through(from_, *on_);
            request.planeOnly = true;
        }
        else if (keepsFlat() && flat_.size() == 2)
        {
            if (request.lock)
                return;
            const Vec3 way = cross(flat_[0], flat_[1]);
            const Color color = colorAlong(request.axes, way);
            // Seen from its end a line says nothing about how far.
            if (!parallel(way, editor_.projection().ray(pixel_).direction, 0.05))
                request.lock = Lock{Lock::Kind::Line, from_, way, color, color == colors::RED ? "On Red Axis" : color == colors::GREEN ? "On Green Axis" : color == colors::BLUE ? "On Blue Axis" : ""};
        }
        // What is found is brought into the plane afterwards. Looking for it there would meet it far away where it is seen flat, so beside
        // everything the mouse goes in the plane of the screen.
        else if (keepsFlat())
            request.plane = Plane::through(from_, -editor_.camera().forward());
    }

    Vec3 MoveTool::keptFlat(Vec3 by) const
    {
        for (const Vec3 n : flat_)
            by = by - n * dot(by, n);
        return by;
    }

    void MoveTool::moved()
    {
        if (!isRunning_)
        {
            const bool free = editor_.document.selection().empty();
            const auto hit = free ? editor_.view().pick(pixel_) : std::nullopt;
            grips_ = grips(hit);
            hovered_.reset();
            under_ = cornerUnderMouse() ? Selection{} : hit ? wholeOf(editor_.document.activeContent().mesh, *hit) : free && !grips_.empty() ? Selection{{Entity::Kind::Instance, over_}} : Selection{};
            for (const auto& [at, turn] : grips_)
                if (const auto pixel = editor_.projection().toPixel(at); pixel && length(*pixel - pixel_) <= 8)
                    hovered_ = turn;
            return;
        }
        if (turning_)
        {
            angle_ = angleTo(editor_, Plane::through(turning_->center, turning_->normal), turning_->center, turning_->arm, snap_, pixel_);
            apply();
            return;
        }
        if (pinned_)
        {
            const Vec2 by = pixel_ - pressed_;
            Note& note = editor_.document.active().notes[*pinned_];
            if (note.onScreen)
                note.place = note.place + Vec2{by.x / editor_.size().x, by.y / editor_.size().y};
            else
                note.beside = note.beside + by;
            return;
        }
        by_ = along(snap_.point - from_);
        if (keepsFlat())
        {
            by_ = keptFlat(by_);
            if (const Vec3 at = from_ + by_; !same(at, snap_.point))
            {
                // It is not at what was found, only beside or below it.
                const bool refers = snap_.isPoint() || snap_.kind == Snap::Kind::Edge;
                const std::string tip = refers && !snap_.tip.empty() ? "From " + snap_.tip : "";
                snap_ = {};
                snap_.kind = Snap::Kind::Plane;
                snap_.point = at;
                snap_.tip = tip;
                snap_.refers = refers;
            }
        }
        apply();
    }

    std::optional<Plane> MoveTool::planeOf(const Entity& mark) const
    {
        const Definition& d = editor_.document.activeContent();
        const Transform world = editor_.document.activeTransform();
        const Vec3 forward = editor_.camera().forward();
        if (mark.kind == Entity::Kind::Note)
            return Plane::through(world.point(d.notes[mark.id].anchor + d.notes[mark.id].offset), forward);
        if (mark.kind != Entity::Kind::Dimension)
            return std::nullopt;
        const Dimension& one = d.dimensions[mark.id];
        Vec3 normal = cross(one.b - one.a, one.offset);
        if (one.kind != Dimension::Kind::Linear)
        {
            normal = {};
            for (const Id c : d.mesh.curves.ids())
                if (same(d.mesh.curves[c].center, one.center()))
                    normal = d.mesh.curves[c].normal;
        }
        normal = length(normal) > 1e-9 ? world.normal(normalized(normal)) : forward;
        // Seen from its edge no plane says where the mouse is.
        const Vec3 at = world.point(one.b + one.offset);
        return std::abs(dot(normalized(normal), editor_.projection().ray(pixel_).direction)) > 0.02 ? std::optional(Plane::through(at, normal)) : std::nullopt;
    }

    void MoveTool::clicked()
    {
        if (isRunning_ && pinned_)
        {
            isRunning_ = false;
            pinned_.reset();
            releaseLock();
            length(pixel_ - pressed_) > 0 ? editor_.document.commit() : editor_.document.abort();
            if (!wasSelected_)
                editor_.document.clearSelection();
            return;
        }
        if (isRunning_)
        {
            finish();
            lastTurn_ = std::exchange(turning_, {});
            return;
        }
        if (hovered_)
        {
            const bool was = !editor_.document.selection().empty();
            if (!was)
                editor_.document.select({{Entity::Kind::Instance, over_}});
            if (!take("Rotate"))
                return;
            wasSelected_ = was;
            turning_ = std::exchange(hovered_, {});
            angle_ = 0;
            on_.reset();
            return;
        }
        if (!take("Move"))
            return;
        lastTurn_.reset();
        on_ = stickingTo(taken_);
        folds_ = false;
        flat_.clear();
        if (!corner_)
            for (Vec3 n : bendingDirections(editor_.document.activeContent().mesh, taken_))
            {
                n = editor_.document.activeTransform().normal(n);
                for (const Vec3 other : flat_)
                    n = n - other * dot(n, other);
                flat_.push_back(normalized(n));
            }
        if (flat_.size() == 3)
            flat_.clear();
        from_ = snap_.point;
        by_ = {};
        sheet_.reset();
        pinned_.reset();
        if (corner_ || taken_.size() != 1 || copies_)
            return;
        const Entity one = *taken_.begin();
        if (one.kind == Entity::Kind::Note)
            if (const Note& note = editor_.document.activeContent().notes[one.id]; note.onScreen || note.leader == Note::Leader::View)
            {
                pinned_ = one.id;
                pressed_ = pixel_;
                return;
            }
        sheet_ = planeOf(one);
        const Ray ray = editor_.projection().ray(pixel_);
        if (const auto t = sheet_ ? sheet_->hit(ray) : std::nullopt; t && *t > 0)
            from_ = ray.at(*t);
        else
            sheet_.reset();
    }

    bool MoveTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Ctrl && pressed)
        {
            if (pinned_)
                return false;
            toggleCopy();
            return true;
        }
        if (key == Key::Alt && pressed && isRunning_ && !turning_ && !flat_.empty())
        {
            modifiers_ = modifiers;
            folds_ = !folds_;
            if (hasSnap_)
                find();
            return true;
        }
        if (turning_ && (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down || key == Key::Shift))
            return false; // the axis is given
        return PointTool::key(key, pressed, modifiers);
    }

    bool MoveTool::enterAngle(const std::string& text)
    {
        if (enterRow(text))
            return true;
        const auto angle = parseAngle(text);
        if (!angle)
            return false;
        if (isRunning_)
        {
            editor_.document.restart();
            editor_.document.select(taken_);
        }
        else if (!again())
            return false;
        angle_ = angle_ < 0 ? -*angle : *angle;
        apply();
        finish();
        return true;
    }

    bool MoveTool::enter(const std::string& text)
    {
        if (pinned_)
            return false; // it has no length
        if (turning_ || (!isRunning_ && lastTurn_))
        {
            if (!isRunning_)
                turning_ = lastTurn_;
            const bool done = enterAngle(text);
            if (!isRunning_)
                lastTurn_ = std::exchange(turning_, {});
            return done;
        }
        if (enterRow(text))
            return true;
        Vec3 by;
        const bool absolute = text.starts_with('['), relative = text.starts_with('<');
        if (absolute || relative)
        {
            const auto end = text.find(absolute ? ']' : '>');
            const auto parts = splitList(std::string_view(text).substr(1, (end == std::string::npos ? text.size() : end) - 1));
            if (parts.size() != 3)
                return false;
            Vec3 p;
            double* const into[]{&p.x, &p.y, &p.z};
            for (std::size_t i = 0; i < 3; ++i)
                if (const auto value = parseLength(parts[i], editor_.units()))
                    *into[i] = *value;
                else
                    return false;
            by = absolute ? editor_.axes().point(p) - from_ : editor_.axes().vector(p);
        }
        else
        {
            const auto value = parseLength(text, editor_.units());
            if (!value || by_ == Vec3{})
                return false;
            by = normalized(by_) * *value;
        }
        if (isRunning_)
        {
            editor_.document.restart();
            editor_.document.select(taken_);
        }
        else if (!again())
            return false;
        by_ = along(by);
        apply();
        finish();
        return true;
    }

    std::string MoveTool::status() const
    {
        if (turning_)
            return "Click where the rotation ends, or type an angle. Ctrl = copy; afterwards 5x makes a row of copies.";
        if (hovered_)
            return "Click to turn it around the middle of this side.";
        if (isRunning_ && on_ && !copies_)
            return "It slides on its face: click where it goes or type a distance. Ctrl = copy. To take it off, choose Unglue in its menu.";
        if (isRunning_ && !copies_ && !flat_.empty())
            return folds_ ? "Click where it goes or type a distance. The faces around it fold. Alt = keep them flat, Ctrl = copy."
                          : "Click where it goes or type a distance. The faces around it stay flat. Alt = let them fold, Ctrl = copy.";
        if (isRunning_)
            return copies_ ? "Click where the copy goes or type a distance. Afterwards 5x makes a row of copies, 5/ divides the distance. Ctrl = move."
                           : "Click where it goes or type a distance. Ctrl = copy, Shift or arrow keys = keep the direction.";
        return copies_ ? "Click a point to copy from. Ctrl = move instead." : "Click a point to move from. Without a selection, what is clicked is moved. Ctrl = copy.";
    }
    std::string MoveTool::measure() const { return hovered_ ? "" : turning_ || (!isRunning_ && lastTurn_) ? formatAngle(std::abs(angle_), editor_.units()) : by_ == Vec3{} ? "" : formatLength(length(by_), editor_.units()); }

    // ---- Rotate and Protractor ---------------------------------------------------------------------

    void RotateTool::prepare(Inference::Request& request) const
    {
        if (!center_ || aiming_)
            return;
        request.plane = Plane::through(*center_, normal_);
        request.planeOnly = true;
    }

    void RotateTool::moved()
    {
        if (!center_)
        {
            // At a corner or an edge it lies on the face that is seen there.
            const auto face = snap_.kind == Snap::Kind::Face && snap_.plane ? std::nullopt : editor_.view().faceAt(pixel_);
            normal_ = lockedNormal_ ? *lockedNormal_ : snap_.kind == Snap::Kind::Face && snap_.plane ? snap_.plane->normal : face && std::abs(face->plane.distance(snap_.point)) <= 1e-3 ? face->plane.normal : editor_.axes().z;
            // Seen from the back the angles would run the other way.
            if (dot(normal_, editor_.projection().ray(pixel_).direction) > 0 && !lockedNormal_)
                normal_ = -normal_;
            under_ = !guides_ && editor_.document.selection().empty() ? underMouse(true) : Selection{};
            return;
        }
        if (aiming_)
        {
            if (const Vec3 way = snap_.point - *center_; length(pixel_ - pressed_) >= DRAG && length(way) > TOLERANCE)
                normal_ = normalized(dot(way, editor_.projection().ray(pixel_).direction) > 0 ? -way : way);
            return;
        }
        if (!arm_)
            return;
        angle_ = angleTo(editor_, Plane::through(*center_, normal_), *center_, *arm_, snap_, pixel_);
        if (isRunning_)
            apply();
    }

    void RotateTool::clicked()
    {
        if (!center_)
        {
            if (!guides_ && !hasSomething())
            {
                editor_.tell("Select what to rotate first, or click it.");
                return;
            }
            if (!guides_ && !take("Rotate"))
                return;
            center_ = snap_.point;
            const auto on = guides_ ? std::nullopt : stickingTo(taken_);
            if (on)
                normal_ = dot(*on, normal_) < 0 ? -*on : *on; // what sticks to a face turns on it
            aiming_ = !on;
            angle_ = 0;
            return;
        }
        if (!arm_)
        {
            const Vec3 to = Plane::through(*center_, normal_).project(snap_.point) - *center_;
            if (length(to) > TOLERANCE)
                arm_ = normalized(to);
            return;
        }
        lastCenter_ = center_;
        lastArm_ = arm_;
        lastNormal_ = normal_;
        lastAngle_ = angle_;
        if (guides_)
            makeGuide();
        else
            finish();
        center_.reset();
        arm_.reset();
        lockedNormal_.reset();
        lockedBy_ = -1;
    }

    void RotateTool::up(Vec2 pixel, Modifiers modifiers)
    {
        if (!aiming_)
        {
            TransformTool::up(pixel, modifiers);
            return;
        }
        // The axis went with the mouse; it stays as it is now.
        move(pixel, modifiers);
        aiming_ = isDown_ = false;
        find();
    }

    void RotateTool::makeGuide()
    {
        if (copies_)
            return; // it only measures
        const Transform back = editor_.document.activeTransform().inverse();
        editor_.document.begin("Guide");
        editor_.document.active().guides.add({back.point(*lastCenter_), normalized(back.vector(Transform::rotation({}, lastNormal_, lastAngle_).vector(*lastArm_)))});
        editor_.document.commit();
        guideMade_ = editor_.document.revision();
    }

    bool RotateTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Ctrl && pressed)
        {
            toggleCopy();
            return true;
        }
        const bool arrow = key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down;
        if (arrow && !center_)
        {
            if (!pressed)
                return false;
            const int axis = key == Key::Right ? 0 : key == Key::Left ? 1 : key == Key::Up ? 2 : -1;
            if (axis < 0 || axis == lockedBy_)
            {
                lockedNormal_.reset();
                lockedBy_ = -1;
            }
            else
            {
                const Transform axes = editor_.axes();
                lockedNormal_ = axis == 0 ? axes.x : axis == 1 ? axes.y : axes.z;
                lockedBy_ = axis;
            }
            if (hasSnap_)
                find();
            return true;
        }
        if (key == Key::Shift && !center_ && pressed && hasSnap_)
        {
            // Keeps the disc as it lies.
            if (lockedNormal_)
                lockedNormal_.reset();
            else
                lockedNormal_ = normal_;
            lockedBy_ = -1;
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    bool RotateTool::enter(const std::string& text)
    {
        if (guides_)
        {
            const auto angle = parseAngle(text);
            if (!angle)
                return false;
            if (center_ && arm_)
            {
                lastCenter_ = center_;
                lastArm_ = arm_;
                lastNormal_ = normal_;
                lastAngle_ = angle_ < 0 ? -*angle : *angle;
            }
            else if (!center_ && guideMade_ != 0 && guideMade_ == editor_.document.revision() && editor_.document.canUndo())
            {
                editor_.document.undo();
                lastAngle_ = lastAngle_ < 0 ? -*angle : *angle;
            }
            else
                return false;
            makeGuide();
            center_.reset();
            arm_.reset();
            return true;
        }
        const bool running = isRunning_;
        if (running && !arm_)
            return false;
        const auto takeBack = [&] {
            center_ = lastCenter_;
            normal_ = lastNormal_;
            angle_ = lastAngle_;
        };
        const auto done = [&] {
            lastAngle_ = angle_;
            center_.reset();
            arm_.reset();
        };
        if (running)
        {
            lastCenter_ = center_;
            lastArm_ = arm_;
            lastNormal_ = normal_;
            lastAngle_ = angle_;
        }
        else if (!lastCenter_)
            return false;
        takeBack();
        if (enterRow(text))
        {
            done();
            return true;
        }
        const auto angle = parseAngle(text);
        if (!angle || (!running && !again()))
        {
            if (!running)
                center_.reset();
            return false;
        }
        if (running)
        {
            editor_.document.restart();
            editor_.document.select(taken_);
        }
        // A number goes the way the mouse has gone.
        angle_ = lastAngle_ < 0 ? -*angle : *angle;
        apply();
        finish();
        done();
        return true;
    }

    void RotateTool::cancel()
    {
        TransformTool::cancel();
        under_.clear();
        center_.reset();
        arm_.reset();
        lockedNormal_.reset();
        lockedBy_ = -1;
        angle_ = 0;
        aiming_ = false;
    }

    std::string RotateTool::status() const
    {
        if (aiming_)
            return "Let go, or drag along the axis to turn around.";
        if (!center_)
            return guides_ ? "Click the center of the angle, or drag from it along the axis. Arrow keys or Shift = keep the direction of the protractor. Ctrl = only measure."
                           : copies_ ? "Click the center of rotation. Ctrl = rotate without copying." : "Click the center of rotation, or drag from it along the axis. Arrow keys or Shift = keep the direction of the protractor. Ctrl = copy.";
        if (!arm_)
            return "Click the direction from which the angle begins.";
        return guides_ ? "Click where the angle ends, or type it (30 or 3:12)." : "Click where the rotation ends, or type an angle. Ctrl = copy; afterwards 5x makes a row of copies.";
    }
    std::string RotateTool::measure() const
    {
        const double angle = center_ ? angle_ : lastAngle_;
        return (center_ && arm_) || (!center_ && lastCenter_) ? formatAngle(std::abs(angle), editor_.units()) : "";
    }

    void RotateTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!center_)
            overlay.hovered = under_;
        if (!hasSnap_)
            return;
        const Vec3 center = center_.value_or(snap_.point);
        const double radius = DISC * editor_.projection().pixelSize(center);
        const PlaneFrame frame(center, normal_, arm_ ? *arm_ : anyPerpendicular(normal_));
        const auto on = [&](double r, double angle) { return frame.to3D({r * std::cos(angle), r * std::sin(angle)}); };
        addDisc(overlay, editor_, frame);
        if (aiming_ && distance(center, snap_.point) > TOLERANCE)
            overlay.lines.push_back({center, snap_.point, colorAlong(editor_.axes(), snap_.point - center), 1.5, true});
        else if (center_ && !arm_)
            overlay.lines.push_back({center, Plane::through(center, normal_).project(snap_.point), colors::BLACK, 1, true});
        if (arm_)
        {
            const double reach = std::max(radius, distance(center, snap_.point));
            overlay.lines.push_back({center, on(reach, 0), colors::BLACK, 1, true});
            overlay.lines.push_back(guides_ ? Overlay::Line{center, on(radius, angle_), colors::PREVIEW, 1, true, true} : Overlay::Line{center, on(reach, angle_), colors::BLACK, 1.5});
        }
    }

    // ---- Scale -------------------------------------------------------------------------------------

    void ScaleTool::measureBox()
    {
        if (isRunning_ || (boxOf_ == editor_.document.revision() && boxSelection_ == editor_.document.selectionRevision()))
            return;
        boxOf_ = editor_.document.revision();
        boxSelection_ = editor_.document.selectionRevision();
        box_ = {};
        const Selection& selection = editor_.document.selection();
        frame_ = editor_.axes();
        Transform inGroup = editor_.document.activeTransform().inverse() * frame_;
        if (selection.size() == 1 && selection.begin()->kind == Entity::Kind::Instance)
        {
            // One group is scaled along its own directions, unless it is askew already.
            const Transform own = editor_.document.activeTransform() * editor_.document.activeContent().instances[selection.begin()->id].at;
            const Vec3 x = normalized(own.x), y = normalized(own.y), z = normalized(own.z);
            if (std::abs(dot(x, y)) < 1e-6 && std::abs(dot(x, z)) < 1e-6 && std::abs(dot(y, z)) < 1e-6)
            {
                frame_ = {x, y, dot(cross(x, y), z) < 0 ? -z : z, own.t};
                inGroup = editor_.document.activeTransform().inverse() * frame_;
            }
        }
        if (!selection.empty())
            box_ = boundsOf(editor_.document, selection, inGroup);
    }

    std::vector<ScaleTool::Grip> ScaleTool::grips() const
    {
        std::vector<Grip> all;
        if (box_.isEmpty())
            return all;
        const Vec3 size = box_.size();
        const bool flatX = size.x <= TOLERANCE, flatY = size.y <= TOLERANCE, flatZ = size.z <= TOLERANCE;
        for (int x = flatX ? 0 : -1; x <= (flatX ? 0 : 1); ++x)
            for (int y = flatY ? 0 : -1; y <= (flatY ? 0 : 1); ++y)
                for (int z = flatZ ? 0 : -1; z <= (flatZ ? 0 : 1); ++z)
                    if (x != 0 || y != 0 || z != 0)
                        all.push_back({x, y, z});
        return all;
    }

    Vec3 ScaleTool::placeOf(Grip grip) const
    {
        const Vec3 half = box_.size() * 0.5;
        return frame_.point(box_.center() + Vec3{half.x * grip.x, half.y * grip.y, half.z * grip.z});
    }

    bool ScaleTool::isInSight(Grip grip) const
    {
        const Style& style = editor_.document.model().style;
        return style.xray || style.faces == Style::Faces::Wireframe || editor_.view().isVisible(placeOf(grip));
    }

    Vec3 ScaleTool::anchor() const { return modifiers_.ctrl ? frame_.point(box_.center()) : placeOf({-held_->x, -held_->y, -held_->z}); }

    bool ScaleTool::isUniform() const
    {
        const Vec3 size = box_.size();
        const int all = (size.x > TOLERANCE ? 1 : 0) + (size.y > TOLERANCE ? 1 : 0) + (size.z > TOLERANCE ? 1 : 0);
        // The corners keep the proportions, the others do not; Shift is the other way round.
        return (axesOf(*current()) == all && all > 1) != modifiers_.shift;
    }

    std::string ScaleTool::axesInWords(const char* what) const
    {
        const auto& grip = current();
        if (!grip || isUniform())
            return what;
        std::string names;
        const Transform axes = editor_.axes();
        for (const auto& [side, axis] : {std::pair{grip->x, frame_.x}, std::pair{grip->y, frame_.y}, std::pair{grip->z, frame_.z}})
            if (side != 0)
                // A group that is turned has directions without a color.
                if (const char* color = parallel(axis, axes.x, 1e-3) ? "Red" : parallel(axis, axes.y, 1e-3) ? "Green" : parallel(axis, axes.z, 1e-3) ? "Blue" : nullptr)
                    names += (names.empty() ? "" : ", ") + std::string(color);
        return names.empty() ? what : names + " " + what;
    }

    void ScaleTool::move(Vec2 pixel, Modifiers modifiers)
    {
        pixel_ = pixel;
        modifiers_ = modifiers;
        if (isRunning_)
        {
            find();
            return;
        }
        measureBox();
        hovered_.reset();
        const Projection projection = editor_.projection();
        double best = 13, depth = INFINITY;
        for (const Grip grip : grips())
            if (const auto at = projection.toPixel(placeOf(grip)))
            {
                const double away = length(*at - pixel), far = projection.depth(placeOf(grip));
                if (away >= best + 2 || !isInSight(grip))
                    continue;
                if (away < best - 2 || (away < best + 2 && far < depth && away < 13))
                {
                    best = away;
                    depth = far;
                    hovered_ = grip;
                }
            }
    }

    void ScaleTool::refresh()
    {
        measureBox();
        if (isRunning_)
            find();
    }

    void ScaleTool::prepare(Inference::Request& request) const
    {
        const Vec3 from = anchor(), to = placeOf(*held_);
        if (isUniform() || axesOf(*held_) == 1)
            request.lock = Lock{Lock::Kind::Line, from, normalized(to - from), colors::BLACK, ""};
        else if (axesOf(*held_) == 2)
        {
            request.plane = Plane::through(from, held_->x == 0 ? frame_.x : held_->y == 0 ? frame_.y : frame_.z);
            request.planeOnly = true;
        }
        else
            request.plane = Plane::through(to, -editor_.camera().forward());
    }

    void ScaleTool::moved()
    {
        if (!isRunning_)
            return;
        const Vec3 from = anchor(), whole = placeOf(*held_) - from, now = snap_.point - from;
        const auto part = [&](Vec3 axis, int side) {
            if (side == 0)
                return 1.0;
            const double before = dot(whole, axis);
            return std::abs(before) <= TOLERANCE ? 1.0 : dot(now, axis) / before;
        };
        Vec3 factors;
        if (isUniform())
        {
            const double f = dot(now, whole) / dot(whole, whole);
            factors = {f, f, f};
        }
        else
            factors = {part(frame_.x, held_->x), part(frame_.y, held_->y), part(frame_.z, held_->z)};
        // Round numbers catch, unless a point of the model is meant.
        if (!snap_.isPoint())
            for (double* f : {&factors.x, &factors.y, &factors.z})
                for (const double round : {-1.0, 0.5, 1.0, 1.5, 2.0, 3.0})
                    if (std::abs(*f - round) < 0.02)
                        *f = round;
        for (double* f : {&factors.x, &factors.y, &factors.z})
            if (std::abs(*f) < 1e-3)
                *f = 1e-3; // nothing can come back from zero
        factors_ = factors;
        apply();
    }

    Transform ScaleTool::transformation(double) const { return Transform::scaling(anchor(), factors_, {frame_.x, frame_.y, frame_.z}); }

    void ScaleTool::clicked()
    {
        if (isRunning_)
        {
            finish();
            boxOf_ = 0;
            measureBox();
            hovered_.reset();
            return;
        }
        measureBox();
        if (editor_.document.selection().empty())
        {
            const auto hit = editor_.view().pick(pixel_);
            if (hit)
            {
                editor_.document.select(wholeOf(editor_.document.activeContent().mesh, *hit));
                measureBox();
            }
            else
                editor_.tell("Select what to scale first, or click it.");
            return;
        }
        if (!hovered_ || !take("Scale"))
            return;
        held_ = hovered_;
        before_ = {box_, frame_};
        factors_ = {1, 1, 1};
    }

    Vec3 ScaleTool::filled(const std::vector<double>& factors) const
    {
        if (factors.size() == 1 && (isUniform() || axesOf(*held_) > 1))
            return {factors[0], factors[0], factors[0]};
        Vec3 all{1, 1, 1};
        std::size_t next = 0;
        if (held_->x != 0)
            all.x = factors[next++];
        if (held_->y != 0 && next < factors.size())
            all.y = factors[next++];
        if (held_->z != 0 && next < factors.size())
            all.z = factors[next++];
        return all;
    }

    bool ScaleTool::enter(const std::string& text)
    {
        if (!held_)
            return false;
        hovered_.reset(); // the last one is meant, wherever the mouse is now
        const auto parts = splitList(text);
        if (parts.empty() || (parts.size() != 1 && parts.size() != static_cast<std::size_t>(axesOf(*held_))))
            return false;
        std::tie(box_, frame_) = before_;
        const bool done = enterFactors(parts);
        if (!isRunning_)
        {
            boxOf_ = 0;
            measureBox();
        }
        return done;
    }

    bool ScaleTool::enterFactors(const std::vector<std::string>& parts)
    {
        // A plain number is a factor; one with a unit is the size that is wanted.
        std::vector<double> factors;
        const Vec3 size = box_.size();
        const double sizes[]{size.x, size.y, size.z};
        const int sides[]{held_->x, held_->y, held_->z};
        std::size_t axis = 0;
        for (const auto& part : parts)
        {
            while (axis < 3 && sides[axis] == 0)
                ++axis;
            if (const auto factor = parseNumber(part))
                factors.push_back(*factor);
            else if (const auto wanted = parseLength(part, editor_.units()); wanted && axis < 3 && sizes[axis] > TOLERANCE)
                factors.push_back(*wanted / sizes[axis]);
            else
                return false;
            if (std::abs(factors.back()) < 1e-6)
                return false;
            ++axis;
        }
        if (isRunning_)
        {
            editor_.document.restart();
            editor_.document.select(taken_);
        }
        else if (!again())
            return false;
        factors_ = filled(factors);
        apply();
        finish();
        return true;
    }

    bool ScaleTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        modifiers_ = modifiers;
        if (key == Key::Ctrl || key == Key::Shift)
        {
            if (isRunning_)
                find();
            return true;
        }
        if (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down)
            return false;
        return PointTool::key(key, pressed, modifiers);
    }

    void ScaleTool::cancel()
    {
        TransformTool::cancel();
        hovered_.reset();
        held_.reset();
        boxOf_ = 0;
    }

    std::string ScaleTool::status() const
    {
        if (isRunning_)
            return "Click where it should end, or type a factor (1.5) or a size (3m). Ctrl = about the center, Shift = keep or free the proportions.";
        return editor_.document.selection().empty() ? "Click what to scale." : "Click a grip and move it. The opposite side stays in place.";
    }

    std::string ScaleTool::measure() const
    {
        if (!held_ || (!isRunning_ && hovered_))
            return "";
        if (isUniform() && factors_.x == factors_.y && factors_.y == factors_.z)
            return formatNumber(factors_.x, 2);
        std::string text;
        for (const auto& [side, factor] : {std::pair{held_->x, factors_.x}, std::pair{held_->y, factors_.y}, std::pair{held_->z, factors_.z}})
            if (side != 0)
                text += (text.empty() ? "" : ", ") + formatNumber(factor, 2);
        return text;
    }

    void ScaleTool::draw(Overlay& overlay) const
    {
        if (box_.isEmpty() || editor_.document.selection().empty())
            return;
        const Transform shown = isRunning_ ? transformation(1) : Transform{};
        const auto corners = box_.corners();
        for (std::size_t i = 0; i < 8; ++i)
            for (const std::size_t bit : {1U, 2U, 4U})
                if ((i & bit) == 0 && !same(corners[i], corners[i | bit]))
                    overlay.lines.push_back({shown.point(frame_.point(corners[i])), shown.point(frame_.point(corners[i | bit])), Color{250, 226, 0, 255}, 2, false, false, true});
        const auto& now = current();
        const bool showsOne = isRunning_ || hovered_;
        // They look as if all were of one size in the model: nearer ones are larger, however far away the whole is.
        const Projection& projection = editor_.projection();
        const double middle = projection.pixelSize(shown.point(frame_.point(box_.center())));
        const auto add = [&](Vec3 at, Color color, double size) {
            const Vec3 there = shown.point(at);
            overlay.cubes.push_back({there, {frame_.x, frame_.y, frame_.z}, color, size * std::clamp(middle / projection.pixelSize(there), 0.6, 2.0)});
        };
        constexpr Color STILL{255, 120, 120, 255};
        for (const Grip grip : grips())
        {
            const bool active = showsOne && now == grip, opposite = showsOne && !modifiers_.ctrl && *now == Grip{-grip.x, -grip.y, -grip.z};
            if (!active && !opposite && (isRunning_ || !isInSight(grip)))
                continue;
            add(placeOf(grip), active ? colors::RED : opposite ? STILL : Color{20, 205, 40, 255}, active ? 17 : 15);
        }
        if (!showsOne)
            return;
        const Vec3 still = modifiers_.ctrl ? frame_.point(box_.center()) : placeOf({-now->x, -now->y, -now->z});
        if (modifiers_.ctrl)
            add(still, STILL, 15);
        overlay.lines.push_back({shown.point(still), shown.point(placeOf(*now)), colors::BLACK, 1, true});
        if (isRunning_ && !snap_.tip.empty())
            overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, snap_.tip};
        else if (!isRunning_)
            overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, axesInWords(isUniform() ? "Uniform Scale" : "Scale") + (modifiers_.ctrl ? " about the Center" : " from the Opposite Side")};
    }
}
