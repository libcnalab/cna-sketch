// SPDX-License-Identifier: MIT
#include "core/Model.hpp"

#include <atomic>
#include <set>

namespace sketch
{
    std::uint64_t Definition::freshStamp()
    {
        static std::atomic<std::uint64_t> last{0};
        return ++last;
    }

    Model::Model()
    {
        definitions.add(std::make_shared<Definition>());
        layers.add({"Layer0", true, {170, 170, 170, 255}});
    }

    Box Model::bounds(Id id, bool visibleOnly) const
    {
        const Definition& d = definition(id);
        Box box;
        if (!visibleOnly)
            box = d.mesh.bounds();
        else
            for (const Id e : d.mesh.edges.ids())
                if (!d.mesh.edges[e].hidden && isLayerVisible(d.mesh.edges[e].layer))
                {
                    const auto [a, b] = d.mesh.ends(e);
                    box.add(a);
                    box.add(b);
                }
        for (const Id i : d.instances.ids())
        {
            const Instance& instance = d.instances[i];
            if (visibleOnly && (instance.hidden || !isLayerVisible(instance.layer)))
                continue;
            const Box inner = bounds(instance.definition, visibleOnly);
            if (!inner.isEmpty())
                for (const Vec3 corner : inner.corners())
                    box.add(instance.at.point(corner));
        }
        return box;
    }

    int Model::uses(Id id) const
    {
        int count = 0;
        for (const Id d : definitions.ids())
            for (const Id i : definition(d).instances.ids())
                count += definition(d).instances[i].definition == id ? 1 : 0;
        return count;
    }

    bool Model::isWithin(Id inner, Id outer) const
    {
        if (inner == outer)
            return true;
        for (const Id i : definition(outer).instances.ids())
            if (isWithin(inner, definition(outer).instances[i].definition))
                return true;
        return false;
    }

    namespace
    {
        template <typename Taken>
        std::string freeName(const std::string& wanted, Taken taken)
        {
            if (!wanted.empty() && !taken(wanted))
                return wanted;
            for (int n = 1;; ++n)
                if (std::string name = wanted + "#" + std::to_string(n); !taken(name))
                    return name;
        }
    }

    std::string Model::freeDefinitionName(const std::string& wanted) const
    {
        return freeName(wanted, [&](const std::string& name) {
            for (const Id d : definitions.ids())
                if (definition(d).name == name)
                    return true;
            return false;
        });
    }

    Id Model::findMaterial(const std::string& name) const
    {
        for (const Id m : materials.ids())
            if (materials[m].name == name)
                return m;
        return NONE;
    }

    std::string Model::freeMaterialName(const std::string& wanted) const
    {
        return freeName(wanted, [&](const std::string& name) { return findMaterial(name) != NONE; });
    }

    void mix(Style& into, const Style& from, StylePart part)
    {
        const auto take = [&](auto... member) { ((into.*member = from.*member), ...); };
        switch (part)
        {
        case StylePart::Edges:
            take(&Style::edges, &Style::backEdges, &Style::profiles, &Style::depthCue, &Style::extension, &Style::endpoints, &Style::jitter, &Style::profileWidth, &Style::extensionLength, &Style::depthCueWidth, &Style::endpointLength, &Style::edgeColors, &Style::edge);
            break;
        case StylePart::Faces: take(&Style::faces, &Style::xray, &Style::transparency, &Style::front, &Style::back); break;
        case StylePart::Background: take(&Style::background, &Style::sky, &Style::ground, &Style::showSky, &Style::showGround, &Style::groundFromBelow); break;
        case StylePart::Watermarks: take(&Style::watermarks, &Style::showWatermarks); break;
        case StylePart::Modeling:
            take(&Style::showAxes, &Style::showGuides, &Style::showHidden, &Style::showSections, &Style::sectionCuts, &Style::colorByLayer, &Style::sectionCutWidth, &Style::selected, &Style::locked, &Style::guides, &Style::inactiveSection, &Style::activeSection, &Style::sectionCut);
            break;
        }
    }

    void Model::dropUnusedGroups()
    {
        std::set<Id> used;
        for (bool again = true; again;)
        {
            again = false;
            used.clear();
            for (const Id d : definitions.ids())
                for (const Id i : definition(d).instances.ids())
                    used.insert(definition(d).instances[i].definition);
            for (const Id d : definitions.ids().list())
                if (d != ROOT && !used.contains(d) && definition(d).kind == Definition::Kind::Group)
                {
                    definitions.remove(d);
                    again = true; // what was only in this one
                }
        }
    }

    std::set<Id> Model::usedLayers() const
    {
        std::set<Id> used{0, activeLayer};
        for (const Id id : definitions.ids())
        {
            const Definition& d = definition(id);
            for (const Id f : d.mesh.faces.ids())
                used.insert(d.mesh.faces[f].look.layer);
            for (const Id e : d.mesh.edges.ids())
                used.insert(d.mesh.edges[e].layer);
            for (const Id i : d.instances.ids())
                used.insert(d.instances[i].layer);
            for (const Id n : d.notes.ids())
                used.insert(d.notes[n].layer);
            for (const Id n : d.dimensions.ids())
                used.insert(d.dimensions[n].layer);
            for (const Id n : d.sections.ids())
                used.insert(d.sections[n].layer);
        }
        return used;
    }

    int Model::purge(bool components, bool someMaterials, bool someLayers)
    {
        int count = 0;
        if (components)
        {
            std::set<Id> used;
            const auto visit = [&](const auto& self, Id d) -> void {
                if (!used.insert(d).second)
                    return;
                for (const Id i : definition(d).instances.ids())
                    self(self, definition(d).instances[i].definition);
            };
            visit(visit, ROOT);
            for (const Id d : definitions.ids().list())
                if (!used.contains(d))
                {
                    definitions.remove(d);
                    ++count;
                }
        }
        std::set<Id> usedMaterials;
        for (const Id id : definitions.ids())
        {
            const Definition& d = definition(id);
            for (const Id f : d.mesh.faces.ids())
                usedMaterials.insert({d.mesh.faces[f].look.front, d.mesh.faces[f].look.back});
            for (const Id e : d.mesh.edges.ids())
                usedMaterials.insert(d.mesh.edges[e].material);
            for (const Id i : d.instances.ids())
                usedMaterials.insert(d.instances[i].material);
        }
        if (someMaterials)
        {
            for (const Id m : materials.ids().list())
                if (!usedMaterials.contains(m))
                {
                    materials.remove(m);
                    ++count;
                }
            std::set<std::string> pictures;
            for (const Id m : materials.ids())
                pictures.insert(materials[m].texture);
            const auto keep = [&](const Style& one) {
                for (const Watermark& mark : one.watermarks)
                    pictures.insert(mark.texture);
            };
            keep(style);
            for (const NamedStyle& one : styles)
                keep(one.style);
            for (const Scene& scene : scenes)
            {
                keep(scene.style);
                if (scene.photo)
                    pictures.insert(scene.photo->texture);
            }
            std::erase_if(textures, [&](const auto& item) { return !pictures.contains(item.first); });
        }
        if (someLayers)
            for (const std::set<Id> used = usedLayers(); const Id l : layers.ids().list())
                if (!used.contains(l))
                {
                    layers.remove(l);
                    // The index may be given to another layer, which scenes would take for this one.
                    for (auto& scene : scenes)
                        std::erase(scene.hiddenLayers, l);
                    ++count;
                }
        return count;
    }
}
