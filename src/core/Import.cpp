// SPDX-License-Identifier: MIT
#include "core/Import.hpp"

namespace sketch
{
    Id Importer::material(Id id)
    {
        if (id == NONE || sameModel_ || !from_.materials.has(id))
            return sameModel_ ? id : NONE;
        const auto [at, fresh] = materials_.try_emplace(id, NONE);
        if (!fresh)
            return at->second;
        Material copy = from_.materials[id];
        const auto picture = from_.textures.find(copy.texture);
        if (!copy.texture.empty() && picture == from_.textures.end())
            copy.texture.clear();
        else if (!copy.texture.empty())
        {
            // The same picture under any name, else a name that is free.
            std::string name;
            for (const auto& [known, bytes] : to_.textures)
                if (bytes == picture->second || *bytes == *picture->second)
                    name = known;
            if (name.empty())
            {
                name = copy.texture;
                for (int n = 2; to_.textures.contains(name); ++n)
                    name = std::to_string(n) + "-" + copy.texture;
                to_.textures[name] = picture->second;
            }
            copy.texture = name;
        }
        const Id known = to_.findMaterial(copy.name);
        if (known != NONE && to_.materials[known] == copy)
            return at->second = known;
        copy.name = to_.freeMaterialName(copy.name);
        return at->second = to_.materials.add(std::move(copy));
    }

    Id Importer::layer(Id id)
    {
        if (id == 0 || sameModel_ || !from_.layers.has(id))
            return sameModel_ ? id : 0;
        const auto [at, fresh] = layers_.try_emplace(id, 0);
        if (!fresh)
            return at->second;
        for (const Id l : to_.layers.ids())
            if (to_.layers[l].name == from_.layers[id].name)
                return at->second = l;
        return at->second = to_.layers.add(from_.layers[id]);
    }

    bool Importer::adopt(Definition& content)
    {
        bool changed = false;
        const auto set = [&](Id& id, Id to) {
            changed = changed || id != to;
            id = to;
        };
        if (!sameModel_)
        {
            for (const Id e : content.mesh.edges.ids())
            {
                set(content.mesh.edges[e].material, material(content.mesh.edges[e].material));
                set(content.mesh.edges[e].layer, layer(content.mesh.edges[e].layer));
            }
            for (const Id f : content.mesh.faces.ids())
            {
                FaceLook& look = content.mesh.faces[f].look;
                set(look.front, material(look.front));
                set(look.back, material(look.back));
                set(look.layer, layer(look.layer));
            }
            for (const Id n : content.notes.ids())
                set(content.notes[n].layer, layer(content.notes[n].layer));
            for (const Id n : content.dimensions.ids())
                set(content.dimensions[n].layer, layer(content.dimensions[n].layer));
            for (const Id n : content.sections.ids())
                set(content.sections[n].layer, layer(content.sections[n].layer));
        }
        for (const Id i : content.instances.ids())
        {
            Instance& instance = content.instances[i];
            // Several copies of one group are several groups.
            if (from_.definitions.has(instance.definition) && from_.definition(instance.definition).kind == Definition::Kind::Group)
                definitions_.erase(instance.definition);
            set(instance.definition, definition(instance.definition));
            set(instance.material, material(instance.material));
            set(instance.layer, layer(instance.layer));
        }
        if (changed)
            content.touch();
        return changed;
    }

    Id Importer::definition(Id id)
    {
        if (const auto known = definitions_.find(id); known != definitions_.end())
            return known->second;
        const std::shared_ptr<const Definition> source = from_.definitions[id];
        const bool group = source->kind == Definition::Kind::Group;
        if (!group)
        {
            if (sameModel_)
                return definitions_[id] = id;
            // The very same component, or one that was copied from here before.
            for (const Id d : to_.definitions.ids())
                if (d != Model::ROOT && to_.definitions[d]->kind == source->kind && to_.definitions[d]->name == source->name && to_.definitions[d]->stamp == source->stamp)
                    return definitions_[id] = d;
        }
        Definition copy = *source;
        adopt(copy);
        if (!group)
            copy.name = to_.freeDefinitionName(copy.name);
        forEachHiding(copy, [](Hiding& hidden) { hidden.scenes = 0; }); // those of the source
        return definitions_[id] = to_.definitions.add(std::make_shared<const Definition>(std::move(copy)));
    }
}
