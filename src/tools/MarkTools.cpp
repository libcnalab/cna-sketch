// SPDX-License-Identifier: MIT
#include "tools/MarkTools.hpp"

#include "tools/SelectTools.hpp"

#include <algorithm>
#include <utility>

namespace sketch
{
    // ---- Paint Bucket ------------------------------------------------------------------------------

    std::string PaintTool::status() const
    {
        if (!editor_.hasPaint())
            return "Choose a material in the window Materials, then click what to paint. Alt = take a material from the model.";
        return "Click what to paint. Ctrl = everything connected with the same material, Shift = everything with it, Alt = take a material from the model.";
    }

    std::optional<PaintTool::Aim> PaintTool::aim(Vec2 pixel)
    {
        const View view = editor_.view();
        const auto hit = view.faceAt(pixel);
        const Definition& d = editor_.document.activeContent();
        if (hit && hit->isActive())
        {
            const FaceLook& look = d.mesh.faces[hit->face].look;
            const bool back = dot(hit->plane.normal, editor_.projection().ray(pixel).direction) > 0;
            return Aim{{Entity::Kind::Face, hit->face}, back ? look.back : look.front, back};
        }
        if (hit && hit->place.where == Place::Where::Inside)
        {
            // For taking a material, the one that is seen; for painting, the whole group.
            const FaceLook& look = editor_.document.model().definition(hit->place.definition).mesh.faces[hit->face].look;
            const Id own = dot(hit->plane.normal, editor_.projection().ray(pixel).direction) > 0 ? look.back : look.front;
            return Aim{{Entity::Kind::Instance, hit->place.instance}, own != NONE ? own : hit->place.material, false, own != NONE};
        }
        if (const auto entity = view.pick(pixel); entity && entity->kind == Entity::Kind::Edge)
            return Aim{*entity, d.mesh.edges[entity->id].material, false};
        return std::nullopt;
    }

    void PaintTool::move(Vec2, Modifiers) {}

    void PaintTool::down(Vec2 pixel, Modifiers modifiers)
    {
        const auto target = aim(pixel);
        if (!target)
            return;
        if (modifiers.alt)
        {
            const auto shown = editor_.materialAt(pixel);
            editor_.choosePaint(target->material, shown ? shown->sample : std::nullopt);
            return;
        }
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const auto materialOf = [&](Id f) { return target->back ? mesh.faces[f].look.back : mesh.faces[f].look.front; };
        Selection some{target->entity};
        if (editor_.document.isSelected(target->entity))
            some = editor_.document.selection();
        if (target->entity.kind == Entity::Kind::Face)
        {
            if (modifiers.shift)
            {
                for (const Id f : mesh.faces.ids())
                    if (materialOf(f) == target->material)
                        some.insert({Entity::Kind::Face, f});
            }
            else if (modifiers.ctrl)
            {
                std::vector<Id> open{target->entity.id};
                while (!open.empty())
                {
                    const Id f = open.back();
                    open.pop_back();
                    for (const Id e : mesh.faceEdges(f))
                        for (const Id other : mesh.edges[e].faces)
                            if (materialOf(other) == target->material && some.insert({Entity::Kind::Face, other}).second)
                                open.push_back(other);
                }
            }
            else if (some.size() == 1)
            {
                // A curved surface is one thing.
                std::vector<Id> open{target->entity.id};
                while (!open.empty())
                {
                    const Id f = open.back();
                    open.pop_back();
                    for (const Id e : mesh.faceEdges(f))
                        if (mesh.edges[e].soft)
                            for (const Id other : mesh.edges[e].faces)
                                if (some.insert({Entity::Kind::Face, other}).second)
                                    open.push_back(other);
                }
            }
        }
        Id material = editor_.document.model().materials.has(editor_.paint) ? editor_.paint : NONE;
        if (editor_.newPaint)
        {
            material = commands::paint(editor_.document, some, *editor_.newPaint, target->back);
            editor_.choosePaint(material);
        }
        else
            commands::paint(editor_.document, some, material, target->back, material == NONE ? std::nullopt : editor_.paintSample);

        // Where nothing is to be seen of it, the user has to know why.
        const Model& model = editor_.document.model();
        const Style::Faces faces = model.style.faces;
        if (material == NONE && (target->material == NONE || target->hasOwn))
            editor_.tell("No material is chosen: choose one in the window Materials first.");
        else if (material != NONE && faces != Style::Faces::Shaded && faces != Style::Faces::Textured && !model.style.colorByLayer)
            editor_.tell("Painted, but this face style shows no materials: choose View > Face Style > Shaded With Textures.");
        else if (target->entity.kind == Entity::Kind::Instance && editor_.document.activeContent().instances[target->entity.id].locked)
            editor_.tell("This is locked: Edit > Unlock.");
        else if (target->hasOwn)
            editor_.tell("This face in the group has a material of its own: double-click the group with Select, then paint the face.");
    }

    // ---- Divide ------------------------------------------------------------------------------------

    void DivideTool::move(Vec2 pixel, Modifiers)
    {
        pixel_ = pixel;
        const auto line = commands::divisionOf(editor_.document, 1);
        if (!line)
            return;
        // How far along the line the mouse is.
        const Transform world = editor_.document.activeTransform();
        const Projection projection = editor_.projection();
        double whole = 0, wide = 0, at = 0, nearest = std::numeric_limits<double>::infinity();
        for (std::size_t i = 1; i < line->path.size(); ++i)
        {
            const double part = distance(line->path[i - 1], line->path[i]);
            const auto a = projection.toPixel(world.point(line->path[i - 1])), b = projection.toPixel(world.point(line->path[i]));
            if (a && b)
            {
                const Vec2 way = *b - *a;
                const double t = dot(way, way) > 0 ? std::clamp(dot(pixel - *a, way) / dot(way, way), 0.0, 1.0) : 0, away = length(*a + way * t - pixel);
                wide += length(way);
                if (away < nearest)
                {
                    nearest = away;
                    at = whole + part * t;
                }
            }
            whole += part;
        }
        if (!(whole > 0))
            return;
        const double part = std::min(at, whole - at) / whole;
        const int most = std::clamp(static_cast<int>(wide / 8), 2, 200);
        parts_ = part * most <= 1 ? most : std::clamp(static_cast<int>(std::lround(1 / part)), 2, most);
    }

    bool DivideTool::finish(int parts)
    {
        const bool done = commands::divideLine(editor_.document, parts);
        if (done)
            editor_.use(ToolKind::Select);
        return done;
    }

    void DivideTool::down(Vec2 pixel, Modifiers modifiers)
    {
        move(pixel, modifiers);
        if (!finish(parts_))
            editor_.use(ToolKind::Select);
    }

    bool DivideTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || key != Key::Escape)
            return false;
        editor_.use(ToolKind::Select);
        return true;
    }

    bool DivideTool::enter(const std::string& text)
    {
        const auto parts = parseNumber(text);
        return parts && *parts >= 2 && *parts <= 1000 && *parts == std::floor(*parts) && finish(static_cast<int>(*parts));
    }

    void DivideTool::draw(Overlay& overlay) const
    {
        const auto line = commands::divisionOf(editor_.document, parts_);
        if (!line)
            return;
        const Transform world = editor_.document.activeTransform();
        for (const Vec3 p : line->points)
            overlay.dots.push_back({world.point(p), colors::RED, Overlay::Dot::Shape::Square, 8});
        if (pixel_)
            overlay.tip = Overlay::Label{*pixel_ + Vec2{16, 24}, std::to_string(parts_) + " segments of " + formatLength(length(world.x) * line->length, editor_.units())};
    }

    // ---- Dimensions --------------------------------------------------------------------------------

    Plane DimensionTool::planeOf() const
    {
        // Of the planes through the measured line that hold a direction of the axes, the one seen best.
        const Vec3 along = normalized(*b_ - *a_);
        const Vec3 look = editor_.projection().ray(pixel_).direction;
        const Transform axes = editor_.axes();
        Vec3 best;
        double score = -1;
        for (const Vec3 axis : {axes.x, axes.y, axes.z})
        {
            const Vec3 normal = normalized(cross(along, axis));
            if (normal == Vec3{} || length(cross(along, axis)) < 1e-3)
                continue;
            if (const double s = std::abs(dot(normal, look)); s > score + 1e-9)
            {
                score = s;
                best = normal;
            }
        }
        return Plane::through(*a_, best);
    }

    Vec3 DimensionTool::offset() const
    {
        const Vec3 along = normalized(*b_ - *a_), to = planeOf().project(snap_.point) - *a_;
        return to - along * dot(to, along);
    }

    void DimensionTool::prepare(Inference::Request& request) const
    {
        if (!b_ && !round_)
            return;
        request.plane = round_ ? Plane::through(round_->center, round_->normal) : planeOf();
        request.planeOnly = true;
    }

    bool DimensionTool::takeCurve()
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const Transform world = editor_.document.activeTransform();
        for (const EdgeHit& hit : editor_.view().edgesNear(pixel_, 10))
        {
            if (!hit.isActive() || !mesh.edges.has(hit.edge))
                continue;
            const Id c = mesh.edges[hit.edge].curve;
            if (c == NONE || !mesh.curves.has(c) || (mesh.curves[c].kind != Curve::Kind::Circle && mesh.curves[c].kind != Curve::Kind::Arc) || mesh.curves[c].radius <= TOLERANCE)
                return false;
            // The ends of the segments are nothing to measure to, but for those where something else begins.
            if (snap_.kind == Snap::Kind::Endpoint)
                for (const Id v : {mesh.edges[hit.edge].a, mesh.edges[hit.edge].b})
                    if (same(world.point(mesh.position(v)), snap_.point) && (mesh.vertices[v].edges.size() != 2 || std::ranges::any_of(mesh.vertices[v].edges, [&](Id e) { return mesh.edges[e].curve != c; })))
                        return false;
            const Curve& curve = mesh.curves[c];
            Round made{world.point(curve.center), world.normal(curve.normal), 0, curve.kind == Curve::Kind::Circle ? Dimension::Kind::Diameter : Dimension::Kind::Radius, {}};
            for (const Id e : mesh.edges.ids())
                if (mesh.edges[e].curve == c)
                    for (const Id v : {mesh.edges[e].a, mesh.edges[e].b})
                        made.points.push_back(world.point(mesh.position(v)));
            made.radius = distance(made.points.front(), made.center);
            round_ = std::move(made);
            return true;
        }
        return false;
    }

    Dimension DimensionTool::round() const
    {
        const Vec3 to = Plane::through(round_->center, round_->normal).project(snap_.point);
        Vec3 way = normalized(to - round_->center);
        if (way == Vec3{})
            way = normalized(round_->points.front() - round_->center);
        // Beside an arc there is nothing to point at: then at the end that is nearer.
        const auto from = [&](Vec3 p) {
            double least = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i + 1 < round_->points.size(); i += 2)
                least = std::min(least, distance(p, lerp(round_->points[i], round_->points[i + 1], nearestOnSegment(round_->points[i], round_->points[i + 1], p))));
            return least;
        };
        double sagitta = 0;
        for (std::size_t i = 0; i + 1 < round_->points.size(); i += 2)
            sagitta = std::max(sagitta, round_->radius - distance(lerp(round_->points[i], round_->points[i + 1], 0.5), round_->center));
        if (from(round_->center + way * round_->radius) > sagitta * 1.01 + TOLERANCE)
            way = normalized(*std::ranges::min_element(round_->points, {}, [&](Vec3 p) { return distance(p, round_->center + way * round_->radius); }) - round_->center);
        Dimension made;
        made.kind = round_->kind;
        made.b = round_->center + way * round_->radius;
        made.a = made.kind == Dimension::Kind::Diameter ? round_->center - way * round_->radius : round_->center;
        made.offset = way * (std::max(dot(to - round_->center, way), 0.0) - round_->radius);
        return made;
    }

    void DimensionTool::place()
    {
        editor_.document.begin("Dimension");
        isPlacing_ = true;
        show();
    }

    void DimensionTool::show()
    {
        const Transform back = editor_.document.activeTransform().inverse();
        Dimension made;
        if (round_)
        {
            made = round();
            made.a = back.point(made.a);
            made.b = back.point(made.b);
            made.offset = back.vector(made.offset);
        }
        else
            made = {back.point(*a_), back.point(*b_), back.vector(offset()), "", 0};
        made.layer = editor_.document.model().activeLayer;
        editor_.document.active().dimensions.add(std::move(made));
    }

    void DimensionTool::beforeSnap()
    {
        if (isPlacing_)
            editor_.document.restart();
    }

    void DimensionTool::moved()
    {
        under_.clear();
        if (isPlacing_)
            show();
        else if (const bool corner = snap_.kind == Snap::Kind::Endpoint; !a_ && (corner || snap_.kind == Snap::Kind::Edge || snap_.kind == Snap::Kind::Midpoint))
            for (const EdgeHit& hit : editor_.view().edgesNear(pixel_, 10))
                if (hit.isActive() && (!corner || editor_.document.activeContent().mesh.edges[hit.edge].curve != NONE)) // a corner is a point to measure from
                {
                    under_ = wholeOf(editor_.document.activeContent().mesh, {Entity::Kind::Edge, hit.edge});
                    return;
                }
    }

    void DimensionTool::clicked()
    {
        if (isPlacing_)
        {
            isPlacing_ = false;
            editor_.document.commit();
            cancel();
            return;
        }
        under_.clear();
        if (!a_)
        {
            const bool isLine = snap_.kind == Snap::Kind::Edge || snap_.kind == Snap::Kind::Midpoint;
            if ((isLine || snap_.kind == Snap::Kind::Endpoint) && takeCurve())
            {
                place();
                return;
            }
            const Mesh& mesh = editor_.document.activeContent().mesh;
            if (isLine)
                for (const EdgeHit& hit : editor_.view().edgesNear(pixel_, 10))
                    if (hit.isActive() && mesh.edges.has(hit.edge))
                    {
                        // A whole edge at once.
                        a_ = hit.a;
                        b_ = hit.b;
                        place();
                        return;
                    }
            a_ = snap_.point;
        }
        else if (!same(snap_.point, *a_))
        {
            b_ = snap_.point;
            place();
        }
    }

    void DimensionTool::cancel()
    {
        PointTool::cancel();
        if (std::exchange(isPlacing_, false))
            editor_.document.abort();
        a_.reset();
        b_.reset();
        round_.reset();
        under_.clear();
    }

    std::string DimensionTool::status() const
    {
        return round_ ? "Click where the dimension goes." : !a_ ? "Click an edge, a circle or an arc to measure, or a first point." : !b_ ? "Click the second point." : "Click where the dimension goes.";
    }

    void DimensionTool::draw(Overlay& overlay) const
    {
        if (isPlacing_)
            return;
        overlay.hovered = under_;
        PointTool::draw(overlay);
        if (a_)
            overlay.lines.push_back({*a_, snap_.point, colors::BLACK, 1, false});
    }

    // ---- Text --------------------------------------------------------------------------------------

    void TextTool::prepare(Inference::Request& request) const
    {
        if (!anchor_)
            return;
        // Beside the place, as far from the viewer.
        request.plane = Plane::through(*anchor_, editor_.camera().forward());
        request.planeOnly = true;
        request.edges = false;
    }

    std::string TextTool::about() const
    {
        const Definition& d = editor_.document.activeContent();
        const Units& units = editor_.units();
        if (snap_.isPoint() && snap_.kind != Snap::Kind::Midpoint)
            return "(" + formatLength(snap_.point.x, units) + ", " + formatLength(snap_.point.y, units) + ", " + formatLength(snap_.point.z, units) + ")";
        if (const auto entity = editor_.view().pick(pixel_))
        {
            if (entity->kind == Entity::Kind::Edge)
                return formatLength(d.mesh.edgeLength(entity->id), units);
            if (entity->kind == Entity::Kind::Face)
                return formatArea(areaOf(editor_.document.model(), d, entity->id), units);
            if (entity->kind == Entity::Kind::Instance)
            {
                const Instance& instance = d.instances[entity->id];
                return instance.name.empty() ? editor_.document.model().definition(instance.definition).name : instance.name;
            }
        }
        return "Text";
    }

    void TextTool::make(Note note)
    {
        // The editor, not the tool: until the answer comes there may be another one.
        const auto add = [&editor = editor_, note](const std::string& text) {
            if (text.empty())
                return;
            Note made = note;
            made.text = text;
            made.layer = editor.document.model().activeLayer;
            editor.tool().cancel();
            editor.document.begin("Text");
            editor.document.active().notes.add(std::move(made));
            editor.document.commit();
            editor.changed();
        };
        if (editor_.writeText)
            editor_.writeText(pixel_, text_, add);
        else
            add(text_);
    }

    void TextTool::clicked()
    {
        if (anchor_)
        {
            const Transform back = editor_.document.activeTransform().inverse();
            Note note;
            note.anchor = back.point(*anchor_);
            note.offset = back.vector(snap_.point - *anchor_);
            anchor_.reset();
            make(std::move(note));
            return;
        }
        if (snap_.kind == Snap::Kind::Free || snap_.kind == Snap::Kind::Plane)
        {
            Note note;
            note.onScreen = true;
            note.place = {pixel_.x / editor_.size().x, pixel_.y / editor_.size().y};
            text_ = "Text";
            make(std::move(note));
            return;
        }
        text_ = about();
        anchor_ = snap_.point;
    }

    void TextTool::draw(Overlay& overlay) const
    {
        if (!anchor_)
        {
            PointTool::draw(overlay);
            return;
        }
        overlay.lines.push_back({*anchor_, snap_.point, colors::BLACK, 1, false});
        overlay.tip = Overlay::Label{pixel_, text_};
    }

    // ---- Section Plane -----------------------------------------------------------------------------

    void SectionTool::moved()
    {
        if (locked_)
            normal_ = *locked_;
        else if (snap_.kind == Snap::Kind::Face && snap_.plane)
        {
            normal_ = snap_.plane->normal;
            if (dot(normal_, editor_.projection().ray(pixel_).direction) > 0)
                normal_ = -normal_;
        }
        else
            normal_ = editor_.axes().z;
    }

    Section SectionTool::section() const
    {
        Section made;
        made.plane = Plane::through(snap_.point, normal_);
        const Box box = editor_.document.model().bounds(editor_.document.activeDefinition());
        const Transform world = editor_.document.activeTransform();
        made.center = made.plane.project(box.isEmpty() ? snap_.point : world.point(box.center()));
        // Large enough to stick out all around.
        double reach = 500;
        if (!box.isEmpty())
            for (const Vec3 corner : box.corners())
                reach = std::max(reach, distance(made.plane.project(world.point(corner)), made.center));
        made.size = 2 * reach * 1.1 / std::sqrt(2.0) * 1.2;
        return made;
    }

    void SectionTool::clicked()
    {
        const Transform back = editor_.document.activeTransform().inverse();
        Section made = section();
        made.plane = back.plane(made.plane);
        made.center = back.point(made.center);
        made.size *= std::cbrt(std::abs(back.determinant()));
        made.active = true;
        made.layer = editor_.document.model().activeLayer;
        editor_.document.begin("Section Plane");
        Definition& d = editor_.document.active();
        for (const Id s : d.sections.ids())
            d.sections[s].active = false;
        d.sections.add(made);
        Style& style = editor_.document.change().style;
        style.showSections = style.sectionCuts = true;
        editor_.document.commit();
        locked_.reset();
        lockedBy_ = -1;
        editor_.useAgain();
    }

    bool SectionTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        const int axis = key == Key::Right ? 0 : key == Key::Left ? 1 : key == Key::Up ? 2 : -1;
        if (pressed && (axis >= 0 || key == Key::Down || key == Key::Shift))
        {
            const Transform axes = editor_.axes();
            if (key == Key::Shift && !locked_)
                locked_ = normal_;
            else if (axis < 0 || axis == lockedBy_)
            {
                locked_.reset();
                lockedBy_ = -1;
            }
            else
            {
                locked_ = axis == 0 ? axes.x : axis == 1 ? axes.y : axes.z;
                lockedBy_ = axis;
            }
            if (hasSnap_)
                find();
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    void SectionTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!hasSnap_)
            return;
        const auto corners = cornersOf(section());
        // In the color of the axis along which one looks.
        const Transform axes = editor_.axes();
        const auto along = [&](Vec3 axis) { return parallel(normal_, axis, 1e-3); };
        const Color color = along(axes.x) ? colors::RED : along(axes.y) ? colors::GREEN : along(axes.z) ? colors::BLUE : colors::ORANGE;
        overlay.add({corners.begin(), corners.end()}, true, color, 1.5);
        overlay.fills.emplace_back(std::vector<Vec3>{corners[0], corners[1], corners[2], corners[0], corners[2], corners[3]}, Color{128, 128, 128, 26});
        // Arrows to where one looks: against the normal, as what is before the plane goes.
        const double size = 40 * editor_.projection().pixelSize(corners[0]);
        for (const Vec3 c : corners)
        {
            overlay.lines.push_back({c, c - normal_ * size * 0.5, color, 1.5, false});
            overlay.fills.emplace_back(arrowHead(c, -normal_ * size), color);
        }
    }

    // ---- putting something down --------------------------------------------------------------------

    PlaceTool::PlaceTool(Editor& editor, commands::Clip clip, std::string name)
        : PointTool(editor), clip_(std::move(clip)), name_(std::move(name)), grip_(clip_.grip.value_or(clip_.box.isEmpty() ? Vec3{} : clip_.box.low))
    {
    }

    void PlaceTool::beforeSnap()
    {
        if (isRunning_)
            editor_.document.restart();
    }

    void PlaceTool::moved()
    {
        if (isDone_)
            return;
        if (!isRunning_)
        {
            editor_.document.begin(name_);
            isRunning_ = true;
        }
        // The content keeps the size and direction it had in the model, wherever it is put down.
        const Transform place = clip_.place;
        Transform to = Transform::translation(snap_.point - place.point(grip_)) * place;
        const Instance* const one = sticky();
        const auto normal = one != nullptr ? normalUnder(clip_.model.definition(one->definition).glue) : std::nullopt;
        const bool sticks = normal.has_value();
        if (sticks)
        {
            // Turned to the face, unless it is already.
            const Transform was = place * one->at;
            Transform now = was;
            if (!parallel(was.z, *normal) || dot(was.z, *normal) < 0)
            {
                now = frameOn({}, *normal);
                now.x = now.x * (length(was.x) * (was.isMirrored() ? -1 : 1));
                now.y = now.y * length(was.y);
                now.z = now.z * length(was.z);
            }
            Vec3 grip = one->at.inverse().point(grip_);
            grip.z = 0;
            now.t = snap_.point - now.vector(grip);
            to = now * one->at.inverse();
        }
        put_ = commands::insert(editor_.document, clip_, editor_.document.activeTransform().inverse() * to);
        if (one != nullptr)
            for (const Entity& e : put_)
                editor_.document.active().instances[e.id].glued = sticks;
    }

    const Instance* PlaceTool::sticky() const
    {
        const Definition& all = clip_.content;
        if (all.instances.size() != 1 || !all.mesh.empty() || !all.guides.empty() || !all.notes.empty() || !all.dimensions.empty() || !all.sections.empty())
            return nullptr;
        const Instance& one = all.instances[*all.instances.ids().begin()];
        return clip_.model.definition(one.definition).glue != Definition::Glue::None ? &one : nullptr;
    }

    std::optional<Vec3> PlaceTool::normalUnder(Definition::Glue glue)
    {
        const Vec3 look = editor_.projection().ray(pixel_).direction;
        const auto take = [&](Vec3 normal) { on_ = Plane::through(snap_.point, dot(normal, look) > 0 ? -normal : normal); };
        const auto isOn = [&](const Plane& plane) { return plane.contains(snap_.point, 10 * TOLERANCE); };
        if (const auto hit = editor_.view().faceAt(pixel_); hit && hit->isActive() && isOn(hit->plane) && sticksTo(glue, hit->plane.normal))
            take(hit->plane.normal);
        else if (!on_ || !isOn(*on_) || !snap_.isPoint())
        {
            // At the foot of a wall the mouse is as much on the floor or beside it: of the faces there the one that is seen best.
            on_.reset();
            const Mesh& mesh = editor_.document.activeContent().mesh;
            const Transform world = editor_.document.activeTransform();
            double best = 0;
            if (snap_.isPoint() || snap_.kind == Snap::Kind::Edge)
                for (const Id f : mesh.faces.ids())
                    if (const Vec3 normal = world.normal(mesh.faces[f].plane.normal); std::abs(dot(normal, look)) > best && sticksTo(glue, normal) && mesh.faces[f].plane.contains(local(snap_.point)) && mesh.faceContains(f, local(snap_.point)))
                    {
                        best = std::abs(dot(normal, look));
                        take(normal);
                    }
        }
        return on_ ? std::optional(on_->normal) : std::nullopt;
    }

    void PlaceTool::clicked()
    {
        if (!isRunning_)
            return;
        isRunning_ = false;
        isDone_ = true;
        editor_.document.select(put_); // only now: until then its own colors are seen
        editor_.document.commit();
        editor_.use(ToolKind::Move); // it is selected, and often not yet where it belongs
    }

    bool PlaceTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Escape && pressed)
        {
            editor_.use(ToolKind::Select);
            return true;
        }
        return PointTool::key(key, pressed, modifiers);
    }

    void PlaceTool::cancel()
    {
        PointTool::cancel();
        if (std::exchange(isRunning_, false))
            editor_.document.abort();
        hasSnap_ = false;
    }
}
