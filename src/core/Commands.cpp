// SPDX-License-Identifier: MIT
#include "core/Commands.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

#include "core/Edit.hpp"
#include "core/Image.hpp"
#include "core/Import.hpp"
#include "core/Openings.hpp"
#include "core/Solids.hpp"

namespace sketch::commands
{
    namespace
    {
        void addTo(Definition& to, const Definition& from, const Selection& entities)
        {
            std::set<Id> edges, faces;
            for (const Entity& e : entities)
                switch (e.kind)
                {
                case Entity::Kind::Edge: edges.insert(e.id); break;
                case Entity::Kind::Face: faces.insert(e.id); break;
                case Entity::Kind::Instance: to.instances.add(from.instances[e.id]); break;
                case Entity::Kind::Guide: to.guides.add(from.guides[e.id]); break;
                case Entity::Kind::Note: to.notes.add(from.notes[e.id]); break;
                case Entity::Kind::Dimension: to.dimensions.add(from.dimensions[e.id]); break;
                case Entity::Kind::Section:
                    to.sections.add(from.sections[e.id]);
                    break;
                }
            if (!edges.empty() || !faces.empty())
                to.mesh = from.mesh.extract(edges, faces);
        }

        /// Moves everything in a definition that is not in the open group.
        void moveContent(Definition& d, const Transform& by)
        {
            d.mesh.transform(by);
            for (const Id i : d.instances.ids())
                d.instances[i].at = by * d.instances[i].at;
            for (const Id g : d.guides.ids())
            {
                d.guides[g].point = by.point(d.guides[g].point);
                if (d.guides[g].isLine())
                    d.guides[g].direction = normalized(by.vector(d.guides[g].direction));
                if (d.guides[g].from)
                    d.guides[g].from = by.point(*d.guides[g].from);
            }
            for (const Id n : d.notes.ids())
            {
                d.notes[n].anchor = by.point(d.notes[n].anchor);
                d.notes[n].offset = by.vector(d.notes[n].offset);
            }
            for (const Id n : d.dimensions.ids())
            {
                Dimension& one = d.dimensions[n];
                one.a = by.point(one.a);
                one.b = by.point(one.b);
                one.offset = by.vector(one.offset);
            }
            for (const Id s : d.sections.ids())
            {
                Section& one = d.sections[s];
                one.plane = by.plane(one.plane);
                one.center = by.point(one.center);
                one.size *= std::cbrt(std::abs(by.determinant()));
            }
        }

        /// Puts a definition's content into the open group and joins it to what is there.
        Selection pour(Definition& into, const Definition& content, const Transform& at)
        {
            Definition moved = content;
            const Mesh mesh = moved.mesh;
            moved.mesh = {};
            moveContent(moved, at);
            Selection all;
            if (!mesh.empty())
                all = selectionOf(into.mesh.insert(mesh, at));
            for (const Id i : moved.instances.ids())
                all.insert({Entity::Kind::Instance, into.instances.add(moved.instances[i])});
            for (const Id i : moved.guides.ids())
                all.insert({Entity::Kind::Guide, into.guides.add(moved.guides[i])});
            for (const Id i : moved.notes.ids())
                all.insert({Entity::Kind::Note, into.notes.add(moved.notes[i])});
            for (const Id i : moved.dimensions.ids())
                all.insert({Entity::Kind::Dimension, into.dimensions.add(moved.dimensions[i])});
            for (const Id i : moved.sections.ids())
            {
                Section section = moved.sections[i];
                section.active = false; // there is one in a group at most
                all.insert({Entity::Kind::Section, into.sections.add(std::move(section))});
            }
            return all;
        }

        void run(Document& document, const char* name, const std::function<void()>& change)
        {
            document.begin(name);
            try
            {
                change();
            }
            catch (...)
            {
                document.abort();
                throw;
            }
            document.commit();
        }

        /// Everything in every definition that refers to a material or a layer.
        template <typename OnLook, typename OnEdge, typename OnInstance>
        void everywhere(Document& document, OnLook onLook, OnEdge onEdge, OnInstance onInstance)
        {
            for (const Id id : document.model().definitions.ids().list())
            {
                Definition& d = document.edit(id);
                for (const Id f : d.mesh.faces.ids())
                    onLook(d.mesh.faces[f].look);
                for (const Id e : d.mesh.edges.ids())
                    onEdge(d.mesh.edges[e]);
                for (const Id i : d.instances.ids())
                    onInstance(d.instances[i]);
            }
        }
    }

    // ---- groups and components ---------------------------------------------------------------------

    namespace
    {
        /// The face on which most of the selection lies, without being a part of it.
        Id faceBehind(const Mesh& mesh, const Selection& selection)
        {
            std::set<Id> corners;
            const auto add = [&](Id edge) { corners.insert({mesh.edges[edge].a, mesh.edges[edge].b}); };
            for (const Entity& e : selection)
                if (e.kind == Entity::Kind::Edge)
                    add(e.id);
                else if (e.kind == Entity::Kind::Face)
                    std::ranges::for_each(mesh.faceEdges(e.id), add);
            Id best = NONE;
            std::size_t most = 2; // a line is not enough
            for (const Id f : mesh.faces.ids())
            {
                if (selection.contains({Entity::Kind::Face, f}))
                    continue;
                const auto count = static_cast<std::size_t>(std::ranges::count_if(corners, [&](Id v) { return mesh.faces[f].plane.contains(mesh.position(v)) && mesh.faceContains(f, mesh.position(v)); }));
                if (count > most)
                {
                    most = count;
                    best = f;
                }
            }
            return best;
        }

        /// Closes the holes of a face that only the selection bounds: the component opens them from now on.
        void closeHoles(Mesh& mesh, Id face, const Selection& selection)
        {
            std::set<Id> chosen;
            for (const Entity& e : selection)
                if (e.kind == Entity::Kind::Edge)
                    chosen.insert(e.id);
                else if (e.kind == Entity::Kind::Face && mesh.faces.has(e.id))
                    for (const Id side : mesh.faceEdges(e.id))
                        chosen.insert(side);
            Face whole = mesh.faces[face];
            const auto gone = std::erase_if(whole.holes, [&](const Loop& hole) { return std::ranges::all_of(mesh.loopEdges(hole), [&](Id e) { return chosen.contains(e); }); });
            if (gone == 0)
                return;
            mesh.removeFace(face);
            (void)mesh.addFace(whole.outer, whole.holes, whole.look);
        }
    }

    namespace
    {
        struct Placed
        {
            Transform frame; ///< in the open group
            Id host = NONE;  ///< the face to which it sticks
        };
        /// Where the axes of the selection go when it becomes a group or component.
        Placed placeOfNew(const Document& document, const NewComponent& wanted)
        {
            const Selection& selection = document.selection();
            const Mesh& mesh = document.activeContent().mesh;
            Placed placed;
            if (wanted.glue != Definition::Glue::None)
            {
                placed.host = faceBehind(mesh, selection);
                if (placed.host != NONE && !sticksTo(wanted.glue, document.activeTransform().normal(mesh.faces[placed.host].plane.normal)))
                    placed.host = NONE;
            }
            if (wanted.axes)
            {
                placed.frame = rigid(document.activeTransform().inverse() * *wanted.axes);
                // Only what has its red and green axes on the face sticks to it.
                if (placed.host != NONE)
                    if (const Plane& plane = mesh.faces[placed.host].plane; !plane.contains(placed.frame.t) || dot(plane.normal, placed.frame.z) < 1 - 1e-9)
                        placed.host = NONE;
                return placed;
            }
            const Box box = boundsOf(document, selection);
            if (placed.host != NONE)
            {
                const Plane plane = mesh.faces[placed.host].plane;
                placed.frame = frameOn(plane.project(box.center()), plane.normal);
                const Box on = boundsOf(document, selection, placed.frame);
                placed.frame.t = placed.frame.point({on.low.x, on.low.y, 0});
                return placed;
            }
            // The origin is the corner that is nearest to the axes' beginning, below, as things stand on the ground.
            // It lies along the axes of the model.
            Transform turn = document.path().empty() && !wanted.facesCamera ? document.model().axes : Transform{};
            turn.t = {};
            placed.frame = wanted.facesCamera ? Transform::translation({box.center().x, box.center().y, box.low.z}) : turn * Transform::translation(boundsOf(document, selection, turn).low);
            if (wanted.glue != Definition::Glue::None)
                placed.frame = placed.frame * standing(wanted.glue);
            return placed;
        }

        Id make(Document& document, Definition::Kind kind, const NewComponent& wanted)
        {
            const Selection selection = document.selection();
            if (selection.empty() || isLocked(document) || boundsOf(document, selection).isEmpty())
                return NONE;
            Id made = NONE;
            run(document, kind == Definition::Kind::Group ? "Make Group" : "Make Component", [&] {
                Definition& d = document.active();
                Definition content;
                content.kind = kind;
                content.name = kind == Definition::Kind::Group ? "Group" : document.model().freeDefinitionName(wanted.name.empty() ? "Component" : wanted.name);
                content.description = wanted.description;
                content.glue = wanted.glue;
                content.cutsOpening = wanted.cutsOpening && wanted.glue != Definition::Glue::None;
                content.facesCamera = wanted.facesCamera && wanted.glue == Definition::Glue::None;
                content.shadowsFaceSun = wanted.shadowsFaceSun;
                addTo(content, d, selection);
                const auto [frame, host] = placeOfNew(document, wanted);
                moveContent(content, frame.inverse());
                if (!wanted.replaces)
                {
                    document.change().definitions.add(std::make_shared<const Definition>(std::move(content)));
                    return;
                }
                for (const Entity& e : selection)
                    switch (e.kind)
                    {
                    case Entity::Kind::Instance: d.instances.remove(e.id); break;
                    case Entity::Kind::Guide: d.guides.remove(e.id); break;
                    case Entity::Kind::Note: d.notes.remove(e.id); break;
                    case Entity::Kind::Dimension: d.dimensions.remove(e.id); break;
                    case Entity::Kind::Section: d.sections.remove(e.id); break;
                    case Entity::Kind::Face: d.mesh.removeFace(e.id); break;
                    case Entity::Kind::Edge: break;
                    }
                if (host != NONE && content.cutsOpening)
                    closeHoles(d.mesh, host, selection);
                for (const Entity& e : selection) // an edge stays where a face outside still needs it
                    if (e.kind == Entity::Kind::Edge && d.mesh.edges.has(e.id) && d.mesh.edges[e.id].faces.empty())
                        d.mesh.removeEdge(e.id);
                Instance instance;
                instance.definition = document.change().definitions.add(std::make_shared<const Definition>(std::move(content)));
                instance.at = frame;
                instance.glued = host != NONE;
                instance.layer = document.model().activeLayer;
                made = document.active().instances.add(instance);
                document.select({{Entity::Kind::Instance, made}});
            });
            return made;
        }
    }

    Id makeInstance(Document& document, Definition::Kind kind, const std::string& name, const std::string& description, bool facesCamera, Definition::Glue glue, bool cutsOpening, bool shadowsFaceSun)
    {
        return make(document, kind, {.name = name, .description = description, .facesCamera = facesCamera, .shadowsFaceSun = shadowsFaceSun, .glue = glue, .cutsOpening = cutsOpening});
    }

    NewComponent suggestComponent(const Document& document)
    {
        NewComponent wanted;
        wanted.name = document.model().freeDefinitionName("Component");
        const Selection& selection = document.selection();
        const Mesh& mesh = document.activeContent().mesh;
        std::set<Id> edges, corners;
        for (const Entity& e : selection)
            if (e.kind == Entity::Kind::Edge)
                edges.insert(e.id);
            else if (e.kind == Entity::Kind::Face)
                std::ranges::for_each(mesh.faceEdges(e.id), [&](Id edge) { edges.insert(edge); });
        for (const Id e : edges)
            corners.insert({mesh.edges[e].a, mesh.edges[e].b});
        if (const Id host = faceBehind(mesh, selection); host != NONE)
        {
            const auto border = mesh.loopEdges(mesh.faces[host].outer);
            if (std::ranges::none_of(border, [&](Id e) { return edges.contains(e); }))
            {
                wanted.glue = Definition::Glue::Any;
                wanted.cutsOpening = true;
                return wanted;
            }
        }
        for (const Id e : mesh.edges.ids())
            if (!edges.contains(e) && (corners.contains(mesh.edges[e].a) || corners.contains(mesh.edges[e].b)))
                wanted.replaces = false;
        for (const Id e : edges)
            for (const Id f : mesh.edges[e].faces)
                if (!selection.contains({Entity::Kind::Face, f}))
                    wanted.replaces = false;
        return wanted;
    }

    Transform axesOfNew(const Document& document, const NewComponent& wanted) { return rigid(document.activeTransform() * placeOfNew(document, wanted).frame); }

    Id makeComponent(Document& document, const NewComponent& wanted) { return make(document, Definition::Kind::Component, wanted); }

    void setGluing(Document& document, Definition::Glue glue, bool cutsOpening, Id definition)
    {
        const bool cuts = cutsOpening && glue != Definition::Glue::None;
        if (const Definition& now = document.model().definition(definition); now.glue == glue && now.cutsOpening == cuts)
            return;
        run(document, "Edit Component", [&] {
            Definition& d = document.edit(definition);
            const bool fresh = d.glue == Definition::Glue::None;
            d.glue = glue;
            d.cutsOpening = cuts;
            if (glue != Definition::Glue::None)
                d.facesCamera = false;
            if (!fresh || glue == Definition::Glue::None)
                return;
            for (const Id around : document.model().definitions.ids().list())
            {
                const Definition& one = document.model().definition(around);
                std::vector<Id> lying;
                for (const Id i : one.instances.ids())
                    if (one.instances[i].definition == definition && faceUnder(document.model(), one, one.instances[i]) != NONE)
                        lying.push_back(i);
                if (!lying.empty())
                    for (Definition& edited = document.edit(around); const Id i : lying)
                        edited.instances[i].glued = true;
            }
        });
    }

    namespace
    {
        std::vector<Id> gluable(const Document& document, bool glued)
        {
            std::vector<Id> some;
            const Definition& d = document.activeContent();
            for (const Id i : document.selected(Entity::Kind::Instance))
                if (const Instance& one = d.instances[i];
                    one.glued == !glued && !one.locked && document.model().definition(one.definition).glue != Definition::Glue::None && faceUnder(document.model(), d, one) != NONE)
                    some.push_back(i);
            return some;
        }
    }

    bool canUnglue(const Document& document) { return !gluable(document, false).empty(); }
    bool canGlue(const Document& document) { return !gluable(document, true).empty(); }
    void setGlued(Document& document, bool glued)
    {
        if (const auto some = gluable(document, glued); !some.empty())
            run(document, glued ? "Glue" : "Unglue", [&] {
                for (const Id i : some)
                    document.active().instances[i].glued = glued;
            });
    }

    bool canExplode(const Document& document)
    {
        const auto& instances = document.activeContent().instances;
        return std::ranges::any_of(document.selected(Entity::Kind::Instance), [&](Id i) { return instances.has(i) && !instances[i].locked; });
    }

    namespace
    {
        /// Where a component has opened a face, the face keeps the opening: what the edges of the component have cut out of it goes.
        void keepOpen(Mesh& mesh, const Mesh& component, const Transform& at, const std::vector<std::vector<Vec3>>& outline)
        {
            const Transform back = at.inverse();
            const Plane plane = Plane::through(at.t, at.normal(Z_AXIS));
            for (const Id f : mesh.faces.ids().list())
            {
                const Face& face = mesh.faces[f];
                if (!face.plane.coincides(plane, at.t))
                    continue;
                const PlaneFrame frame(face.plane);
                const auto flat = [&](const Loop& loop) {
                    std::vector<Vec2> all;
                    for (const Vec3 p : mesh.points(loop))
                        all.push_back(frame.to2D(p));
                    return all;
                };
                std::vector<std::vector<Vec2>> holes;
                for (const Loop& hole : face.holes)
                    holes.push_back(flat(hole));
                const auto inner = pointInside(flat(face.outer), holes);
                if (!inner)
                    continue;
                const Vec3 p = back.point(frame.to3D(*inner));
                const auto around = [&](const std::vector<Vec3>& loop) {
                    std::vector<Vec2> all;
                    for (const Vec3 q : loop)
                        all.push_back({q.x, q.y});
                    return isInside(all, {p.x, p.y});
                };
                const auto own = [&](Id g) { return component.faces[g].plane.contains(p) && component.faceContains(g, p); };
                if (std::ranges::any_of(outline, around) && std::ranges::none_of(component.faces.ids().list(), own))
                    mesh.removeFace(f);
            }
        }
    }

    void explode(Document& document)
    {
        if (!canExplode(document))
            return;
        run(document, "Explode", [&] {
            Selection all = document.selection();
            for (const Id i : document.selected(Entity::Kind::Instance))
            {
                Definition& d = document.active();
                const Instance instance = d.instances[i];
                if (instance.locked)
                    continue;
                Definition content = document.model().definition(instance.definition);
                // Where the component is still used elsewhere, the groups in it stay there and new ones come here.
                Importer(document.change(), document.model()).adopt(content);
                if (content.isPicture)
                    for (const Id e : content.mesh.edges.ids())
                        content.mesh.edges[e].hidden = false; // now it is a face like others
                // What had the colour of the group keeps it.
                if (instance.material != NONE)
                {
                    for (const Id f : content.mesh.faces.ids())
                        for (Id* const m : {&content.mesh.faces[f].look.front, &content.mesh.faces[f].look.back})
                            *m = *m == NONE ? instance.material : *m;
                    for (const Id n : content.instances.ids())
                        if (content.instances[n].material == NONE)
                            content.instances[n].material = instance.material;
                }
                const bool opens = content.cutsOpening && hostOf(document.model(), d, instance) != NONE;
                const auto outline = opens ? outlineOf(document.model(), instance.definition) : std::vector<std::vector<Vec3>>{};
                d.instances.remove(i);
                all.erase({Entity::Kind::Instance, i});
                all.merge(pour(d, content, instance.at));
                if (opens)
                    keepOpen(d.mesh, content.mesh, instance.at, outline);
            }
            std::erase_if(all, [&](const Entity& e) { return !document.exists(e); });
            document.select(std::move(all));
        });
    }

    std::string regroup(Document& document, const std::vector<Id>& what, const std::vector<Id>& into)
    {
        struct Place
        {
            Id definition = Model::ROOT;
            Transform world;
            bool locked = false;
        };
        const Model& model = document.model();
        // Nothing if there is no such place any more.
        const auto placeOf = [&model](const std::vector<Id>& path) -> std::optional<Place> {
            Place at;
            for (const Id i : path)
            {
                const auto& all = model.definition(at.definition).instances;
                if (!all.has(i))
                    return std::nullopt;
                at.world = at.world * all[i].at;
                at.locked = at.locked || all[i].locked;
                at.definition = all[i].definition;
            }
            return at;
        };
        if (what.empty())
            return "The model itself cannot be put anywhere.";
        const std::vector<Id> around(what.begin(), what.end() - 1);
        const auto from = placeOf(around), to = placeOf(into);
        if (!from || !to || !model.definition(from->definition).instances.has(what.back()))
            return "It is not there any more.";
        Instance moved = model.definition(from->definition).instances[what.back()];
        if (from->definition == to->definition)
            return around == into ? "It is there already." : "Both are copies of the same component.";
        if (from->locked || to->locked || moved.locked)
            return "What is locked cannot be changed.";
        if (model.isWithin(to->definition, moved.definition))
            return "Nothing can contain itself.";
        if (std::abs(to->world.determinant()) < 1e-12)
            return "That group is flat.";
        if (document.model().definition(to->definition).isPicture)
            return "A picture holds nothing else.";
        moved.at = to->world.inverse() * from->world * moved.at;
        moved.glued = false;
        Id made = NONE;
        run(document, "Move into Group", [&] {
            document.edit(from->definition).instances.remove(what.back());
            made = document.edit(to->definition).instances.add(moved);
        });
        document.closeAll();
        for (const Id i : into)
            document.open(i);
        document.select({{Entity::Kind::Instance, made}});
        return {};
    }

    void makeUnique(Document& document)
    {
        std::vector<Id> shared;
        for (const Id i : document.selected(Entity::Kind::Instance))
            if (document.model().uses(document.activeContent().instances[i].definition) > 1)
                shared.push_back(i);
        if (shared.empty())
            return;
        run(document, "Make Unique", [&] {
            std::map<Id, Id> made; // several of one kind stay of one kind
            for (const Id i : shared)
            {
                Instance& instance = document.active().instances[i];
                const auto [at, fresh] = made.try_emplace(instance.definition, NONE);
                if (fresh)
                {
                    Definition copy = document.model().definition(instance.definition);
                    Importer(document.change(), document.model()).adopt(copy);
                    if (copy.kind == Definition::Kind::Component)
                        copy.name = document.model().freeDefinitionName(copy.name);
                    at->second = document.change().definitions.add(std::make_shared<const Definition>(std::move(copy)));
                }
                document.active().instances[i].definition = at->second;
            }
        });
    }

    void setLocked(Document& document, bool locked)
    {
        std::vector<Id> some;
        for (const Id i : document.selected(Entity::Kind::Instance))
            if (document.activeContent().instances[i].locked != locked)
                some.push_back(i);
        if (!some.empty())
            run(document, locked ? "Lock" : "Unlock", [&] {
                for (const Id i : some)
                    document.active().instances[i].locked = locked;
            });
    }

    bool canMakeUnique(const Document& document)
    {
        return std::ranges::any_of(document.selected(Entity::Kind::Instance), [&](Id i) { return document.model().uses(document.activeContent().instances[i].definition) > 1; });
    }

    namespace
    {
        /// Its content is measured from elsewhere, and all that is made of it stays where it is.
        void measureFrom(Document& document, Id definition, const Transform& to)
        {
            Definition& d = document.edit(definition);
            moveContent(d, to.inverse());
            for (const Id around : document.model().definitions.ids().list())
            {
                const auto& instances = document.model().definition(around).instances;
                std::vector<Id> some;
                for (const Id i : instances.ids())
                    if (instances[i].definition == definition)
                        some.push_back(i);
                if (!some.empty())
                    for (Definition& edited = document.edit(around); const Id i : some)
                        edited.instances[i].at = edited.instances[i].at * to;
            }
        }
    }

    void changeAxes(Document& document, Id definition, const Transform& to)
    {
        if (!to.isIdentity() && definition != Model::ROOT)
            run(document, "Change Axes", [&] { measureFrom(document, definition, to); });
    }

    bool canScaleDefinition(const Document& document) { return document.selected(Entity::Kind::Instance).size() == 1 && canResetScale(document); }

    void scaleDefinition(Document& document)
    {
        if (!canScaleDefinition(document))
            return;
        const Instance one = document.activeContent().instances[*document.selected(Entity::Kind::Instance).begin()];
        const Vec3 back{1 / length(one.at.x), 1 / length(one.at.y), 1 / length(one.at.z)};
        run(document, "Scale Definition", [&] { measureFrom(document, one.definition, Transform::scaling({}, back)); });
    }

    void setAxes(Document& document, const Transform& axes, Id instance)
    {
        if (instance == NONE && document.path().empty())
        {
            if (!(document.model().axes == axes))
                run(document, "Place Axes", [&] { document.change().axes = axes; });
            return;
        }
        const Definition& active = document.activeContent();
        if (instance != NONE && !active.instances.has(instance))
            return;
        const Transform at = instance == NONE ? document.activeTransform() : document.activeTransform() * active.instances[instance].at;
        Transform to = rigid(at.inverse() * axes);
        to.z = cross(to.x, to.y); // what is mirrored stays so
        changeAxes(document, instance == NONE ? document.activeDefinition() : active.instances[instance].definition, to);
    }

    void changeWriting(Document& document, const std::function<void(OwnWriting&)>& change)
    {
        const auto notes = document.selected(Entity::Kind::Note), dimensions = document.selected(Entity::Kind::Dimension);
        if (!notes.empty() || !dimensions.empty())
            run(document, "Look of Texts", [&] {
                for (const Id n : notes)
                    change(document.active().notes[n].own);
                for (const Id n : dimensions)
                    change(document.active().dimensions[n].own);
            });
    }

    void setEnds(Document& document, std::optional<Notation::End> end)
    {
        const auto notes = document.selected(Entity::Kind::Note), dimensions = document.selected(Entity::Kind::Dimension);
        if (!notes.empty() || !dimensions.empty())
            run(document, "Ends of Lines", [&] {
                for (const Id n : notes)
                    document.active().notes[n].end = end;
                for (const Id n : dimensions)
                    document.active().dimensions[n].end = end;
            });
    }

    void setPlace(Document& document, std::optional<Notation::Place> place)
    {
        if (const auto dimensions = document.selected(Entity::Kind::Dimension); !dimensions.empty())
            run(document, "Place of Numbers", [&] {
                for (const Id n : dimensions)
                    document.active().dimensions[n].place = place;
            });
    }

    void renameInstance(Document& document, Id instance, const std::string& name)
    {
        const auto& all = document.activeContent().instances;
        if (all.has(instance) && all[instance].name != name)
            run(document, "Rename", [&] { document.active().instances[instance].name = name; });
    }

    void rename(Document& document, Id definition, const std::string& name, const std::string& description)
    {
        const Definition& d = document.model().definition(definition);
        if (name.empty() || (d.name == name && d.description == description))
            return;
        run(document, "Rename", [&] {
            const std::string free = document.model().definition(definition).name == name ? name : document.model().freeDefinitionName(name);
            Definition& mine = document.edit(definition);
            mine.name = free;
            mine.description = description;
        });
    }

    // ---- clipboard ---------------------------------------------------------------------------------

    Clip copy(const Document& document)
    {
        Clip clip;
        clip.model = document.model();
        addTo(clip.content, document.activeContent(), document.selection());
        clip.place = document.activeTransform();
        clip.box = boundsOf(document, document.selection());
        return clip;
    }

    Clip clipOf(const Model& model, const std::string& name)
    {
        Clip clip;
        clip.model = model;
        Definition whole = model.root();
        whole.kind = Definition::Kind::Component;
        whole.name = name;
        Instance instance;
        instance.definition = clip.model.definitions.add(std::make_shared<const Definition>(std::move(whole)));
        instance.at = standing(clip.model.definition(instance.definition).glue);
        clip.content.instances.add(instance);
        if (const Box inner = model.bounds(); !inner.isEmpty())
            for (const Vec3 corner : inner.corners())
                clip.box.add(instance.at.point(corner));
        // What was made to be put somewhere has its origin where it stands; what was drawn far from it has not.
        Box around = clip.box;
        const Vec3 room = clip.box.isEmpty() ? Vec3{} : Vec3{1, 1, 1} * (clip.box.diagonal() * 0.1);
        around.low -= room;
        around.high += room;
        if (!clip.box.isEmpty() && around.low.x <= 0 && around.low.y <= 0 && around.low.z <= 0 && around.high.x >= 0 && around.high.y >= 0 && around.high.z >= 0)
            clip.grip = Vec3{};
        return clip;
    }

    Selection insert(Document& document, const Clip& clip, const Transform& at)
    {
        Importer importer(document.change(), clip.model);
        Definition content = clip.content;
        importer.adopt(content);
        forEachHiding(content, [](Hiding& hidden) { hidden.scenes = 0; }); // what is new is seen in all scenes
        // What would contain itself cannot be put there.
        const Id open = document.activeDefinition();
        for (const Id i : content.instances.ids().list())
            if (document.model().isWithin(open, content.instances[i].definition))
                content.instances.remove(i);
        return pour(document.active(), content, at);
    }

    void pasteInPlace(Document& document, const Clip& clip)
    {
        if (!clip.empty())
            run(document, "Paste", [&] { document.select(insert(document, clip, document.activeTransform().inverse() * clip.place)); });
    }

    // ---- the selection -----------------------------------------------------------------------------

    std::string selectionName(const Document& document)
    {
        const Selection& selection = document.selection();
        if (selection.empty())
            return "No Selection";
        const Definition& content = document.activeContent();
        const Model& model = document.model();
        const std::string count = std::to_string(selection.size()), number = selection.size() == 1 ? "" : count + " ", several = selection.size() == 1 ? "" : "s";
        const Entity::Kind kind = selection.begin()->kind;
        if (std::ranges::any_of(selection, [&](const Entity& e) { return e.kind != kind; }))
            return count + " Entities";
        switch (kind)
        {
        case Entity::Kind::Edge:
        {
            const Id curve = content.mesh.edges[selection.begin()->id].curve;
            static constexpr const char* names[] = {"Curve", "Arc", "Circle", "Polygon"};
            if (selection.size() > 1 && content.mesh.curves.has(curve) && std::ranges::all_of(selection, [&](const Entity& e) { return content.mesh.edges[e.id].curve == curve; }))
                return names[static_cast<int>(content.mesh.curves[curve].kind)];
            return number + "Edge" + several;
        }
        case Entity::Kind::Face: return number + "Face" + several;
        case Entity::Kind::Guide: return number + "Guide" + several;
        case Entity::Kind::Note: return number + "Text" + several;
        case Entity::Kind::Dimension: return number + "Dimension" + several;
        case Entity::Kind::Section: return number + "Section Plane" + several;
        case Entity::Kind::Instance: break;
        }
        std::set<Id> definitions;
        for (const Entity& e : selection)
            definitions.insert(content.instances[e.id].definition);
        const auto all = [&](auto is) { return std::ranges::all_of(definitions, [&](Id d) { return is(model.definition(d)); }); };
        if (all([](const Definition& d) { return d.isPicture; }))
            return number + "Picture" + several;
        const bool groups = all([](const Definition& d) { return !d.isPicture && d.kind == Definition::Kind::Group; });
        if (!groups && !all([](const Definition& d) { return !d.isPicture && d.kind == Definition::Kind::Component; }))
            return count + " Entities";
        std::string name = number + (all([](const Definition& d) { return d.mesh.isSolid(); }) ? "Solid " : "") + (groups ? "Group" : "Component") + several;
        if (definitions.size() == 1)
            name += " (" + std::to_string(model.uses(*definitions.begin())) + " in the model)";
        return name;
    }

    bool isLocked(const Document& document)
    {
        const auto& instances = document.activeContent().instances;
        return std::ranges::any_of(document.selected(Entity::Kind::Instance), [&](Id i) { return instances.has(i) && instances[i].locked; });
    }

    void setHidden(Document& document, bool hidden)
    {
        Selection selection = document.selection();
        if (hidden)
            std::erase_if(selection, [&](const Entity& e) { return e.kind == Entity::Kind::Instance && document.activeContent().instances[e.id].locked; });
        if (selection.empty())
            return;
        run(document, hidden ? "Hide" : "Unhide", [&] {
            Definition& d = document.active();
            for (const Entity& e : selection)
                if (e.kind == Entity::Kind::Edge)
                    d.mesh.edges[e.id].hidden = hidden;
                else if (e.kind == Entity::Kind::Face)
                    d.mesh.faces[e.id].look.hidden = hidden;
                else if (e.kind == Entity::Kind::Instance)
                    d.instances[e.id].hidden = hidden;
                else if (e.kind == Entity::Kind::Guide)
                    d.guides[e.id].hidden = hidden;
                else if (e.kind == Entity::Kind::Note)
                    d.notes[e.id].hidden = hidden;
                else if (e.kind == Entity::Kind::Dimension)
                    d.dimensions[e.id].hidden = hidden;
                else if (e.kind == Entity::Kind::Section)
                    d.sections[e.id].hidden = hidden;
            if (hidden)
                document.select({});
        });
    }

    namespace
    {
        void setShadows(Document& document, const char* name, bool FaceLook::*ofFace, bool Instance::*ofInstance, bool on)
        {
            const auto faces = document.selected(Entity::Kind::Face), instances = document.selected(Entity::Kind::Instance);
            if (faces.empty() && instances.empty())
                return;
            run(document, name, [&] {
                Definition& d = document.active();
                for (const Id f : faces)
                    d.mesh.faces[f].look.*ofFace = on;
                for (const Id i : instances)
                    d.instances[i].*ofInstance = on;
            });
        }
    }

    void setCastsShadows(Document& document, bool casts) { setShadows(document, "Cast Shadows", &FaceLook::castsShadows, &Instance::castsShadows, casts); }
    void setReceivesShadows(Document& document, bool receives) { setShadows(document, "Receive Shadows", &FaceLook::receivesShadows, &Instance::receivesShadows, receives); }

    void showAll(Document& document)
    {
        run(document, "Unhide All", [&] {
            Definition& d = document.active();
            for (const Id e : d.mesh.edges.ids())
                d.mesh.edges[e].hidden = false;
            for (const Id f : d.mesh.faces.ids())
                d.mesh.faces[f].look.hidden = false;
            for (const Id i : d.instances.ids())
                d.instances[i].hidden = false;
            const auto show = [](auto& all) {
                for (const Id id : all.ids())
                    all[id].hidden = false;
            };
            show(d.guides);
            show(d.notes);
            show(d.dimensions);
            show(d.sections);
        });
    }

    void activateSection(Document& document, Id section)
    {
        const auto& sections = document.activeContent().sections;
        const bool same = std::ranges::all_of(sections.ids().list(), [&](Id s) { return sections[s].active == (s == section); });
        if (!same)
            run(document, section == NONE ? "Deactivate Section" : "Activate Section", [&] {
                Definition& d = document.active();
                for (const Id s : d.sections.ids())
                    d.sections[s].active = s == section;
            });
    }

    void reverseSections(Document& document)
    {
        const auto chosen = document.selected(Entity::Kind::Section);
        if (!chosen.empty())
            run(document, "Reverse Section", [&] {
                for (const Id s : chosen)
                    document.active().sections[s].plane = document.active().sections[s].plane.flipped();
            });
    }

    void deleteGuides(Document& document)
    {
        std::vector<Id> having;
        for (const Id id : document.model().definitions.ids())
            if (!document.model().definition(id).guides.empty())
                having.push_back(id);
        if (!having.empty())
            run(document, "Delete Guides", [&] {
                for (const Id id : having)
                    document.edit(id).guides.clear();
            });
    }

    void reverseFaces(Document& document)
    {
        const auto faces = document.selected(Entity::Kind::Face);
        if (!faces.empty())
            run(document, "Reverse Faces", [&] {
                for (const Id f : faces)
                    document.mesh().reverse(f);
            });
    }

    void orientFaces(Document& document)
    {
        const auto faces = document.selected(Entity::Kind::Face);
        if (!faces.empty())
            run(document, "Orient Faces", [&] { document.mesh().orientLike(*faces.begin()); });
    }

    void flip(Document& document, int axis, const Transform& axes)
    {
        const Selection selection = document.selection();
        const Transform inGroup = document.activeTransform().inverse() * axes;
        const Transform frame{normalized(inGroup.x), normalized(inGroup.y), normalized(inGroup.z), {}};
        const Box box = boundsOf(document, selection, frame);
        if (box.isEmpty())
            return;
        run(document, "Flip", [&] {
            transformEntities(document, selection, Transform::scaling(frame.point(box.center()), {axis == 0 ? -1.0 : 1.0, axis == 1 ? -1.0 : 1.0, axis == 2 ? -1.0 : 1.0}, {frame.x, frame.y, frame.z}));
            document.select(settle(document, selection));
        });
    }

    void soften(Document& document, double radians, bool smooth, bool coplanar)
    {
        std::set<Id> edges = document.selected(Entity::Kind::Edge);
        for (const Id f : document.selected(Entity::Kind::Face))
            for (const Id e : document.activeContent().mesh.faceEdges(f))
                edges.insert(e);
        // Of groups and components everything that is in them.
        std::set<Id> inside;
        const std::function<void(Id)> enter = [&](Id d) {
            if (inside.insert(d).second)
                for (const Definition& in = document.model().definition(d); const Id i : in.instances.ids())
                    if (!in.instances[i].locked)
                        enter(in.instances[i].definition);
        };
        for (const Id i : document.selected(Entity::Kind::Instance))
            if (const Instance& one = document.activeContent().instances[i]; !one.locked)
                enter(one.definition);
        if (edges.empty() && inside.empty())
            return;
        const auto bend = [&](Mesh& mesh, const auto& some) {
            for (const Id e : some)
            {
                Edge& edge = mesh.edges[e];
                if (edge.faces.size() != 2)
                    continue;
                const double angle = std::acos(std::clamp(dot(mesh.faces[edge.faces[0]].plane.normal, mesh.faces[edge.faces[1]].plane.normal), -1.0, 1.0));
                const bool flat = angle < 1e-4;
                const bool chosen = angle <= radians + 1e-9 && (!flat || coplanar);
                edge.soft = chosen;
                edge.smooth = chosen && smooth;
            }
        };
        run(document, "Soften Edges", [&] {
            if (!edges.empty())
                bend(document.mesh(), edges);
            for (const Id d : inside)
                if (!document.model().definition(d).mesh.edges.empty())
                {
                    Mesh& mesh = document.edit(d).mesh;
                    bend(mesh, mesh.edges.ids().list());
                }
        });
    }

    // ---- materials ---------------------------------------------------------------------------------

    namespace
    {
        /// Keeps a picture under a name that nothing else has; the same picture is there once.
        std::string addTexture(Model& model, const std::string& name, const Bytes& picture)
        {
            for (const auto& [known, bytes] : model.textures)
                if (*bytes == picture)
                    return known;
            std::string free = name.empty() ? "texture" : name;
            const auto dot = free.find_last_of('.');
            const std::string stem = free.substr(0, dot), extension = dot == std::string::npos ? "" : free.substr(dot);
            for (int n = 2; model.textures.contains(free); ++n)
                free = stem + "-" + std::to_string(n) + extension;
            model.textures[free] = std::make_shared<const Bytes>(picture);
            return free;
        }
    }

    namespace
    {
        Id add(Model& model, Material material, const Bytes& picture)
        {
            material.name = model.freeMaterialName(material.name.empty() ? "Material" : material.name);
            if (!picture.empty())
                material.texture = addTexture(model, material.texture, picture);
            return model.materials.add(std::move(material));
        }
        /// How a texture that was taken from one face lies on another.
        Placement placementOn(const TextureSample& sample, const Face& face, const Transform& place, bool back)
        {
            if (!sample.placement.projected)
                return sample.placement;
            // Along the normal of the first onto its plane, and there it is known.
            const Plane screen = sample.place.plane(sample.plane);
            const Transform into = sample.place.inverse();
            const PlaneFrame from(face.plane), to(sample.plane);
            const auto thrown = [&](Vec2 p) { return onPlane(to, into.point(screen.project(place.point(from.to3D(p))))); };
            const Placement one = sample.placement.after({thrown({0, 0}), thrown({1000, 0}), thrown({0, 1000})});
            return sample.back == back ? one : one.mirrored();
        }
        void give(Definition& d, const Transform& place, const Selection& entities, Id material, bool back, const std::optional<TextureSample>& sample)
        {
            for (const Entity& e : entities)
                if (e.kind == Entity::Kind::Face && d.mesh.faces.has(e.id))
                {
                    FaceLook& look = d.mesh.faces[e.id].look;
                    // Where a texture lies is a matter of that texture.
                    if (Id& now = back ? look.back : look.front; now != material || sample)
                    {
                        now = material;
                        (back ? look.backPlacement : look.frontPlacement) = sample ? std::optional(placementOn(*sample, d.mesh.faces[e.id], place, back)) : std::nullopt;
                    }
                }
                else if (e.kind == Entity::Kind::Edge && d.mesh.edges.has(e.id))
                    d.mesh.edges[e.id].material = material;
                else if (e.kind == Entity::Kind::Instance && d.instances.has(e.id) && !d.instances[e.id].locked)
                    d.instances[e.id].material = material;
        }
    }

    Id addMaterial(Document& document, Material material, const Bytes& picture)
    {
        Id made = NONE;
        run(document, "Create Material", [&] { made = add(document.change(), std::move(material), picture); });
        return made;
    }

    void changeMaterial(Document& document, Id material, const Material& to, const std::optional<Bytes>& picture)
    {
        if (!document.model().materials.has(material) || (document.model().materials[material] == to && !picture))
            return;
        run(document, "Edit Material", [&] {
            Model& model = document.change();
            Material changed = to;
            if (changed.name != model.materials[material].name)
                changed.name = model.freeMaterialName(changed.name.empty() ? "Material" : changed.name);
            if (picture)
                changed.texture = picture->empty() ? "" : addTexture(model, to.texture, *picture);
            changed.width = std::clamp(changed.width, 0.01, 1e7);
            changed.height = std::clamp(changed.height, 0.01, 1e7);
            model.materials[material] = std::move(changed);
        });
    }

    void removeMaterial(Document& document, Id material)
    {
        if (!document.model().materials.has(material))
            return;
        run(document, "Delete Material", [&] {
            const auto drop = [&](Id& m) { m = m == material ? NONE : m; };
            everywhere(
                document,
                [&](FaceLook& look) {
                    drop(look.front);
                    drop(look.back);
                },
                [&](Edge& edge) { drop(edge.material); }, [&](Instance& instance) { drop(instance.material); });
            document.change().materials.remove(material);
        });
    }

    void paint(Document& document, const Selection& entities, Id material, bool back, const std::optional<TextureSample>& sample)
    {
        if (!entities.empty())
            run(document, "Paint", [&] { give(document.active(), document.activeTransform(), entities, material, back, sample); });
    }

    Id paint(Document& document, const Selection& entities, const NewMaterial& material, bool back, const std::optional<TextureSample>& sample)
    {
        Id made = NONE;
        run(document, "Paint", [&] {
            made = add(document.change(), material.material, material.picture);
            give(document.active(), document.activeTransform(), entities, made, back, sample);
        });
        return made;
    }

    Id pictureIn(const Model& model, Id definition)
    {
        const Definition& d = model.definition(definition);
        if (d.isPicture)
            for (const Id f : d.mesh.faces.ids())
                if (const Id m = d.mesh.faces[f].look.front; m != NONE && !model.materials[m].texture.empty())
                    return m;
        return NONE;
    }

    Clip clipOfPicture(const std::string& fileName, const Bytes& file)
    {
        const auto picture = decodeImage(file);
        if (!picture || picture->width < 1 || picture->height < 1)
            throw std::runtime_error("It is no picture that can be read.");
        const double height = static_cast<double>(picture->height) / picture->width;
        Clip clip;
        const std::string name = fileName.substr(0, fileName.find_last_of('.'));
        Material material;
        material.name = name;
        material.color = picture->mean();
        material.texture = fileName;
        material.width = 1;
        material.height = height;
        const Id look = add(clip.model, material, file);
        Definition one;
        one.kind = Definition::Kind::Group;
        one.name = name;
        one.glue = Definition::Glue::Any;
        one.isPicture = true;
        const std::array<Vec3, 4> corners{Vec3{}, Vec3{1, 0, 0}, Vec3{1, height, 0}, Vec3{0, height, 0}};
        (void)one.mesh.addPath(corners, true, {});
        for (const Id f : one.mesh.faces.ids())
        {
            if (one.mesh.faces[f].plane.normal.z < 0)
                one.mesh.reverse(f);
            Face& face = one.mesh.faces[f];
            const TexturePins pins{{}, {1000, 0, 0}, {0, 1000, 0}};
            face.look.front = face.look.back = look;
            face.look.frontPlacement = sketch::placementOf(face.plane, pins, false);
            face.look.backPlacement = sketch::placementOf(face.plane, pins, true);
        }
        for (const Id e : one.mesh.edges.ids())
            one.mesh.edges[e].hidden = true;
        Instance instance;
        instance.definition = clip.model.definitions.add(std::make_shared<Definition>(std::move(one)));
        instance.name = name;
        clip.content.instances.add(instance);
        clip.grip = Vec3{};
        clip.box = clip.model.bounds(instance.definition);
        return clip;
    }

    // ---- layers ------------------------------------------------------------------------------------

    Id addLayer(Document& document)
    {
        // Colours that differ well from one another.
        static constexpr Color colors[]{{198, 79, 70, 255}, {76, 145, 86, 255}, {72, 111, 184, 255}, {214, 163, 66, 255}, {139, 92, 168, 255}, {68, 158, 165, 255}, {190, 104, 143, 255}, {126, 118, 84, 255}};
        Id made = NONE;
        run(document, "Add Layer", [&] {
            Model& model = document.change();
            std::string name;
            for (int n = 1; name.empty(); ++n)
            {
                name = "Layer" + std::to_string(n);
                for (const Id l : model.layers.ids())
                    if (model.layers[l].name == name)
                    {
                        name.clear();
                        break;
                    }
            }
            made = model.layers.add({name, true, colors[model.layers.size() % std::size(colors)]});
        });
        return made;
    }

    void changeLayer(Document& document, Id layer, const Layer& to)
    {
        if (!document.model().layers.has(layer) || document.model().layers[layer] == to || to.name.empty())
            return;
        // The layer that is drawn on stays visible.
        if (!to.visible && document.model().activeLayer == layer)
            return;
        run(document, "Edit Layer", [&] { document.change().layers[layer] = to; });
    }

    void activateLayer(Document& document, Id layer)
    {
        if (document.model().layers.has(layer) && document.model().activeLayer != layer)
            run(document, "Active Layer", [&] {
                document.change().activeLayer = layer;
                document.change().layers[layer].visible = true;
            });
    }

    void showLayers(Document& document, const std::set<Id>& layers, bool visible)
    {
        const Model& model = document.model();
        const auto changes = [&](Id l) { return model.layers.has(l) && model.layers[l].visible != visible && (visible || l != model.activeLayer); };
        if (std::ranges::any_of(layers, changes))
            run(document, visible ? "Show Layers" : "Hide Layers", [&] {
                for (const Id l : layers)
                    if (changes(l))
                        document.change().layers[l].visible = visible;
            });
    }

    void removeLayers(Document& document, std::set<Id> gone, Id into)
    {
        std::erase_if(gone, [&](Id l) { return l == 0 || !document.model().layers.has(l); });
        const bool withContent = into == NONE;
        if (gone.empty() || gone.contains(into) || (!withContent && !document.model().layers.has(into)))
            return;
        const Id next = withContent ? 0 : into;
        run(document, gone.size() == 1 ? "Delete Layer" : "Delete Layers", [&] {
            for (const Id id : document.model().definitions.ids().list())
            {
                Definition& d = document.edit(id);
                std::vector<Id> edges, faces;
                for (const Id f : d.mesh.faces.ids())
                    if (gone.contains(d.mesh.faces[f].look.layer))
                    {
                        d.mesh.faces[f].look.layer = next;
                        faces.push_back(f);
                    }
                for (const Id e : d.mesh.edges.ids())
                    if (gone.contains(d.mesh.edges[e].layer))
                    {
                        d.mesh.edges[e].layer = next;
                        edges.push_back(e);
                    }
                if (withContent)
                    d.mesh.erase(edges, faces);
                const auto clear = [&](auto& slots) {
                    for (const Id i : slots.ids().list())
                        if (gone.contains(slots[i].layer))
                        {
                            if (withContent)
                                slots.remove(i);
                            else
                                slots[i].layer = next;
                        }
                };
                clear(d.instances);
                clear(d.notes);
                clear(d.dimensions);
                clear(d.sections);
            }
            Model& model = document.change();
            for (Scene& scene : model.scenes)
                std::erase_if(scene.hiddenLayers, [&](Id l) { return gone.contains(l); });
            if (gone.contains(model.activeLayer))
                model.activeLayer = 0;
            model.layers[model.activeLayer].visible = true;
            for (const Id l : gone)
                model.layers.remove(l);
        });
    }

    void moveToLayer(Document& document, Id layer)
    {
        const Selection selection = document.selection();
        if (selection.empty() || !document.model().layers.has(layer))
            return;
        run(document, "Change Layer", [&] {
            Definition& d = document.active();
            for (const Entity& e : selection)
                switch (e.kind)
                {
                case Entity::Kind::Edge: d.mesh.edges[e.id].layer = layer; break;
                case Entity::Kind::Face: d.mesh.faces[e.id].look.layer = layer; break;
                case Entity::Kind::Instance: d.instances[e.id].layer = layer; break;
                case Entity::Kind::Note: d.notes[e.id].layer = layer; break;
                case Entity::Kind::Dimension: d.dimensions[e.id].layer = layer; break;
                case Entity::Kind::Section: d.sections[e.id].layer = layer; break;
                case Entity::Kind::Guide: break;
                }
        });
    }

    // ---- the model ---------------------------------------------------------------------------------

    void change(Document& document, const std::string& name, const std::function<void(Model&)>& change)
    {
        run(document, name.c_str(), [&] { change(document.change()); });
    }

    Scene sceneOf(const Document& document, const Camera& camera, const std::string& name)
    {
        const Model& model = document.model();
        Scene scene;
        scene.name = name;
        scene.camera = camera;
        scene.style = model.style;
        scene.shadows = model.shadows;
        scene.fog = model.fog;
        scene.axes = model.axes;
        for (const Id l : model.layers.ids())
            if (!model.layers[l].visible)
                scene.hiddenLayers.push_back(l);
        for (const Id s : model.root().sections.ids())
            if (model.root().sections[s].active)
                scene.activeSection = s;
        return scene;
    }

    namespace
    {
        /// Changes what is hidden, in the definitions where that makes a difference.
        void changeHiding(Model& model, const std::function<void(Hiding&)>& change, bool isSeen)
        {
            for (const Id id : model.definitions.ids().list())
            {
                bool differs = false;
                forEachHiding(model.definition(id), [&](const Hiding& hidden) {
                    Hiding other = hidden;
                    change(other);
                    differs = differs || other.now != hidden.now || other.scenes != hidden.scenes;
                });
                if (!differs)
                    continue;
                Definition d = model.definition(id);
                forEachHiding(d, change);
                if (isSeen)
                    d.touch();
                model.definitions[id] = std::make_shared<const Definition>(std::move(d));
            }
        }
    }

    void keepHidden(Model& model, std::size_t at)
    {
        Scene& scene = model.scenes[at];
        if (scene.mark < 0)
        {
            std::uint64_t used = 0;
            for (const Scene& one : model.scenes)
                if (one.mark >= 0)
                    used |= std::uint64_t{1} << one.mark;
            scene.mark = std::countr_one(used);
            if (scene.mark >= Scene::MARKS)
                scene.mark = -1;
        }
        scene.keepsHidden = scene.mark >= 0;
        if (!scene.keepsHidden)
            return;
        const std::uint64_t bit = std::uint64_t{1} << scene.mark;
        changeHiding(model, [bit](Hiding& hidden) { hidden.scenes = hidden.now ? hidden.scenes | bit : hidden.scenes & ~bit; }, false);
    }

    void show(Document& document, const Scene& scene)
    {
        document.adjust([&](Model& model) {
            if (scene.keepsStyle)
            {
                model.style = scene.style;
                model.fog = scene.fog;
            }
            if (scene.keepsShadows)
                model.shadows = scene.shadows;
            if (scene.keepsLayers)
                for (const Id l : model.layers.ids())
                    model.layers[l].visible = std::ranges::find(scene.hiddenLayers, l) == scene.hiddenLayers.end();
            if (scene.keepsAxes)
                model.axes = scene.axes;
            if (scene.keepsHidden && scene.mark >= 0)
                changeHiding(model, [bit = std::uint64_t{1} << scene.mark](Hiding& hidden) { hidden.now = (hidden.scenes & bit) != 0; }, true);
            if (!scene.keepsSections)
                return;
            const auto& now = model.root().sections;
            if (std::ranges::all_of(now.ids().list(), [&](Id s) { return now[s].active == (s == scene.activeSection); }))
                return;
            Definition root = model.root();
            for (const Id s : root.sections.ids())
                root.sections[s].active = s == scene.activeSection;
            root.touch();
            model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
        });
    }

    void updateScenes(Document& document, const std::set<std::size_t>& scenes, const Camera& camera, const SceneParts& parts)
    {
        if (scenes.empty() || *scenes.rbegin() >= document.model().scenes.size())
            return;
        const Scene now = sceneOf(document, camera, {});
        change(document, scenes.size() == 1 ? "Update Scene" : "Update Scenes", [&](Model& m) {
            for (const std::size_t i : scenes)
            {
                Scene& scene = m.scenes[i];
                if (parts.camera && !scene.photo)
                    scene.camera = now.camera;
                if (parts.style)
                {
                    scene.style = now.style;
                    scene.fog = now.fog;
                }
                if (parts.shadows)
                    scene.shadows = now.shadows;
                if (parts.layers)
                    scene.hiddenLayers = now.hiddenLayers;
                if (parts.sections)
                    scene.activeSection = now.activeSection;
                if (parts.axes)
                    scene.axes = now.axes;
                if (parts.hidden && scene.keepsHidden)
                    keepHidden(m, i);
            }
        });
    }

    void removeScenes(Document& document, const std::set<std::size_t>& scenes)
    {
        if (scenes.empty() || *scenes.rbegin() >= document.model().scenes.size())
            return;
        change(document, scenes.size() == 1 ? "Delete Scene" : "Delete Scenes", [&](Model& m) {
            for (auto i = scenes.rbegin(); i != scenes.rend(); ++i)
                m.scenes.erase(m.scenes.begin() + static_cast<std::ptrdiff_t>(*i));
        });
    }

    std::size_t moveScene(Document& document, std::size_t scene, bool later)
    {
        const std::size_t count = document.model().scenes.size();
        if (scene >= count || (later ? scene + 1 >= count : scene == 0))
            return scene;
        const std::size_t to = later ? scene + 1 : scene - 1;
        change(document, "Move Scene", [scene, to](Model& m) { std::swap(m.scenes[scene], m.scenes[to]); });
        return to;
    }

    int repair(Document& document)
    {
        std::vector<Id> unsound;
        for (const Id d : document.model().definitions.ids())
            if (!document.model().definition(d).mesh.problems().empty())
                unsound.push_back(d);
        int removed = 0;
        if (!unsound.empty())
            run(document, "Repair", [&] {
                for (const Id d : unsound)
                    removed += document.edit(d).mesh.repair();
            });
        return removed;
    }

    void purge(Document& document)
    {
        run(document, "Purge Unused", [&] { document.change().purge(true, true, true); });
    }
}
