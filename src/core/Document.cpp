// SPDX-License-Identifier: MIT
#include "core/Document.hpp"

#include <algorithm>
#include <stdexcept>

namespace sketch
{
    namespace
    {
        constexpr std::size_t MOST_STEPS = 100;
    }

    void Document::begin(std::string name)
    {
        if (running_)
            throw std::logic_error("Document: \"" + name_ + "\" is still running");
        name_ = std::move(name);
        before_ = model_;
        selectionBefore_ = selection_;
        own_.clear();
        running_ = true;
    }

    void Document::restart()
    {
        if (!running_)
            throw std::logic_error("Document: no operation is running");
        model_ = before_;
        own_.clear();
        ++revision_;
        keepValid();
    }

    void Document::commit()
    {
        if (!running_)
            throw std::logic_error("Document: no operation is running");
        model_.dropUnusedGroups();
        running_ = false;
        own_.clear();
        undo_.push_back({name_, std::move(before_), contentRevision_});
        before_ = {};
        if (undo_.size() > MOST_STEPS)
            undo_.erase(undo_.begin());
        redo_.clear();
        contentRevision_ = ++lastContent_;
        changed();
    }

    void Document::abort()
    {
        if (!running_)
            return;
        running_ = false;
        own_.clear();
        model_ = std::move(before_);
        before_ = {};
        selection_ = selectionBefore_;
        changed();
    }

    Model& Document::change()
    {
        if (!running_)
            throw std::logic_error("Document: a change without an operation");
        ++revision_;
        return model_;
    }

    Definition& Document::edit(Id definition)
    {
        Model& model = change();
        auto& held = model.definitions[definition];
        if (own_.insert(definition).second)
            held = std::make_shared<Definition>(*held);
        // Nobody else has this copy, and it was not made as a constant.
        auto& mine = const_cast<Definition&>(*held); // NOLINT(cppcoreguidelines-pro-type-const-cast)
        mine.touch();
        return mine;
    }

    Selection Document::stillThere(const Model& other) const
    {
        Id d = Model::ROOT;
        for (const Id i : path_)
        {
            if (!other.definitions.has(d) || !other.definition(d).instances.has(i) || other.definition(d).instances[i].definition != model_.definition(d).instances[i].definition)
                return {};
            d = other.definition(d).instances[i].definition;
        }
        if (!other.definitions.has(d))
            return {};
        const Definition &now = model_.definition(d), &then = other.definition(d);
        Selection some;
        for (const Entity& e : selection_)
        {
            // The number of what has gone is given to something new, so that it says little by itself.
            bool same = false;
            switch (e.kind)
            {
            case Entity::Kind::Edge:
                same = then.mesh.edges.has(e.id) && std::minmax(then.mesh.edges[e.id].a, then.mesh.edges[e.id].b) == std::minmax(now.mesh.edges[e.id].a, now.mesh.edges[e.id].b);
                break;
            case Entity::Kind::Face: same = then.mesh.faces.has(e.id) && std::ranges::is_permutation(then.mesh.faces[e.id].outer, now.mesh.faces[e.id].outer); break;
            case Entity::Kind::Instance: same = then.instances.has(e.id) && then.instances[e.id].definition == now.instances[e.id].definition; break;
            case Entity::Kind::Guide: same = then.guides.has(e.id); break;
            case Entity::Kind::Note: same = then.notes.has(e.id); break;
            case Entity::Kind::Dimension: same = then.dimensions.has(e.id); break;
            case Entity::Kind::Section: same = then.sections.has(e.id); break;
            }
            if (same)
                some.insert(e);
        }
        return some;
    }

    void Document::undo()
    {
        if (!canUndo())
            return;
        Step step = std::move(undo_.back());
        undo_.pop_back();
        selection_ = stillThere(step.model);
        redo_.push_back({step.name, std::move(model_), contentRevision_});
        model_ = std::move(step.model);
        contentRevision_ = step.content;
        changed();
    }

    void Document::redo()
    {
        if (!canRedo())
            return;
        Step step = std::move(redo_.back());
        redo_.pop_back();
        selection_ = stillThere(step.model);
        undo_.push_back({step.name, std::move(model_), contentRevision_});
        model_ = std::move(step.model);
        contentRevision_ = step.content;
        changed();
    }

    Id Document::activeDefinition() const
    {
        Id d = Model::ROOT;
        for (const Id i : path_)
            d = model_.definition(d).instances[i].definition;
        return d;
    }

    Transform Document::activeTransform() const
    {
        Transform t;
        Id d = Model::ROOT;
        for (const Id i : path_)
        {
            const Instance& instance = model_.definition(d).instances[i];
            t = t * instance.at;
            d = instance.definition;
        }
        return t;
    }

    void Document::open(Id instance)
    {
        const auto& here = activeContent().instances;
        if (!here.has(instance) || here[instance].locked || model().definition(here[instance].definition).isPicture)
            return;
        path_.push_back(instance);
        clearSelection();
    }

    void Document::close()
    {
        if (path_.empty())
            return;
        const Id was = path_.back();
        path_.pop_back();
        select({{Entity::Kind::Instance, was}});
    }

    void Document::closeAll()
    {
        path_.clear();
        clearSelection();
    }

    void Document::select(Selection selection)
    {
        selection_ = std::move(selection);
        ++selectionRevision_;
        if (onChange && !running_)
            onChange();
    }

    std::set<Id> Document::selected(Entity::Kind kind) const
    {
        std::set<Id> ids;
        for (const Entity& entity : selection_)
            if (entity.kind == kind)
                ids.insert(entity.id);
        return ids;
    }

    bool Document::exists(Entity entity) const
    {
        const Definition& d = activeContent();
        switch (entity.kind)
        {
        case Entity::Kind::Edge: return d.mesh.edges.has(entity.id);
        case Entity::Kind::Face: return d.mesh.faces.has(entity.id);
        case Entity::Kind::Instance: return d.instances.has(entity.id);
        case Entity::Kind::Guide: return d.guides.has(entity.id);
        case Entity::Kind::Note: return d.notes.has(entity.id);
        case Entity::Kind::Dimension: return d.dimensions.has(entity.id);
        case Entity::Kind::Section: return d.sections.has(entity.id);
        }
        return false;
    }

    void Document::replace(Model model)
    {
        running_ = false;
        before_ = {};
        own_.clear();
        undo_.clear();
        redo_.clear();
        path_.clear();
        selection_.clear();
        model_ = std::move(model);
        contentRevision_ = ++lastContent_;
        savedRevision_ = contentRevision_;
        changed();
    }

    void Document::adjust(const std::function<void(Model&)>& change, bool counts)
    {
        if (running_)
            throw std::logic_error("Document: \"" + name_ + "\" is still running");
        change(model_);
        if (counts)
            contentRevision_ = ++lastContent_;
        changed();
    }

    void Document::keepValid()
    {
        Id d = Model::ROOT;
        for (std::size_t i = 0; i < path_.size(); ++i)
        {
            if (!model_.definition(d).instances.has(path_[i]))
            {
                path_.resize(i);
                selection_.clear();
                break;
            }
            d = model_.definition(d).instances[path_[i]].definition;
        }
        if (std::erase_if(selection_, [&](const Entity& e) { return !exists(e); }) > 0)
            ++selectionRevision_;
    }

    void Document::changed()
    {
        ++revision_;
        ++selectionRevision_;
        keepValid();
        if (onChange)
            onChange();
    }
}
