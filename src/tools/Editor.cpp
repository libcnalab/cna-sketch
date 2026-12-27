// SPDX-License-Identifier: MIT
#include "tools/SolidTools.hpp"
#include "tools/Editor.hpp"

#include <array>
#include <algorithm>
#include <utility>

#include "tools/MarkTools.hpp"
#include "tools/PhotoTool.hpp"
#include "tools/SolidTools.hpp"
#include "tools/TextureTool.hpp"

namespace sketch
{
    Editor::Editor() { use(ToolKind::Select); }
    Editor::~Editor() = default;

    void Editor::changed()
    {
        if (onViewChange)
            onViewChange();
    }

    void Editor::tell(const std::string& message)
    {
        if (onMessage)
            onMessage(message);
    }

    Transform Editor::axes() const
    {
        return document.path().empty() ? document.model().axes : rigid(document.activeTransform());
    }

    Mesh::Drawing Editor::drawing() const
    {
        Mesh::Drawing drawing;
        const Transform back = document.activeTransform().inverse();
        drawing.viewDirection = normalized(back.vector(camera_.forward()));
        drawing.layer = document.model().activeLayer;
        return drawing;
    }

    // ---- the view ----------------------------------------------------------------------------------

    void Editor::setCamera(const Camera& camera, bool remember)
    {
        if (remember)
            rememberView();
        flight_.reset();
        camera_ = camera;
        // Whoever looks from another place than the photograph was taken from sees only the model.
        if (camera_.aspect > 0 && !photoScene(camera_))
            camera_ = projection().withoutPhoto();
        tool_->refresh();
        changed();
    }

    void Editor::flyTo(const Camera& camera, double seconds)
    {
        flight_.reset();
        if (!onMotion || seconds <= 0)
        {
            setCamera(camera);
            return;
        }
        flight_ = Flight{projection().withoutPhoto(), camera, seconds, 0};
        onMotion();
    }

    Camera Editor::onTheWay(const Camera& from, const Camera& to, double part, Vec2 size)
    {
        if (part >= 1)
            return to;
        return between(Projection(from, size.x, size.y).withoutPhoto(), Projection(to, size.x, size.y).withoutPhoto(), part * part * (3 - 2 * part));
    }

    bool Editor::advance(double seconds)
    {
        if (flight_)
        {
            flight_->passed += seconds;
            const double part = std::clamp(flight_->passed / flight_->seconds, 0.0, 1.0);
            const Camera next = onTheWay(flight_->from, flight_->to, part, size_);
            if (part >= 1)
                flight_.reset();
            const auto flight = std::exchange(flight_, std::nullopt); // setCamera() ends a flight
            setCamera(next);
            flight_ = flight;
        }
        const bool moves = tool_->advance(seconds);
        return moves || flight_.has_value();
    }

    void Editor::resize(double width, double height)
    {
        size_ = {std::max(1.0, width), std::max(1.0, height)};
        changed();
    }

    void Editor::rememberView()
    {
        if (!viewsBefore_.empty() && viewsBefore_.back() == camera_)
            return;
        viewsBefore_.push_back(flight_ ? flight_->to : camera_);
        viewsAfter_.clear();
        if (viewsBefore_.size() > 50)
            viewsBefore_.erase(viewsBefore_.begin());
    }

    void Editor::previousView()
    {
        if (viewsBefore_.empty())
            return;
        viewsAfter_.push_back(camera_);
        const Camera camera = viewsBefore_.back();
        viewsBefore_.pop_back();
        flyTo(camera);
    }

    void Editor::nextView()
    {
        if (viewsAfter_.empty())
            return;
        viewsBefore_.push_back(camera_);
        const Camera camera = viewsAfter_.back();
        viewsAfter_.pop_back();
        flyTo(camera);
    }

    Vec3 Editor::pointAt(Vec2 pixel)
    {
        const Projection seen = projection();
        if (const auto face = view().faceAt(pixel))
            return face->point;
        const Ray ray = seen.ray(pixel);
        const Box box = document.model().bounds();
        // Beside the model: as far away as its middle, or on the ground when there is nothing.
        if (!box.isEmpty())
        {
            const double depth = seen.depth(box.center());
            if (depth > 0 || !camera_.perspective)
                return ray.at(depth / std::max(1e-6, dot(ray.direction, camera_.forward())));
        }
        if (const auto t = Plane{}.hit(ray); t && *t > 0 && *t < 1e6)
            return ray.at(*t);
        return ray.at(distance(camera_.eye, camera_.target));
    }

    Vec3 Editor::pivotAt(Vec2 pixel)
    {
        if (const auto face = view().faceAt(pixel))
            return face->point;
        const Box box = document.model().bounds();
        if (!box.isEmpty())
        {
            const auto at = projection().toPixel(box.center());
            if (at && at->x > 0 && at->y > 0 && at->x < size_.x && at->y < size_.y)
                return box.center();
        }
        return pointAt({size_.x / 2, size_.y / 2});
    }

    std::optional<std::size_t> Editor::photoScene(const Camera& camera) const
    {
        const auto& scenes = document.model().scenes;
        if (camera.aspect > 0)
            for (std::size_t i = 0; i < scenes.size(); ++i)
                if (scenes[i].photo && camera.seesLike(scenes[i].camera))
                    return i;
        return std::nullopt;
    }

    const PhotoMatch* Editor::photoOf(const Camera& camera) const
    {
        const auto scene = photoScene(camera);
        return scene ? &*document.model().scenes[*scene].photo : nullptr;
    }

    void Editor::matchPhoto(std::size_t scene, bool fresh)
    {
        const auto& scenes = document.model().scenes;
        if (scene >= scenes.size() || !scenes[scene].photo)
            return;
        tool_->cancel();
        document.select({});
        const Camera before = camera_;
        if (!camera_.seesLike(scenes[scene].camera))
            setCamera(scenes[scene].camera, true);
        use(std::make_unique<PhotoTool>(*this, scene, fresh ? std::optional(before) : std::nullopt), ToolKind::Select);
    }

    void Editor::projectPhoto()
    {
        const auto scene = photoScene(camera_);
        if (!scene)
        {
            tell("Show the scene of a photo first.");
            return;
        }
        tool_->cancel();
        std::vector<Id> faces;
        const View seen = view();
        for (const Id f : document.selected(Entity::Kind::Face))
            faces.push_back(f);
        if (faces.empty())
            for (const auto& face : shapes_.of(document.model(), document.activeContent()).faces)
            {
                // The middles of its triangles stand for all of it.
                bool visible = false;
                for (std::size_t i = 0; i + 2 < face.corners.size() && !visible; i += 3)
                    visible = seen.isVisible(document.activeTransform().point((face.corners[i] + face.corners[i + 1] + face.corners[i + 2]) * (1.0 / 3)));
                if (visible && isShown(document.model(), document.activeContent().mesh.faces[face.id]))
                    faces.push_back(face.id);
            }
        const int count = commands::projectPhoto(document, faces, Scene(document.model().scenes[*scene]));
        shapes_.sweep(document.model());
        changed();
        tell(count == 0 ? "There is no face to put the photo on. Open a group to put it on what is inside." : "The photo is on " + std::to_string(count) + (count == 1 ? " face." : " faces."));
    }

    void Editor::orbit(Vec2 from, Vec2 to, bool roll)
    {
        if (tool_->holdsView())
        {
            pan(from, to, {});
            return;
        }
        if (camera_.aspect > 0)
            camera_ = projection().withoutPhoto();
        camera_ = camera_.withThreePoints();
        Camera next = camera_;
        const Vec2 d = to - from;
        const double turn = -d.x / size_.x * 2 * std::numbers::pi, tilt = -d.y / size_.y * std::numbers::pi;
        if (roll)
        {
            next.up = Transform::rotation({}, camera_.forward(), d.x / size_.x * std::numbers::pi).vector(camera_.upward());
            setCamera(next);
            return;
        }
        const Vec3 right = camera_.right(), forward = camera_.forward(), upward = camera_.upward();
        // Over the pole the view would turn upside down.
        const double height = std::asin(std::clamp(forward.z, -1.0, 1.0));
        const double limit = std::numbers::pi / 2 - 0.0002;
        const double bounded = std::clamp(height + tilt, -limit, limit) - height;
        const Transform rotation = Transform::rotation(pivot_, Z_AXIS, turn) * Transform::rotation(pivot_, right, bounded);
        next.eye = rotation.point(camera_.eye);
        next.target = rotation.point(camera_.target);
        next.up = Z_AXIS;
        if (parallel(next.target - next.eye, Z_AXIS, 1e-5))
            next.up = rotation.vector(upward);
        setCamera(next);
    }

    void Editor::pan(Vec2 from, Vec2 to, Vec3 grabbed)
    {
        const Vec2 d = to - from;
        if (camera_.aspect > 0)
        {
            Camera next = camera_;
            next.moved = next.moved + Vec2{-d.x, d.y} * (1 / projection().photoHeight());
            setCamera(next);
            return;
        }
        const double scale = projection().pixelSize(grabbed);
        const Vec3 by = camera_.right() * (-d.x * scale) + camera_.upward() * (d.y * scale);
        Camera next = camera_;
        next.eye += by;
        next.target += by;
        setCamera(next);
    }

    void Editor::zoom(double factor, Vec2 pixel)
    {
        Camera next = camera_;
        if (camera_.aspect > 0)
        {
            // The photograph is enlarged, and the place under the mouse stays there.
            const Vec2 under = projection().toPhoto(pixel);
            next.enlarged = std::clamp(camera_.enlarged / factor, 0.1, 200.0);
            next.moved = under + (camera_.moved - under) * (camera_.enlarged / next.enlarged);
        }
        else if (camera_.perspective)
        {
            const Vec3 at = pointAt(pixel);
            Vec3 by = (at - camera_.eye) * (1 - factor);
            // Close to a face each step would be nothing; go on through it.
            const double least = 5 * (1 - factor);
            if (factor < 1 && length(by) < least)
                by = normalized(at - camera_.eye) * least;
            next.eye += by;
            const double ahead = std::max(1.0, distance(camera_.eye, camera_.target) * factor);
            next.target = next.eye + camera_.forward() * ahead;
        }
        else
        {
            const Ray before = projection().ray(pixel);
            next.height = std::clamp(camera_.height * factor, 1e-3, 1e10);
            const Ray after = Projection(next, size_.x, size_.y).ray(pixel);
            next.eye += before.origin - after.origin;
            next.target += before.origin - after.origin;
        }
        setCamera(next);
    }

    void Editor::zoomTo(const Box& box)
    {
        if (box.isEmpty())
            return;
        rememberView();
        camera_ = projection().withoutPhoto();
        const Vec3 forward = camera_.forward(), right = camera_.right(), up = camera_.upward();
        Camera next = camera_;
        const auto corners = box.corners();
        next.shift = 0;
        const double room = 1.08; // a little air around
        if (box.diagonal() < 1)
        {
            // A point has no size: ten times nearer than it is now.
            next.height = camera_.height / 10;
            next.eye = box.center() - forward * (distance(camera_.eye, box.center()) / (camera_.perspective ? 10 : 1));
        }
        else if (!camera_.perspective)
        {
            double x = 0, y = 0;
            for (const Vec3 c : corners)
            {
                x = std::max(x, std::abs(dot(c - box.center(), right)));
                y = std::max(y, std::abs(dot(c - box.center(), up)));
            }
            next.height = std::max(1.0, 2 * room * std::max(y, x * size_.y / size_.x));
            next.eye = box.center() - forward * std::max(1000.0, box.diagonal());
        }
        else
        {
            // The planes at the four sides of the view touch the box: where these meet is the eye.
            const double ty = std::tan(camera_.fieldOfView * std::numbers::pi / 360) / room, tx = ty * size_.x / size_.y;
            const auto fit = [&](Vec3 side, double t) {
                double low = std::numeric_limits<double>::infinity(), high = -low; // of side - and + depth · t
                for (const Vec3 c : corners)
                {
                    const Vec3 d = c - box.center();
                    high = std::max(high, dot(d, side) - dot(d, forward) * t);
                    low = std::min(low, dot(d, side) + dot(d, forward) * t);
                }
                return std::pair{(high + low) / 2, (high - low) / 2 / t}; // where to stand, and how far back
            };
            const auto [x, dx] = fit(right, tx);
            const auto [y, dy] = fit(up, ty);
            next.eye = box.center() + right * x + up * y - forward * std::max({dx, dy, 1.0});
        }
        next.target = next.eye + forward * std::max(1.0, dot(box.center() - next.eye, forward));
        flyTo(next);
    }

    void Editor::zoomExtents()
    {
        const Box box = document.model().bounds(Model::ROOT, true);
        zoomTo(box.isEmpty() ? Box{{-1000, -1000, 0}, {1000, 1000, 1000}} : box);
    }

    void Editor::zoomWindow(Vec2 a, Vec2 b)
    {
        const double w = std::abs(a.x - b.x), h = std::abs(a.y - b.y);
        if (w < 4 || h < 4)
            return;
        rememberView();
        const Vec2 middle = (a + b) * 0.5;
        const double factor = std::max(w / size_.x, h / size_.y);
        Camera next = camera_;
        if (camera_.aspect > 0)
        {
            next.moved = projection().toPhoto(middle);
            next.enlarged = std::clamp(camera_.enlarged / factor, 0.1, 200.0);
        }
        else if (camera_.perspective)
        {
            const Vec3 at = pointAt(middle);
            const double depth = projection().depth(at);
            const Vec3 forward = camera_.forward();
            next.eye = at - forward * (depth * factor);
            next.target = at;
            next.shift = 0;
        }
        else
        {
            const Vec3 by = projection().ray(middle).origin - camera_.eye;
            next.eye += by;
            next.target += by;
            next.height *= factor;
        }
        setCamera(next);
    }

    void Editor::setFieldOfView(double degrees)
    {
        Camera next = projection().withoutPhoto();
        next.fieldOfView = std::clamp(degrees, 1.0, 120.0);
        next.perspective = true;
        setCamera(next, true);
    }

    void Editor::setPerspective(bool perspective)
    {
        if (camera_.perspective == perspective && !camera_.twoPoint)
            return;
        if (camera_.twoPoint)
        {
            const Camera whole = camera_.withThreePoints();
            if (perspective)
            {
                setCamera(whole, true);
                return;
            }
            rememberView();
            camera_ = whole;
        }
        if (camera_.aspect > 0)
        {
            rememberView();
            camera_ = projection().withoutPhoto();
        }
        Camera next = camera_;
        const double half = std::tan(camera_.fieldOfView * std::numbers::pi / 360);
        next.perspective = perspective;
        // What is in the middle keeps its size.
        if (!perspective)
            next.height = std::max(1.0, 2 * half * std::max(1.0, projection().depth(pointAt({size_.x / 2, size_.y / 2}))));
        else
            next.eye = next.target - camera_.forward() * std::max(1.0, camera_.height / 2 / half);
        setCamera(next, true);
    }

    void Editor::setTwoPoint()
    {
        if (camera_.aspect > 0)
        {
            rememberView();
            camera_ = projection().withoutPhoto();
        }
        if (!camera_.perspective)
            setPerspective(true);
        if (const auto next = camera_.withTwoPoints())
            setCamera(*next, true);
        else
            tell("Two-point perspective needs a view that is not from straight above or below.");
    }

    void Editor::lookAt(const Plane& plane, bool atFront)
    {
        Vec3 direction = -plane.normal;
        // From the side on which the viewer is already.
        if (!atFront && dot(camera_.eye - plane.project(camera_.eye), plane.normal) < 0 && camera_.perspective)
            direction = -direction;
        const Box box = document.model().bounds(Model::ROOT, true);
        const Vec3 before = camera_.upward();
        rememberView();
        Camera next = camera_.withThreePoints();
        next.target = box.isEmpty() ? Vec3{} : box.center();
        next.eye = next.target - direction * std::max(1000.0, distance(next.eye, next.target));
        next.up = std::abs(direction.z) > 0.999 ? (std::abs(before.x) > std::abs(before.y) ? Vec3{std::copysign(1.0, before.x), 0, 0} : Vec3{0, std::copysign(1.0, before.y), 0}) : Z_AXIS;
        const Camera start = camera_;
        camera_ = next;
        zoomExtents();
        viewsBefore_.pop_back(); // the step between is nothing to return to
        const Camera end = flight_ ? flight_->to : camera_;
        camera_ = start;
        flyTo(end);
    }

    void Editor::look(StandardView view)
    {
        static constexpr std::array<Vec3, 7> from{{{0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}, {0, 0, 0}}};
        const Transform& axes = document.model().axes;
        Vec3 direction = -axes.vector(from.at(static_cast<std::size_t>(view)));
        if (view == StandardView::Iso)
        {
            // From the corner that is nearest to where the viewer is.
            const Vec3 f = axes.inverse().vector(camera_.forward());
            direction = axes.vector(normalized({f.x > 1e-9 ? 1.0 : f.x < -1e-9 ? -1.0 : 1.0, f.y > -1e-9 ? 1.0 : -1.0, -1}));
        }
        const Vec3 up = view == StandardView::Top || view == StandardView::Bottom ? axes.y : axes.z;
        rememberView();
        const Camera start = camera_;
        const Box box = document.model().bounds(Model::ROOT, true);
        const double away = std::max(1000.0, distance(camera_.eye, camera_.target));
        Camera next = camera_;
        next.twoPoint = false;
        next.shift = 0;
        next.target = box.isEmpty() ? Vec3{} : box.center();
        next.eye = next.target - direction * away;
        next.up = up;
        camera_ = next;
        zoomExtents();
        viewsBefore_.pop_back(); // the step between is nothing to return to
        const Camera end = flight_ ? flight_->to : camera_;
        camera_ = start;
        flyTo(end);
    }

    // ---- the tool ----------------------------------------------------------------------------------

    void Editor::use(ToolKind kind)
    {
        // With several solid groups selected there is nothing to click any more.
        if (const auto operation = operationOf(kind); operation && !solids::isOrdered(*operation))
            if (const auto chosen = document.selected(Entity::Kind::Instance); chosen.size() > 1)
            {
                use(ToolKind::Select);
                if (const std::string why = commands::combine(document, *operation, {chosen.begin(), chosen.end()}); !why.empty())
                    tell(why);
                changed();
                return;
            }
        use(makeTool(kind, *this), kind);
    }

    bool Editor::isOnAxes(Vec2 pixel) const
    {
        if (!document.model().style.showAxes)
            return false;
        const Projection seen = projection();
        const Ray ray = seen.ray(pixel);
        const Transform at = axes();
        return std::ranges::any_of(std::array{at.x, at.y, at.z}, [&](Vec3 axis) {
            const auto near = nearestOfLines(ray.origin, ray.direction, at.t, axis);
            if (!near || near->first <= 0)
                return false;
            const auto on = seen.toPixel(at.t + axis * near->second);
            return on && length(*on - pixel) <= 6;
        });
    }

    void Editor::useAgain()
    {
        // Not use(kind): some tools begin at once with what is selected.
        const ToolKind kind = earlier_;
        use(makeTool(kind, *this), kind);
    }

    void Editor::use(std::unique_ptr<Tool> tool, ToolKind lookingLike)
    {
        if (const ToolKind kind = baseToolKind(); kind != ToolKind::SectionPlane && kind != ToolKind::Axes && kind != ToolKind::Divide)
            earlier_ = kind;
        if (hasBase_)
        {
            tool_ = std::move(base_);
            hasBase_ = false;
        }
        if (tool_)
            tool_->cancel();
        inference_.forget();
        pick_ = {};
        retired_ = std::exchange(tool_, std::move(tool));
        kind_ = lookingLike;
        ctrlMayBeShortcut_ = false;
        if (onToolChange)
            onToolChange();
        changed();
    }

    void Editor::useTemporarily(ToolKind kind)
    {
        if (!hasBase_)
        {
            base_ = std::move(tool_);
            baseKind_ = kind_;
            hasBase_ = true;
        }
        retired_ = std::exchange(tool_, makeTool(kind, *this));
        kind_ = kind;
        if (onToolChange)
            onToolChange();
        changed();
    }

    void Editor::finishTemporary()
    {
        if (!hasBase_)
            return;
        retired_ = std::exchange(tool_, std::move(base_));
        kind_ = baseKind_;
        hasBase_ = false;
        tool_->refresh();
        if (onToolChange)
            onToolChange();
        changed();
    }

    void Editor::mouseMove(Vec2 pixel, Modifiers modifiers)
    {
        mouse_ = pixel;
        if (middle_)
        {
            if (middlePans_ || modifiers.shift)
                pan(middleAt_, pixel, middlePoint_);
            else
                orbit(middleAt_, pixel, modifiers.ctrl);
            middleAt_ = pixel;
            return;
        }
        tool_->move(pixel, modifiers);
        changed();
    }

    void Editor::mouseDown(Vec2 pixel, Modifiers modifiers)
    {
        ctrlMayBeShortcut_ = false;
        markSelection(true);
        mouse_ = pixel;
        pivot_ = pivotAt(pixel);
        flight_.reset();
        if (const auto picked = std::exchange(pick_, {}))
        {
            tell({}); // what was asked for is done
            swallowUp_ = true;
            picked(pixel);
            changed();
            return;
        }
        tool_->down(pixel, modifiers);
        if (onMotion)
            onMotion(); // the first advance() finds out whether anything moves
        changed();
    }

    void Editor::mouseUp(Vec2 pixel, Modifiers modifiers)
    {
        mouse_ = pixel;
        if (!std::exchange(swallowUp_, false))
            tool_->up(pixel, modifiers);
        changed();
    }

    void Editor::multiClick(Vec2 pixel, int clicks, Modifiers modifiers)
    {
        tool_->multiClick(pixel, clicks, modifiers);
        changed();
    }

    void Editor::middleDown(Vec2 pixel, Modifiers modifiers, int clicks)
    {
        rememberView();
        if (clicks == 2)
        {
            middle_ = false;
            centerOn(pixel);
            return;
        }
        middle_ = true;
        middlePans_ = modifiers.shift;
        middleAt_ = pixel;
        middlePoint_ = pointAt(pixel);
        pivot_ = pivotAt(pixel);
    }

    void Editor::middleUp(Vec2 pixel)
    {
        middle_ = false;
        mouse_ = pixel;
        changed();
    }

    void Editor::wheel(double notches, Vec2 pixel) { zoom(std::pow(0.9, std::clamp(habits.wheelTurned ? -notches : notches, -10.0, 10.0)), pixel); }

    bool Editor::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Ctrl)
            ctrlMayBeShortcut_ = pressed;
        if (key == Key::Escape && pressed && isPicking())
        {
            stopPicking();
            return true;
        }
        const bool used = tool_->key(key, pressed, modifiers);
        changed();
        return used;
    }

    void Editor::shortcut()
    {
        // To the tools Ctrl is a switch, so a second press takes the first one back.
        if (std::exchange(ctrlMayBeShortcut_, false))
            (void)key(Key::Ctrl, true, {.ctrl = true});
        ctrlMayBeShortcut_ = false;
    }

    bool Editor::enter(const std::string& text)
    {
        const bool understood = tool_->enter(text);
        changed();
        return understood;
    }

    Overlay Editor::overlay() const
    {
        Overlay overlay;
        if (hasBase_)
            base_->draw(overlay);
        overlay.tip.reset();
        tool_->draw(overlay);
        if (surroundings.componentAxes)
        {
            const Definition& open = document.activeContent();
            for (const Id i : open.instances.ids())
            {
                const Instance& instance = open.instances[i];
                const Definition& content = document.model().definition(instance.definition);
                if (content.kind != Definition::Kind::Component || instance.hidden || !document.model().isLayerVisible(instance.layer))
                    continue;
                const Transform at = placeOf(instance, content, document.activeTransform(), camera());
                drawAxes(overlay, {normalized(at.x), normalized(at.y), normalized(at.z), at.t}, 40 * projection().pixelSize(at.t));
            }
        }
        if (shownAxes)
            drawAxes(overlay, *shownAxes, 90 * projection().pixelSize(shownAxes->t));
        return overlay;
    }

    // ---- commands ----------------------------------------------------------------------------------

    void Editor::undo()
    {
        // While something is being drawn, that is what the user wants to have back.
        if (tool_->isBusy() || document.isRunning())
            tool_->cancel();
        else
            document.undo();
        shapes_.sweep(document.model());
        if (tool_->holdsView())
            tool_->refresh();
        changed();
    }

    void Editor::redo()
    {
        tool_->cancel();
        document.redo();
        shapes_.sweep(document.model());
        if (tool_->holdsView())
            tool_->refresh();
        changed();
    }

    void Editor::selectAll()
    {
        const Definition& d = document.activeContent();
        const Model& model = document.model();
        Selection all;
        for (const Id e : d.mesh.edges.ids())
            if (isShown(model, d.mesh.edges[e]))
                all.insert({Entity::Kind::Edge, e});
        for (const Id f : d.mesh.faces.ids())
            if (isShown(model, d.mesh.faces[f]))
                all.insert({Entity::Kind::Face, f});
        for (const Id i : d.instances.ids())
            if ((!d.instances[i].hidden || model.style.showHidden) && model.isLayerVisible(d.instances[i].layer))
                all.insert({Entity::Kind::Instance, i});
        for (const Id g : d.guides.ids())
            if (isShown(model, d.guides[g]))
                all.insert({Entity::Kind::Guide, g});
        for (const Id n : d.notes.ids())
            if (isShown(model, d.notes[n]))
                all.insert({Entity::Kind::Note, n});
        for (const Id n : d.dimensions.ids())
            if (isShown(model, d.dimensions[n]))
                all.insert({Entity::Kind::Dimension, n});
        for (const Id s : d.sections.ids())
            if (isShown(model, d.sections[s]))
                all.insert({Entity::Kind::Section, s});
        document.select(std::move(all));
        changed();
    }

    void Editor::writeAgain(const Entity& entity)
    {
        const bool note = entity.kind == Entity::Kind::Note;
        if (!writeText || (!note && entity.kind != Entity::Kind::Dimension) || !document.exists(entity))
            return;
        const Definition& d = document.activeContent();
        const Transform world = document.activeTransform();
        const auto box = note ? labelOf(d.notes[entity.id], world, projection(), document.model().notation) : labelOf(d.dimensions[entity.id], world, projection(), document.model());
        writeText(box ? box->at : mouse(), note ? d.notes[entity.id].text : d.dimensions[entity.id].text, note, [this, entity, note](const std::optional<std::string>& written) {
            if (!written)
                return;
            const std::string& text = *written;
            if (!document.exists(entity) || (note ? document.activeContent().notes[entity.id].text : document.activeContent().dimensions[entity.id].text) == text)
                return;
            tool().cancel();
            document.begin("Edit Text");
            (note ? document.active().notes[entity.id].text : document.active().dimensions[entity.id].text) = text;
            document.commit();
            changed();
        });
    }

    void Editor::setLeader(Note::Leader leader)
    {
        tool().cancel();
        const Projection seen = projection();
        const Transform world = document.activeTransform();
        commands::change(document, "Leader", [&](Model&) {
            for (const Id n : document.selected(Entity::Kind::Note))
            {
                Note& note = document.active().notes[n];
                const auto end = textEndOf(note, world, seen);
                const auto from = seen.toPixel(world.point(note.anchor)), to = end ? seen.toPixel(*end) : std::nullopt;
                if (note.onScreen || !from || !to)
                    continue;
                if (leader == Note::Leader::View)
                    note.beside = *to - *from;
                note.offset = world.inverse().point(*end) - note.anchor;
                note.leader = leader;
            }
        });
        changed();
    }

    void Editor::selectNone()
    {
        document.clearSelection();
        changed();
    }

    void Editor::eraseEntities(const Selection& entities, const std::string& name)
    {
        std::vector<Id> edges, faces;
        document.begin(name);
        Definition& d = document.active();
        for (const Entity& entity : entities)
            switch (entity.kind)
            {
            case Entity::Kind::Edge: edges.push_back(entity.id); break;
            case Entity::Kind::Face: faces.push_back(entity.id); break;
            case Entity::Kind::Instance:
                if (d.instances.has(entity.id) && !d.instances[entity.id].locked)
                    d.instances.remove(entity.id);
                break;
            case Entity::Kind::Guide: d.guides.remove(entity.id); break;
            case Entity::Kind::Note: d.notes.remove(entity.id); break;
            case Entity::Kind::Dimension: d.dimensions.remove(entity.id); break;
            case Entity::Kind::Section: d.sections.remove(entity.id); break;
            }
        d.mesh.erase(edges, faces);
        document.commit();
        changed();
    }

    void Editor::deleteSelection()
    {
        tool_->cancel();
        if (!document.selection().empty())
            eraseEntities(document.selection(), "Delete");
    }

    // ---- clipboard ---------------------------------------------------------------------------------

    void Editor::copySelection()
    {
        if (!document.selection().empty())
            clip_ = commands::copy(document);
    }

    void Editor::cutSelection()
    {
        if (document.selection().empty())
            return;
        copySelection();
        tool_->cancel();
        eraseEntities(document.selection(), "Cut");
    }

    void Editor::paste()
    {
        if (!clip_.empty())
            place(clip_, "Paste");
    }

    void Editor::pasteInPlace()
    {
        if (clip_.empty())
            return;
        use(ToolKind::Select);
        commands::pasteInPlace(document, clip_);
        changed();
    }

    void Editor::choosePaint(Id material, const std::optional<commands::TextureSample>& sample)
    {
        paint = material;
        newPaint.reset();
        paintSample = sample;
        if (onToolChange)
            onToolChange(); // the panel shows the material
    }

    void Editor::choosePaint(commands::NewMaterial material)
    {
        paint = NONE;
        paintSample.reset();
        newPaint = std::move(material);
        if (onToolChange)
            onToolChange();
    }

    void Editor::pick(const std::string& message, std::function<void(Vec2)> done)
    {
        pick_ = std::move(done);
        tell(message);
        changed();
    }

    void Editor::stopPicking()
    {
        pick_ = {};
        tell({});
        changed();
    }

    std::optional<commands::Side> Editor::sideAt(Vec2 pixel)
    {
        const auto hit = view().faceAt(pixel);
        if (!hit || !hit->isActive())
            return std::nullopt;
        return commands::Side{hit->face, dot(hit->plane.normal, projection().ray(pixel).direction) > 0};
    }

    std::optional<Editor::Shown> Editor::materialAt(Vec2 pixel)
    {
        const View now = view();
        if (const auto hit = now.faceAt(pixel))
        {
            const FaceLook& look = document.model().definition(hit->place.definition).mesh.faces[hit->face].look;
            const bool back = dot(hit->plane.normal, projection().ray(pixel).direction) > 0;
            const Id own = back ? look.back : look.front;
            Shown shown{own != NONE ? own : hit->place.material, std::nullopt};
            if (const auto& placement = back ? look.backPlacement : look.frontPlacement; placement && own != NONE)
                shown.sample = commands::TextureSample{*placement, document.model().definition(hit->place.definition).mesh.faces[hit->face].plane, hit->place.world, back};
            return shown;
        }
        if (const auto entity = now.pick(pixel); entity && entity->kind == Entity::Kind::Edge)
            return Shown{document.activeContent().mesh.edges[entity->id].material, std::nullopt};
        return std::nullopt;
    }

    void Editor::positionTexture(commands::Side side)
    {
        if (commands::texturedMaterial(document, side) == NONE)
            return;
        document.select({}); // its dots would lie over the texture
        use(std::make_unique<TextureTool>(*this, side), ToolKind::Select);
    }

    void Editor::place(Id definition)
    {
        if (!document.model().definitions.has(definition) || document.model().isWithin(document.activeDefinition(), definition))
        {
            tell("A component cannot be put into itself.");
            return;
        }
        commands::Clip clip;
        clip.model = document.model();
        Instance instance;
        instance.definition = definition;
        instance.at = standing(document.model().definition(definition).glue);
        clip.content.instances.add(instance);
        clip.grip = Vec3{};
        place(std::move(clip), "Place Component");
    }

    void Editor::placePicture(const std::string& fileName, const Bytes& file, bool asTexture) { use(std::make_unique<PictureTool>(*this, fileName, file, asTexture), ToolKind::Move); }
    void Editor::place(commands::Clip clip, const std::string& name) { use(std::make_unique<PlaceTool>(*this, std::move(clip), name), ToolKind::Move); }
}
