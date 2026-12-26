// SPDX-License-Identifier: MIT
#include "tools/SelectTools.hpp"

#include <utility>

namespace sketch
{
    Selection wholeOf(const Mesh& mesh, Entity entity)
    {
        Selection whole{entity};
        if (entity.kind == Entity::Kind::Edge && mesh.edges.has(entity.id) && mesh.edges[entity.id].curve != NONE)
        {
            for (const Id e : mesh.edges.ids())
                if (mesh.edges[e].curve == mesh.edges[entity.id].curve)
                    whole.insert({Entity::Kind::Edge, e});
        }
        else if (entity.kind == Entity::Kind::Face && mesh.faces.has(entity.id))
        {
            std::vector<Id> open{entity.id};
            while (!open.empty())
            {
                const Id f = open.back();
                open.pop_back();
                for (const Id e : mesh.faceEdges(f))
                    if (mesh.edges[e].soft)
                    {
                        whole.insert({Entity::Kind::Edge, e});
                        for (const Id other : mesh.edges[e].faces)
                            if (whole.insert({Entity::Kind::Face, other}).second)
                                open.push_back(other);
                    }
            }
        }
        return whole;
    }

    void SelectTool::down(Vec2 pixel, Modifiers)
    {
        from_ = to_ = pixel;
        isDown_ = true;
        isDragging_ = false;
    }

    void SelectTool::move(Vec2 pixel, Modifiers)
    {
        to_ = pixel;
        if (isDown_ && length(to_ - from_) > 5)
            isDragging_ = true;
    }

    void SelectTool::choose(Selection found, Modifiers modifiers)
    {
        Selection selection = editor_.document.selection();
        if (modifiers.ctrl && modifiers.shift)
            for (const Entity& e : found)
                selection.erase(e);
        else if (modifiers.ctrl)
            selection.insert(found.begin(), found.end());
        else if (modifiers.shift)
        {
            // What was not all selected is added, else taken away.
            const bool all = std::ranges::all_of(found, [&](const Entity& e) { return selection.contains(e); });
            for (const Entity& e : found)
                if (all)
                    selection.erase(e);
                else
                    selection.insert(e);
        }
        else
            selection = std::move(found);
        editor_.document.select(std::move(selection));
    }

    void SelectTool::up(Vec2 pixel, Modifiers modifiers)
    {
        if (!std::exchange(isDown_, false))
            return;
        const View view = editor_.view();
        if (std::exchange(isDragging_, false))
        {
            // To the right only what is whole inside, to the left also what is touched.
            choose(view.pickRectangle(from_, pixel, pixel.x < from_.x), modifiers);
            return;
        }
        const auto entity = view.pick(pixel);
        if (!entity)
        {
            // Beside everything: also leaves the group.
            if (!modifiers.shift && !modifiers.ctrl)
            {
                if (!editor_.document.path().empty() && !view.faceAt(pixel))
                    editor_.document.close();
                editor_.document.clearSelection();
            }
            return;
        }
        choose(editor_.document.model().style.showHidden ? Selection{*entity} : wholeOf(editor_.document.activeContent().mesh, *entity), modifiers);
    }

    void SelectTool::multiClick(Vec2 pixel, int clicks, Modifiers modifiers)
    {
        isDown_ = isDragging_ = false;
        const auto entity = editor_.view().pick(pixel);
        if (!entity)
            return;
        if (entity->kind == Entity::Kind::Instance)
        {
            if (clicks != 2)
                return;
            if (editor_.document.activeContent().instances[entity->id].locked)
                editor_.tell("This group is locked. Unlock it to edit it.");
            else
                editor_.document.open(entity->id);
            return;
        }
        if (entity->kind == Entity::Kind::Note || entity->kind == Entity::Kind::Dimension)
        {
            if (clicks != 2 || !editor_.writeText)
                return;
            const bool note = entity->kind == Entity::Kind::Note;
            const Id id = entity->id;
            const Definition& d = editor_.document.activeContent();
            const Transform world = editor_.document.activeTransform();
            const auto box = note ? labelOf(d.notes[id], world, editor_.projection(), editor_.document.model().notation) : labelOf(d.dimensions[id], world, editor_.projection(), editor_.document.model());
            editor_.writeText(box ? box->at : pixel, note ? d.notes[id].text : d.dimensions[id].text, [&editor = editor_, note, id](const std::string& text) {
                if (!editor.document.exists({note ? Entity::Kind::Note : Entity::Kind::Dimension, id}))
                    return;
                editor.tool().cancel();
                editor.document.begin("Edit Text");
                if (note)
                    editor.document.active().notes[id].text = text;
                else
                    editor.document.active().dimensions[id].text = text;
                editor.document.commit();
                editor.changed();
            });
            return;
        }
        const Mesh& mesh = editor_.document.activeContent().mesh;
        Selection found = wholeOf(mesh, *entity);
        std::set<Id> edges, faces;
        for (const Entity& e : found)
            (e.kind == Entity::Kind::Edge ? edges : faces).insert(e.id);
        if (clicks >= 3)
            mesh.connected(edges, faces);
        else if (entity->kind == Entity::Kind::Face)
            for (const Id f : std::set<Id>(faces))
                for (const Id e : mesh.faceEdges(f))
                    edges.insert(e);
        else if (entity->kind == Entity::Kind::Edge)
            for (const Id e : std::set<Id>(edges))
                faces.insert(mesh.edges[e].faces.begin(), mesh.edges[e].faces.end());
        else
            return;
        for (const Id e : edges)
            found.insert({Entity::Kind::Edge, e});
        for (const Id f : faces)
            found.insert({Entity::Kind::Face, f});
        if (modifiers.shift)
            modifiers = {.shift = false, .ctrl = true, .alt = false};
        choose(std::move(found), modifiers);
    }

    bool SelectTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || key != Key::Escape)
            return false;
        if (isDown_)
            cancel();
        else if (!editor_.document.path().empty())
            editor_.document.close();
        else
            editor_.document.clearSelection();
        return true;
    }

    void SelectTool::draw(Overlay& overlay) const
    {
        if (!isDragging_)
            return;
        overlay.rectangle = {from_, to_};
        overlay.rectangleDashed = to_.x < from_.x;
    }

    // ---- Eraser ------------------------------------------------------------------------------------

    void EraserTool::down(Vec2 pixel, Modifiers)
    {
        before_ = editor_.document.selection();
        touched_.clear();
        at_ = pixel;
        isDown_ = true;
        touch(pixel);
    }

    void EraserTool::touch(Vec2 pixel)
    {
        const View view = editor_.view();
        // A quick movement leaves gaps between the places that the mouse tells.
        const int steps = std::max(1, static_cast<int>(length(pixel - at_) / 5));
        for (int i = 1; i <= steps; ++i)
            if (const auto entity = view.pick(at_ + (pixel - at_) * (static_cast<double>(i) / steps)); entity && entity->kind != Entity::Kind::Face)
            {
                const Selection whole = wholeOf(editor_.document.activeContent().mesh, *entity);
                touched_.insert(whole.begin(), whole.end());
            }
        at_ = pixel;
        editor_.document.select(touched_); // shows what will go
    }

    void EraserTool::move(Vec2 pixel, Modifiers)
    {
        if (isDown_)
            touch(pixel);
    }

    void EraserTool::up(Vec2 pixel, Modifiers modifiers)
    {
        if (!isDown_)
            return;
        touch(pixel);
        isDown_ = false;
        const Selection touched = std::move(touched_);
        touched_.clear();
        editor_.document.select(before_);
        if (touched.empty())
            return;
        if (!modifiers.shift && !modifiers.ctrl)
        {
            editor_.eraseEntities(touched, "Erase");
            return;
        }
        Document& document = editor_.document;
        document.begin(!modifiers.ctrl ? "Hide" : modifiers.shift ? "Unsoften" : "Soften");
        Definition& d = document.active();
        for (const Entity& e : touched)
        {
            if (e.kind == Entity::Kind::Edge)
            {
                Edge& edge = d.mesh.edges[e.id];
                if (modifiers.ctrl)
                    edge.soft = edge.smooth = !modifiers.shift && edge.faces.size() >= 2;
                else
                    edge.hidden = true;
            }
            else if (e.kind == Entity::Kind::Instance && !modifiers.ctrl)
                d.instances[e.id].hidden = true;
        }
        document.commit();
    }

    void EraserTool::cancel()
    {
        if (isDown_)
            editor_.document.select(before_);
        isDown_ = false;
        touched_.clear();
    }

    bool EraserTool::key(Key key, bool pressed, Modifiers)
    {
        if (!pressed || key != Key::Escape || !isDown_)
            return false;
        cancel();
        return true;
    }
}
