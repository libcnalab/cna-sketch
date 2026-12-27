// SPDX-License-Identifier: MIT
#include "tools/SandboxTools.hpp"

#include <cmath>
#include <numbers>

#include "core/Offset.hpp"
#include "tools/Editor.hpp"

namespace sketch
{
    namespace
    {
        constexpr const char* IN_A_GROUP = "This ground is in a group. Double-click the group with the Select tool to work in it.";
    }

    // ---- From Scratch ------------------------------------------------------------------------------

    void GridTool::prepare(Inference::Request& request) const
    {
        if (!corner_)
            return;
        // The ground is level, so everything is brought to the height of the first corner.
        request.plane = Plane::through(*corner_, Z_AXIS);
        request.planeOnly = true;
        if (side_ && !request.lock)
            request.lock = Lock{Lock::Kind::Line, *side_, across_, colors::BLACK, ""};
    }

    void GridTool::moved()
    {
        if (!corner_)
            return;
        const auto rounded = [this](double v) { return std::round(v / editor_.sandbox.step) * editor_.sandbox.step; };
        if (!side_)
        {
            const Vec3 way = snap_.point - *corner_;
            if (length(way) > TOLERANCE)
                along_ = normalized(way);
            now_ = rounded(length(way));
        }
        else
            now_ = rounded(dot(snap_.point - *side_, across_));
    }

    void GridTool::take(double length)
    {
        if (std::abs(length) < editor_.sandbox.step / 2)
            return;
        if (!side_)
        {
            length_ = length;
            side_ = *corner_ + along_ * length;
            across_ = cross(Z_AXIS, along_);
            now_ = 0;
            return;
        }
        const Transform at{along_, across_, Z_AXIS, *corner_};
        const Id made = commands::makeGrid(editor_.document, at, length_, length, editor_.sandbox.step);
        corner_.reset();
        side_.reset();
        now_ = 0;
        if (made == NONE)
            editor_.tell("These would be too many squares. Type a larger spacing first.");
    }

    void GridTool::clicked()
    {
        if (!corner_)
        {
            corner_ = snap_.point;
            along_ = X_AXIS;
            now_ = 0;
        }
        else
            take(now_);
    }

    bool GridTool::enter(const std::string& text)
    {
        const auto value = parseLength(text, editor_.units());
        if (!value || *value <= TOLERANCE)
            return false;
        if (!corner_)
        {
            editor_.sandbox.step = *value;
            return true;
        }
        if (*value < editor_.sandbox.step / 2)
            return false;
        take(std::round(*value / editor_.sandbox.step) * editor_.sandbox.step * (now_ < 0 ? -1 : 1));
        return true;
    }

    void GridTool::cancel()
    {
        PointTool::cancel();
        corner_.reset();
        side_.reset();
        now_ = 0;
    }

    std::string GridTool::status() const
    {
        return !corner_ ? "Type the size of the squares, then click the first corner of the ground." : !side_ ? "Click the end of the first side or type its length." : "Click the end of the other side or type its length.";
    }
    std::string GridTool::measure() const { return formatLength(!corner_ ? editor_.sandbox.step : std::abs(now_), editor_.units()); }

    void GridTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (!corner_)
            return;
        const double first = side_ ? length_ : now_;
        const Vec3 across = side_ ? across_ : cross(Z_AXIS, along_);
        const double second = side_ ? now_ : 0;
        const int nx = static_cast<int>(std::lround(std::abs(first) / editor_.sandbox.step)), ny = static_cast<int>(std::lround(std::abs(second) / editor_.sandbox.step));
        // Of very many squares not every line.
        const int sx = 1 + nx / 100, sy = 1 + ny / 100;
        for (int i = 0; i <= nx; i += sx)
        {
            const Vec3 p = *corner_ + along_ * (i * editor_.sandbox.step);
            overlay.lines.push_back(ny == 0 ? Overlay::Line{p - across * (editor_.sandbox.step / 6), p + across * (editor_.sandbox.step / 6), colors::BLACK, 1, false} : Overlay::Line{p, p + across * second, colors::BLACK, 1, false});
        }
        overlay.lines.push_back({*corner_, *corner_ + along_ * first, colors::BLACK, 1.5, false});
        for (int i = 1; i <= ny; i += sy)
        {
            const Vec3 p = *corner_ + across * (i * editor_.sandbox.step * (second < 0 ? -1 : 1));
            overlay.lines.push_back({p, p + along_ * first, colors::BLACK, 1, false});
        }
    }

    // ---- up and down -------------------------------------------------------------------------------

    void LiftTool::prepare(Inference::Request& request) const
    {
        // The ground is full of corners behind the mouse, whose heights nobody means.
        request.edges = false;
        if (from_)
            request.lock = Lock{Lock::Kind::Line, *from_, Z_AXIS, colors::BLUE, ""};
    }

    void LiftTool::beforeSnap()
    {
        if (from_)
            editor_.document.restart();
    }

    void LiftTool::moved()
    {
        if (!from_)
            return;
        by_ = length(pixel_ - pressed_) < 3 && !hasMoved_ ? 0 : rounded((snap_.point - *from_).z);
        hasMoved_ = hasMoved_ || length(pixel_ - pressed_) >= 3;
        applied_ = apply();
    }

    void LiftTool::clicked()
    {
        if (from_)
        {
            finish();
            return;
        }
        by_ = 0;
        hasMoved_ = applied_ = false;
        from_ = take();
        if (from_)
            applied_ = apply();
    }

    void LiftTool::finish()
    {
        if (applied_)
            editor_.document.commit();
        else
            editor_.document.abort();
        from_.reset();
        applied_ = false;
    }

    bool LiftTool::finishAt(double by)
    {
        editor_.document.restart();
        by_ = by;
        applied_ = apply();
        const bool done = applied_;
        finish();
        return done;
    }

    void LiftTool::cancel()
    {
        PointTool::cancel();
        if (from_)
            editor_.document.abort();
        from_.reset();
        by_ = 0;
    }

    // ---- Smoove ------------------------------------------------------------------------------------

    std::optional<Vec3> SmooveTool::take()
    {
        if (snap_.kind != Snap::Kind::Face || snap_.face == NONE)
        {
            if (snap_.kind == Snap::Kind::Face)
                editor_.tell(IN_A_GROUP);
            return std::nullopt;
        }
        along_ = selected();
        editor_.document.begin("Smoove");
        if (along_.empty())
        {
            editor_.document.clearSelection();
            along_ = {{snap_.point, snap_.point}};
        }
        return snap_.point;
    }

    terrain::Lines SmooveTool::selected() const
    {
        terrain::Lines lines;
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const Transform world = editor_.document.activeTransform();
        std::set<Id> edges;
        for (const Entity& e : editor_.document.selection())
            if (e.kind == Entity::Kind::Edge && mesh.edges.has(e.id))
                edges.insert(e.id);
            else if (e.kind == Entity::Kind::Face && mesh.faces.has(e.id))
                for (const Id side : mesh.faceEdges(e.id))
                    edges.insert(side);
        for (const Id e : edges)
        {
            const auto [a, b] = mesh.ends(e);
            lines.emplace_back(world.point(a), world.point(b));
        }
        return lines;
    }

    bool SmooveTool::apply()
    {
        bool done = false;
        commands::onGround(editor_.document, {}, [&](Mesh& mesh) { done = terrain::smoove(mesh, along_, editor_.sandbox.radius, by_); });
        return done;
    }

    bool SmooveTool::enter(const std::string& text)
    {
        std::string_view digits = text;
        const bool down = digits.starts_with('-');
        if (down)
            digits.remove_prefix(1);
        const auto value = parseLength(std::string(digits), editor_.units());
        if (!value || *value <= TOLERANCE)
            return false;
        if (isBusy())
            return finishAt(down || by_ < 0 ? -*value : *value);
        if (down)
            return false;
        editor_.sandbox.radius = *value;
        return true;
    }

    std::string SmooveTool::status() const { return isBusy() ? "Move up or down and click, or type how far." : editor_.document.selection().empty() ? "Type the radius, then click the middle of what is raised or lowered." : "Type the radius, then click the ground: it is raised or lowered along what is selected."; }
    std::string SmooveTool::measure() const { return formatLength(isBusy() ? by_ : editor_.sandbox.radius, editor_.units()); }

    void SmooveTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        const bool over = snap_.kind == Snap::Kind::Face && snap_.face != NONE;
        if (!isBusy() && !over)
            return;
        terrain::Lines along = isBusy() ? along_ : selected();
        if (along.empty())
            along = {{snap_.point, snap_.point}};
        if (along.size() == 1 && along[0].first == along[0].second)
        {
            std::vector<Vec3> circle;
            for (int i = 0; i < 48; ++i)
                circle.push_back(along[0].first + Vec3{std::cos(i * std::numbers::pi / 24), std::sin(i * std::numbers::pi / 24), 0} * editor_.sandbox.radius);
            overlay.add(circle, true, colors::RED, 1.5);
        }
        if (isBusy())
            return;
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const Transform world = editor_.document.activeTransform();
        for (const Id v : mesh.vertices.ids())
            if (const Vec3 p = world.point(mesh.position(v)); overlay.dots.size() < 1500 && terrain::awayFrom(along, p) < editor_.sandbox.radius)
                overlay.dots.push_back({p, colors::ORANGE, Overlay::Dot::Shape::Square, 5});
    }

    // ---- Add Detail --------------------------------------------------------------------------------

    std::optional<Vec3> AddDetailTool::take()
    {
        if (snap_.kind != Snap::Kind::Face || snap_.face == NONE)
        {
            if (snap_.kind == Snap::Kind::Face)
                editor_.tell(IN_A_GROUP);
            return std::nullopt;
        }
        const std::set<Id> chosen = editor_.document.selected(Entity::Kind::Face);
        if (chosen.contains(snap_.face))
        {
            editor_.document.clearSelection();
            commands::change(editor_.document, "Add Detail", [&](Model&) { (void)terrain::refine(editor_.document.mesh(), chosen); });
            return std::nullopt;
        }
        face_ = snap_.face;
        at_ = local(snap_.point);
        if (!editor_.document.activeContent().mesh.faceContains(face_, at_, false))
        {
            editor_.tell("Click within a face, not on its border.");
            return std::nullopt;
        }
        editor_.document.begin("Add Detail");
        editor_.document.clearSelection();
        return snap_.point;
    }

    bool AddDetailTool::apply()
    {
        const Id made = terrain::addPoint(editor_.document.mesh(), face_, at_);
        if (made == NONE)
            return false;
        if (std::abs(by_) > TOLERANCE)
            {
            const Vec3 up = local(*from_ + Z_AXIS * by_) - local(*from_);
            editor_.document.mesh().moveVertices({{made, at_ + up}});
        }
        return true;
    }

    bool AddDetailTool::enter(const std::string& text)
    {
        std::string_view digits = text;
        const bool down = digits.starts_with('-');
        if (down)
            digits.remove_prefix(1);
        const auto value = parseLength(std::string(digits), editor_.units());
        return isBusy() && value && finishAt(down || by_ < 0 ? -*value : *value);
    }

    std::string AddDetailTool::status() const
    {
        if (isBusy())
            return "Move up or down and click, or type how far.";
        return !editor_.document.selected(Entity::Kind::Face).empty() ? "Click one of the selected faces to divide all of them into four." : "Click a face to put a point onto it, or select faces first to divide them.";
    }
    std::string AddDetailTool::measure() const { return isBusy() ? formatLength(by_, editor_.units()) : ""; }

    void AddDetailTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        const Mesh& mesh = editor_.document.activeContent().mesh;
        if (isBusy() || snap_.kind != Snap::Kind::Face || snap_.face == NONE || !mesh.faces.has(snap_.face) || editor_.document.isSelected({Entity::Kind::Face, snap_.face}))
            return;
        const Transform world = editor_.document.activeTransform();
        const auto corners = mesh.triangles(snap_.face);
        for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
            if (const Plane plane = Plane::through(corners[i], cross(corners[i + 1] - corners[i], corners[i + 2] - corners[i])); plane.contains(local(snap_.point)))
            {
                const Vec3 p = local(snap_.point);
                bool inside = true;
                for (std::size_t k = 0; k < 3; ++k)
                    inside = inside && dot(cross(corners[i + (k + 1) % 3] - corners[i + k], p - corners[i + k]), plane.normal) >= 0;
                for (std::size_t k = 0; inside && k < 3; ++k)
                    overlay.lines.push_back({world.point(corners[i + k]), snap_.point, colors::BLUE, 1.5, false});
            }
    }

    // ---- Stamp -------------------------------------------------------------------------------------

    StampTool::StampTool(Editor& editor) : LiftTool(editor) { prepareFootprint(); }

    void StampTool::prepareFootprint()
    {
        const auto faces = commands::facesOf(editor_.document, editor_.document.selection());
        footprint_ = terrain::footprintOf(faces);
        Box box;
        for (const auto& face : faces)
        {
            box.add(face.box.low);
            box.add(face.box.high);
        }
        bottom_ = box.isEmpty() ? 0 : box.low.z;
    }

    std::optional<Vec3> StampTool::take()
    {
        const auto hit = editor_.view().pick(pixel_);
        if (footprint_.empty())
        {
            if (!hit || (hit->kind != Entity::Kind::Instance && hit->kind != Entity::Kind::Face))
                return std::nullopt;
            editor_.document.select({*hit});
            prepareFootprint();
            if (footprint_.empty())
                editor_.tell("This has no area seen from above.");
            return std::nullopt;
        }
        if (!hit || (hit->kind != Entity::Kind::Instance && hit->kind != Entity::Kind::Face) || editor_.document.isSelected(*hit))
            return std::nullopt;
        ground_ = {hit->kind == Entity::Kind::Instance ? hit->id : NONE};
        if (ground_.instance != NONE && editor_.document.activeContent().instances[ground_.instance].locked)
        {
            editor_.tell("This group is locked.");
            return std::nullopt;
        }
        // Tried out, so that the user is told at once where it does not go.
        editor_.document.begin("Stamp");
        by_ = 0;
        from_ = snap_.point;
        if (!apply())
        {
            editor_.document.abort();
            from_.reset();
            editor_.tell(why_);
            return std::nullopt;
        }
        editor_.document.restart();
        return snap_.point;
    }

    bool StampTool::apply()
    {
        why_.clear();
        commands::onGround(editor_.document, ground_, [&](Mesh& mesh) { why_ = terrain::stamp(mesh, footprint_, from_->z + by_, editor_.sandbox.around); });
        return why_.empty();
    }

    bool StampTool::enter(const std::string& text)
    {
        std::string_view digits = text;
        const bool below = digits.starts_with('-');
        if (below)
            digits.remove_prefix(1);
        const auto value = parseLength(std::string(digits), editor_.units());
        if (!value)
            return false;
        if (isBusy())
            return finishAt((below ? -*value : *value) - from_->z);
        if (below || *value < 1)
            return false;
        editor_.sandbox.around = *value;
        return true;
    }

    bool StampTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Escape && pressed && !isBusy() && !footprint_.empty())
        {
            footprint_.clear();
            editor_.document.select({});
            return true;
        }
        return LiftTool::key(key, pressed, modifiers);
    }

    void StampTool::cancel() { LiftTool::cancel(); }

    std::string StampTool::status() const
    {
        return isBusy() ? "Move up or down and click, or type the height at which the ground is flat." : footprint_.empty() ? "Click what stands on the ground." : "Click the ground. Type how far around it the ground may change. Esc = something else.";
    }
    std::string StampTool::measure() const { return formatLength(isBusy() ? from_->z + by_ : editor_.sandbox.around, editor_.units()); }

    void StampTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        const double z = isBusy() ? from_->z + by_ : bottom_;
        for (const auto& outline : footprint_)
        {
            const auto path = [&](const std::vector<Vec2>& points) {
                std::vector<Vec3> all;
                for (const Vec2 p : points)
                    all.push_back({p.x, p.y, z});
                return all;
            };
            overlay.add(path(outline), true, colors::RED, 2);
            if (!isBusy())
                for (const auto& wide : offsetPath(outline, true, editor_.sandbox.around))
                    overlay.add(path(wide.points), true, colors::RED, 1.5);
        }
    }

    // ---- Drape -------------------------------------------------------------------------------------

    DrapeTool::DrapeTool(Editor& editor) : Tool(editor), lines_(commands::linesOf(editor.document, editor.document.selection())) {}

    void DrapeTool::find(Vec2 pixel, Modifiers)
    {
        pixel_ = pixel;
        under_ = editor_.view().pick(pixel);
        if (under_ && (under_->kind != Entity::Kind::Instance && under_->kind != Entity::Kind::Face && (isBusy() || under_->kind != Entity::Kind::Edge)))
            under_.reset();
        if (under_ && isBusy() && editor_.document.isSelected(*under_))
            under_.reset();
    }

    void DrapeTool::down(Vec2 pixel, Modifiers modifiers)
    {
        find(pixel, modifiers);
        if (!under_)
        {
            if (const auto same = editor_.view().pick(pixel); isBusy() && same && editor_.document.isSelected(*same))
                editor_.tell("This is what is to be drawn. Click the ground for it, or press Esc to choose something else.");
            return;
        }
        if (!isBusy())
        {
            editor_.document.select({*under_});
            lines_ = commands::linesOf(editor_.document, editor_.document.selection());
            return;
        }
        const commands::Ground ground{under_->kind == Entity::Kind::Instance ? under_->id : NONE};
        if (ground.instance != NONE && editor_.document.activeContent().instances[ground.instance].locked)
        {
            editor_.tell("This group is locked.");
            return;
        }
        std::size_t count = 0;
        editor_.document.begin("Drape");
        commands::onGround(editor_.document, ground, [&](Mesh& mesh) { count = terrain::drape(mesh, lines_); });
        if (count == 0)
        {
            editor_.document.abort();
            editor_.tell("Nothing of it is over or under this ground.");
            return;
        }
        editor_.document.commit();
        lines_.clear();
        under_.reset();
        editor_.document.select({});
    }

    bool DrapeTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || key != Key::Escape || !isBusy())
            return false;
        lines_.clear();
        editor_.document.select({});
        return true;
    }

    std::string DrapeTool::status() const { return isBusy() ? "Click the ground onto which it is drawn. Esc = something else." : "Click what is drawn onto the ground, or select it first."; }

    void DrapeTool::draw(Overlay& overlay) const
    {
        for (const auto& [a, b] : lines_)
            overlay.lines.push_back({a, b, colors::BLUE, 2, false});
        if (under_)
            overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, isBusy() ? "Ground" : "Lines"};
    }

    // ---- Flip Edge ---------------------------------------------------------------------------------

    void FlipEdgeTool::move(Vec2 pixel, Modifiers)
    {
        pixel_ = pixel;
        edge_ = NONE;
        const auto hit = editor_.view().activeFaceAt(pixel);
        if (!hit)
            return;
        // One of the face under the mouse, so that it is not behind anything.
        const Mesh& mesh = editor_.document.activeContent().mesh;
        const Transform world = editor_.document.activeTransform();
        const Projection projection = editor_.projection();
        double best = 12;
        for (const Id e : mesh.faceEdges(hit->face))
        {
            const auto [p, q] = mesh.ends(e);
            const auto a = projection.toPixel(world.point(p)), b = projection.toPixel(world.point(q));
            if (!a || !b || mesh.edges[e].faces.size() != 2)
                continue;
            const Vec2 way = *b - *a;
            const double t = std::clamp(dot(pixel - *a, way) / std::max(dot(way, way), 1e-9), 0.0, 1.0);
            if (const double away = length(*a + way * t - pixel); away < best)
            {
                best = away;
                edge_ = e;
            }
        }
    }

    void FlipEdgeTool::down(Vec2 pixel, Modifiers modifiers)
    {
        move(pixel, modifiers);
        if (edge_ == NONE)
        {
            if (const auto hit = editor_.view().faceAt(pixel); hit && !hit->isActive())
                editor_.tell(IN_A_GROUP);
            return;
        }
        editor_.document.begin("Flip Edge");
        if (terrain::flip(editor_.document.mesh(), edge_) == NONE)
        {
            editor_.document.abort();
            editor_.tell("This edge cannot go the other way: it has to lie between two triangles that form a convex shape.");
        }
        else
            editor_.document.commit();
        move(pixel, modifiers);
    }

    void FlipEdgeTool::draw(Overlay& overlay) const
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        if (edge_ == NONE || !mesh.edges.has(edge_))
            return;
        const auto [a, b] = mesh.ends(edge_);
        overlay.lines.push_back({editor_.toWorld(a), editor_.toWorld(b), colors::BLUE, 3, false});
    }
}
