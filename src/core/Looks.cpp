// SPDX-License-Identifier: MIT
// Commands for how things look: textures on faces, components and styles as collections.
#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/Colors.hpp"
#include "core/Commands.hpp"
#include "core/Image.hpp"
#include "core/Import.hpp"
#include "core/Openings.hpp"

namespace sketch::commands
{
    namespace
    {
        void run(Document& document, const char* name, const std::function<void()>& what)
        {
            change(document, name, [&](Model&) { what(); });
        }
        std::string addPicture(Model& model, const std::string& name, const std::shared_ptr<const Bytes>& picture)
        {
            const auto dot = name.find_last_of('.');
            const std::string stem = name.empty() ? "picture" : name.substr(0, dot), extension = dot == std::string::npos ? "" : name.substr(dot);
            std::string free = stem + extension;
            for (int n = 2;; ++n)
            {
                const auto at = model.textures.find(free);
                if (at == model.textures.end())
                    break;
                if (at->second == picture || *at->second == *picture)
                    return free;
                free = stem + "-" + std::to_string(n) + extension;
            }
            model.textures[free] = picture;
            return free;
        }
        /// Brings the pictures of a style into the model, where they may get other names.
        void adoptPictures(Model& model, Style& style, const Pictures& pictures)
        {
            for (Watermark& mark : style.watermarks)
                if (const auto at = pictures.find(mark.texture); at != pictures.end())
                    mark.texture = addPicture(model, mark.texture, at->second);
        }
        std::string freeStyleName(const Model& model, const std::string& wanted)
        {
            const auto taken = [&](const std::string& name) { return std::ranges::any_of(model.styles, [&](const NamedStyle& s) { return s.name == name; }); };
            std::string name = wanted.empty() ? "Style" : wanted;
            for (int n = 1; taken(name); ++n)
                name = (wanted.empty() ? "Style" : wanted) + " " + std::to_string(n);
            return name;
        }

        /// The size of a tile in texture coordinates that go to 1000.
        TexturePins tileOf(const TexturePins& pins, const Material& material)
        {
            return {pins.origin, pins.origin + (pins.right - pins.origin) * (material.width / 1000), pins.origin + (pins.up - pins.origin) * (material.height / 1000)};
        }
        TexturePins pinsFrom(const TexturePins& tile, const Material& material)
        {
            return {tile.origin, tile.origin + (tile.right - tile.origin) * (1000 / material.width), tile.origin + (tile.up - tile.origin) * (1000 / material.height)};
        }
        struct Sight
        {
            Vec3 normal, middle;
        };
        /// The normal towards who sees the side, and the middle of the face.
        Sight sightOf(const Mesh& mesh, Side side)
        {
            Box box;
            for (const Id v : mesh.faces[side.face].outer)
                box.add(mesh.position(v));
            const Plane& plane = mesh.faces[side.face].plane;
            return {side.back ? -plane.normal : plane.normal, plane.project(box.center())};
        }
        /// A rectangle around the face that lies as the texture does.
        struct Extent
        {
            Vec3 origin, right, up; ///< directions of length one
            double width = 0, height = 0;
        };
        Extent extentOf(const Mesh& mesh, Side side, const TexturePins& pins)
        {
            Extent e;
            e.right = normalized(pins.right - pins.origin);
            // A slanted texture has no rectangle; the direction of its rows decides.
            e.up = normalized(cross(sightOf(mesh, side).normal, e.right));
            double low[2] = {1e300, 1e300}, high[2] = {-1e300, -1e300};
            Vec3 on;
            for (const Id v : mesh.faces[side.face].outer)
            {
                on = mesh.position(v);
                const double at[2] = {dot(on, e.right), dot(on, e.up)};
                for (int i = 0; i < 2; ++i)
                {
                    low[i] = std::min(low[i], at[i]);
                    high[i] = std::max(high[i], at[i]);
                }
            }
            e.origin = on + e.right * (low[0] - dot(on, e.right)) + e.up * (low[1] - dot(on, e.up));
            e.width = high[0] - low[0];
            e.height = high[1] - low[1];
            return e;
        }
        bool hasFace(const Document& document, Side side) { return document.activeContent().mesh.faces.has(side.face); }
    }

    // ---- materials ---------------------------------------------------------------------------------

    void recolor(Material& material, Color to)
    {
        if (!material.texture.empty() && !material.base)
            material.base = material.color;
        const auto alpha = material.color.a;
        material.color = to;
        material.color.a = alpha;
    }

    void resetColor(Material& material)
    {
        if (material.base)
        {
            const auto alpha = material.color.a;
            material.color = *material.base;
            material.color.a = alpha;
        }
        material.base.reset();
        material.colorize = false;
    }

    Selection havingMaterial(const Document& document, Id material)
    {
        const Definition& d = document.activeContent();
        Selection some;
        for (const Id f : d.mesh.faces.ids())
            if (const FaceLook& look = d.mesh.faces[f].look; look.front == material || look.back == material)
                some.insert({Entity::Kind::Face, f});
        for (const Id i : d.instances.ids())
            if (d.instances[i].material == material)
                some.insert({Entity::Kind::Instance, i});
        if (material != NONE)
            for (const Id e : d.mesh.edges.ids())
                if (d.mesh.edges[e].material == material)
                    some.insert({Entity::Kind::Edge, e});
        return some;
    }

    namespace
    {
        /// How many sides of faces, edges and instances have a material. @param chosen only what is in it, of this definition
        std::size_t usesOf(const Definition& d, Id material, const Selection* chosen)
        {
            std::size_t count = 0;
            const auto take = [&](Entity::Kind kind, Id id, Id one) { count += one == material && (chosen == nullptr || chosen->contains({kind, id})) ? 1 : 0; };
            for (const Id f : d.mesh.faces.ids())
            {
                take(Entity::Kind::Face, f, d.mesh.faces[f].look.front);
                take(Entity::Kind::Face, f, d.mesh.faces[f].look.back);
            }
            for (const Id e : d.mesh.edges.ids())
                take(Entity::Kind::Edge, e, d.mesh.edges[e].material);
            for (const Id i : d.instances.ids())
                take(Entity::Kind::Instance, i, d.instances[i].material);
            return count;
        }
    }

    bool isShared(const Document& document, Id material)
    {
        if (material == NONE || document.selection().empty() || !document.model().materials.has(material))
            return false;
        const std::size_t chosen = usesOf(document.activeContent(), material, &document.selection());
        if (chosen == 0)
            return false;
        std::size_t all = 0;
        for (const Id d : document.model().definitions.ids())
            all += usesOf(document.model().definition(d), material, nullptr);
        return all > chosen;
    }

    Id makeUniqueMaterial(Document& document, Id material)
    {
        if (!isShared(document, material))
            return NONE;
        Id made = NONE;
        run(document, "Make Unique Material", [&] {
            Model& model = document.change();
            Material copy = model.materials[material];
            copy.name = model.freeMaterialName(copy.name);
            made = model.materials.add(std::move(copy));
            Definition& d = document.active();
            const auto give = [&](Id& one) { one = one == material ? made : one; };
            for (const Entity& e : document.selection())
                if (e.kind == Entity::Kind::Face)
                {
                    give(d.mesh.faces[e.id].look.front);
                    give(d.mesh.faces[e.id].look.back);
                }
                else if (e.kind == Entity::Kind::Edge)
                    give(d.mesh.edges[e.id].material);
                else if (e.kind == Entity::Kind::Instance)
                    give(d.instances[e.id].material);
        });
        return made;
    }

    double areaOf(const Model& model, Id material)
    {
        double sum = 0;
        const auto visit = [&](const auto& self, Id definition, const Transform& at, Id around) -> void {
            const Definition& d = model.definition(definition);
            const auto cut = cutFaces(model, d);
            for (const Id f : d.mesh.faces.ids())
            {
                const FaceLook& look = d.mesh.faces[f].look;
                const int sides = ((look.front != NONE ? look.front : around) == material ? 1 : 0) + ((look.back != NONE ? look.back : around) == material ? 1 : 0);
                if (sides == 0)
                    continue;
                const auto open = cut.find(f);
                const auto corners = open == cut.end() ? d.mesh.triangles(f) : trianglesOf(open->second, d.mesh.faces[f].plane);
                for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                    sum += sides * 0.5 * length(cross(at.vector(corners[i + 1] - corners[i]), at.vector(corners[i + 2] - corners[i])));
            }
            for (const Id i : d.instances.ids())
                self(self, d.instances[i].definition, at * d.instances[i].at, d.instances[i].material != NONE ? d.instances[i].material : around);
        };
        visit(visit, Model::ROOT, {}, NONE);
        return sum;
    }

    // ---- textures on faces -------------------------------------------------------------------------

    Id texturedMaterial(const Document& document, Side side)
    {
        if (!hasFace(document, side))
            return NONE;
        const FaceLook& look = document.activeContent().mesh.faces[side.face].look;
        const Id material = side.back ? look.back : look.front;
        return document.model().materials.has(material) && !document.model().materials[material].texture.empty() ? material : NONE;
    }

    TexturePins pinsOf(const Document& document, Side side)
    {
        const Mesh& mesh = document.activeContent().mesh;
        const Face& face = mesh.faces[side.face];
        const Placement placement = mesh.shownPlacement(face, side.back);
        return sketch::pinsOf(face.plane, placement.isBent() ? placement.straight(onPlane(PlaneFrame(face.plane), sightOf(mesh, side).middle)) : placement, side.back);
    }

    void setPlacement(Document& document, Side side, const Placement& placement)
    {
        FaceLook& look = document.mesh().faces[side.face].look;
        auto& to = side.back ? look.backPlacement : look.frontPlacement;
        const bool projected = to && to->projected;
        to = placement;
        to->projected = projected;
    }

    bool setPins(Document& document, Side side, const TexturePins& pins)
    {
        const auto placement = placementOf(document.activeContent().mesh.faces[side.face].plane, pins, side.back);
        if (placement)
            setPlacement(document, side, *placement);
        return placement.has_value();
    }

    bool isProjected(const Document& document, Side side)
    {
        const FaceLook& look = document.activeContent().mesh.faces[side.face].look;
        const auto& placement = side.back ? look.backPlacement : look.frontPlacement;
        return placement && placement->projected;
    }

    void setProjected(Document& document, Side side, bool projected)
    {
        if (texturedMaterial(document, side) == NONE || isProjected(document, side) == projected)
            return;
        run(document, "Project Texture", [&] {
            FaceLook& look = document.mesh().faces[side.face].look;
            auto& placement = side.back ? look.backPlacement : look.frontPlacement;
            placement = placement.value_or(Placement{});
            placement->projected = projected;
        });
    }

    namespace
    {
        /// Moves the texture in the plane of its face.
        template <typename Move>
        void moveTexture(Document& document, Side side, const Move& move)
        {
            const Mesh& mesh = document.activeContent().mesh;
            const Face& face = mesh.faces[side.face];
            const PlaneFrame frame(face.plane);
            const auto to = [&](Vec2 p) { return onPlane(frame, move(frame.to3D(p))); };
            if (const auto moved = mesh.shownPlacement(face, side.back).movedBy({to({0, 0}), to({1000, 0}), to({0, 1000})}))
                setPlacement(document, side, *moved);
        }
    }

    void resetTexture(Document& document, Side side)
    {
        if (texturedMaterial(document, side) != NONE)
            run(document, "Reset Texture Position", [&] {
                FaceLook& look = document.mesh().faces[side.face].look;
                (side.back ? look.backPlacement : look.frontPlacement).reset();
            });
    }

    void turnTexture(Document& document, Side side, double degrees)
    {
        if (texturedMaterial(document, side) == NONE)
            return;
        run(document, "Rotate Texture", [&] {
            const Sight sight = sightOf(document.activeContent().mesh, side);
            const Transform turn = Transform::rotation(sight.middle, sight.normal, degrees * std::numbers::pi / 180);
            moveTexture(document, side, [&](Vec3 p) { return turn.point(p); });
        });
    }

    void flipTexture(Document& document, Side side, bool upsideDown)
    {
        if (texturedMaterial(document, side) == NONE)
            return;
        run(document, "Flip Texture", [&] {
            const Sight sight = sightOf(document.activeContent().mesh, side);
            const TexturePins pins = pinsOf(document, side);
            const Vec3 along = normalized((upsideDown ? pins.up : pins.right) - pins.origin);
            moveTexture(document, side, [&](Vec3 p) { return p - along * (2 * dot(p - sight.middle, along)); });
        });
    }

    void fitTexture(Document& document, Side side)
    {
        const Id material = texturedMaterial(document, side);
        if (material == NONE)
            return;
        run(document, "Fit Texture", [&] {
            const Extent e = extentOf(document.activeContent().mesh, side, pinsOf(document, side));
            (void)setPins(document, side, pinsFrom({e.origin, e.origin + e.right * e.width, e.origin + e.up * e.height}, document.model().materials[material]));
        });
    }

    Id makeUniqueTexture(Document& document, Side side)
    {
        const Id material = texturedMaterial(document, side);
        if (material == NONE)
            return NONE;
        const Material old = document.model().materials[material];
        const auto source = document.model().textures.find(old.texture);
        const auto picture = source == document.model().textures.end() ? std::nullopt : decodeImage(*source->second);
        if (!picture)
            return NONE;
        const TexturePins tile = tileOf(pinsOf(document, side), old);
        const Extent e = extentOf(document.activeContent().mesh, side, tile);
        // As fine as the texture was, as far as a picture may go.
        const double fine = std::min({picture->width / length(tile.right - tile.origin), 2048 / e.width, 2048 / e.height});
        Image cut{std::max(1, static_cast<int>(std::lround(e.width * fine))), std::max(1, static_cast<int>(std::lround(e.height * fine))), {}};
        cut.rgba.reserve(static_cast<std::size_t>(cut.width) * static_cast<std::size_t>(cut.height) * 4);
        const Face& face = document.activeContent().mesh.faces[side.face];
        const Placement placement = document.activeContent().mesh.shownPlacement(face, side.back);
        const PlaneFrame frame(face.plane);
        for (int y = 0; y < cut.height; ++y)
            for (int x = 0; x < cut.width; ++x)
            {
                const Vec3 d = e.origin + e.right * ((x + 0.5) / cut.width * e.width) + e.up * ((1 - (y + 0.5) / cut.height) * e.height);
                const Vec2 there = placement.at(onPlane(frame, d));
                const double u = (side.back ? -there.x : there.x) / old.width, v = 1 - there.y / old.height;
                const auto place = [](double at, int size) { return std::isfinite(at) ? std::clamp(static_cast<int>((at - std::floor(at)) * size), 0, size - 1) : 0; };
                const std::uint8_t* p = &picture->rgba[(static_cast<std::size_t>(place(v, picture->height)) * static_cast<std::size_t>(picture->width) + static_cast<std::size_t>(place(u, picture->width))) * 4];
                cut.rgba.insert(cut.rgba.end(), p, p + 4);
            }
        Id made = NONE;
        run(document, "Make Unique Texture", [&] {
            Model& model = document.change();
            Material unique = old;
            unique.name = model.freeMaterialName(old.name);
            unique.texture = addPicture(model, unique.name + ".png", std::make_shared<const Bytes>(encodePng(cut)));
            unique.width = e.width;
            unique.height = e.height;
            if (!old.isTinted())
            {
                const auto alpha = old.color.a;
                unique.color = cut.mean();
                unique.color.a = alpha;
                unique.base.reset();
            }
            made = model.materials.add(unique);
            FaceLook& look = document.mesh().faces[side.face].look;
            (side.back ? look.back : look.front) = made;
            (void)setPins(document, side, pinsFrom({e.origin, e.origin + e.right * e.width, e.origin + e.up * e.height}, unique));
        });
        return made;
    }

    // ---- components --------------------------------------------------------------------------------

    Statistics statisticsOf(const Model& model, Id definition, bool nested)
    {
        Statistics all;
        const auto visit = [&](const auto& self, Id id) -> void {
            const Definition& d = model.definition(id);
            all.edges += static_cast<int>(d.mesh.edges.size());
            all.faces += static_cast<int>(d.mesh.faces.size());
            all.curves += static_cast<int>(d.mesh.curves.size());
            all.texts += static_cast<int>(d.notes.size());
            all.dimensions += static_cast<int>(d.dimensions.size());
            all.sections += static_cast<int>(d.sections.size());
            for (const Id g : d.guides.ids())
                ++(d.guides[g].isLine() ? all.guides : all.guidePoints);
            for (const Id i : d.instances.ids())
            {
                const Id inner = d.instances[i].definition;
                ++(model.definition(inner).kind == Definition::Kind::Group ? all.groups : all.instances);
                if (nested)
                    self(self, inner);
            }
        };
        visit(visit, definition);
        return all;
    }

    Selection instancesOf(const Document& document, Id definition)
    {
        Selection some;
        const auto& instances = document.activeContent().instances;
        for (const Id i : instances.ids())
            if (instances[i].definition == definition)
                some.insert({Entity::Kind::Instance, i});
        return some;
    }

    void replaceSelected(Document& document, const Clip& clip)
    {
        const auto chosen = document.selected(Entity::Kind::Instance);
        if (chosen.empty() || clip.content.instances.empty())
            return;
        run(document, "Replace Selected", [&] {
            Importer importer(document.change(), clip.model);
            Definition content = clip.content;
            importer.adopt(content);
            const Id with = content.instances[*content.instances.ids().begin()].definition;
            if (document.model().isWithin(document.activeDefinition(), with))
                return;
            Definition& d = document.active();
            for (const Id i : chosen)
                if (Instance& one = d.instances[i]; !one.locked)
                {
                    // Upright stays upright, whichever way the two are drawn.
                    const auto was = document.model().definition(one.definition).glue, now = document.model().definition(with).glue;
                    one.at = one.at * standing(was).inverse() * standing(now);
                    one.definition = with;
                    one.glued = one.glued && now != Definition::Glue::None;
                }
        });
    }

    void replaceContent(Document& document, Id definition, const Clip& clip)
    {
        if (!document.model().definitions.has(definition) || definition == Model::ROOT || clip.content.instances.empty())
            return;
        run(document, "Replace Component", [&] {
            Definition content = clip.model.definition(clip.content.instances[*clip.content.instances.ids().begin()].definition);
            Importer(document.change(), clip.model).adopt(content);
            for (const Id i : content.instances.ids())
                if (document.model().isWithin(content.instances[i].definition, definition))
                    return;
            Definition& to = document.edit(definition);
            content.name = to.name;
            content.kind = to.kind;
            const auto stamp = to.stamp;
            to = std::move(content);
            to.stamp = stamp;
        });
    }

    void removeComponent(Document& document, Id definition)
    {
        if (!document.model().definitions.has(definition) || definition == Model::ROOT)
            return;
        // Whoever stands in it has to leave first.
        while (!document.path().empty() && document.model().isWithin(document.activeDefinition(), definition))
            document.close();
        run(document, "Delete Component", [&] {
            for (const Id d : document.model().definitions.ids().list())
            {
                const auto& instances = document.model().definition(d).instances;
                if (std::ranges::any_of(instances.ids().list(), [&](Id i) { return instances[i].definition == definition; }))
                {
                    Definition& edited = document.edit(d);
                    for (const Id i : edited.instances.ids().list())
                        if (edited.instances[i].definition == definition)
                            edited.instances.remove(i);
                }
            }
            document.change().definitions.remove(definition);
        });
    }

    Model modelOf(const Model& model, Id definition)
    {
        Model alone = model;
        Definition content = alone.definition(definition);
        content.kind = Definition::Kind::Model;
        alone.title = content.name;
        alone.description = content.description;
        content.touch();
        alone.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(content));
        alone.scenes.clear();
        alone.styles = {{"Default", "", {}}};
        alone.activeStyle = 0;
        alone.style = {};
        alone.purge(true, true, true);
        return alone;
    }

    // ---- styles ------------------------------------------------------------------------------------

    bool isStyleChanged(const Model& model) { return model.styles.at(model.activeStyle).style != model.style; }

    void addStyle(Document& document, NamedStyle style, const Pictures& pictures)
    {
        run(document, "Change Style", [&] {
            Model& model = document.change();
            adoptPictures(model, style.style, pictures);
            const auto known = std::ranges::find(model.styles, style);
            model.activeStyle = static_cast<std::size_t>(known - model.styles.begin());
            model.style = style.style;
            if (known == model.styles.end())
            {
                style.name = freeStyleName(model, style.name);
                model.styles.push_back(std::move(style));
            }
        });
    }

    void useStyle(Document& document, std::size_t style)
    {
        if (style < document.model().styles.size())
            run(document, "Change Style", [&] {
                Model& model = document.change();
                model.activeStyle = style;
                model.style = model.styles[style].style;
            });
    }

    void updateStyle(Document& document)
    {
        if (isStyleChanged(document.model()))
            run(document, "Update Style", [&] {
                Model& model = document.change();
                model.styles[model.activeStyle].style = model.style;
            });
    }

    void createStyle(Document& document)
    {
        run(document, "Create Style", [&] {
            Model& model = document.change();
            const NamedStyle& now = model.styles[model.activeStyle];
            NamedStyle made{freeStyleName(model, now.name), now.description, model.style};
            model.styles.push_back(std::move(made));
            model.activeStyle = model.styles.size() - 1;
        });
    }

    void renameStyle(Document& document, std::size_t style, const std::string& name, const std::string& description)
    {
        if (style >= document.model().styles.size())
            return;
        if (const NamedStyle& now = document.model().styles[style]; now.name == name && now.description == description)
            return;
        run(document, "Edit Style", [&] {
            Model& model = document.change();
            NamedStyle& one = model.styles[style];
            if (one.name != name && !name.empty())
                one.name = freeStyleName(model, name);
            one.description = description;
        });
    }

    void removeStyle(Document& document, std::size_t style)
    {
        if (style >= document.model().styles.size() || document.model().styles.size() < 2)
            return;
        run(document, "Delete Style", [&] {
            Model& model = document.change();
            model.styles.erase(model.styles.begin() + static_cast<std::ptrdiff_t>(style));
            if (model.activeStyle == style)
            {
                model.activeStyle = 0;
                model.style = model.styles.front().style;
            }
            else if (model.activeStyle > style)
                --model.activeStyle;
        });
    }

    void purgeStyles(Document& document)
    {
        if (document.model().styles.size() > 1)
            run(document, "Purge Styles", [&] {
                Model& model = document.change();
                model.styles = {model.styles[model.activeStyle]};
                model.activeStyle = 0;
            });
    }

    void mixStyle(Document& document, const Style& from, const Pictures& pictures, const std::vector<StylePart>& parts)
    {
        run(document, "Mix Style", [&] {
            Model& model = document.change();
            Style source = from;
            adoptPictures(model, source, pictures);
            for (const StylePart part : parts)
                mix(model.style, source, part);
        });
    }

    void addWatermark(Document& document, const std::string& name, const Bytes& picture, bool inFront)
    {
        run(document, "Add Watermark", [&] {
            Model& model = document.change();
            Watermark mark;
            mark.name = name;
            mark.texture = addPicture(model, name, std::make_shared<const Bytes>(picture));
            mark.inFront = inFront;
            model.style.watermarks.push_back(std::move(mark));
            model.style.showWatermarks = true;
        });
    }

    std::size_t addPhoto(Document& document, const std::string& name, const Bytes& picture, Scene scene)
    {
        const auto image = decodeImage(picture);
        if (!image)
            throw std::runtime_error("It is no picture that can be read.");
        run(document, "Match New Photo", [&] {
            Model& model = document.change();
            const std::string stem = name.substr(0, name.find_last_of('.'));
            scene.name = stem.empty() ? "Photo" : stem;
            for (int n = 2; std::ranges::find(model.scenes, scene.name, &Scene::name) != model.scenes.end(); ++n)
                scene.name = stem + " " + std::to_string(n);
            scene.photo = PhotoMatch::fresh(addPicture(model, name, std::make_shared<const Bytes>(picture)), static_cast<double>(image->width) / image->height);
            scene.camera = scene.photo->camera(model.axes).value();
            scene.keepsCamera = true;
            model.scenes.push_back(std::move(scene));
            keepHidden(model, model.scenes.size() - 1);
        });
        return document.model().scenes.size() - 1;
    }

    int projectPhoto(Document& document, const std::vector<Id>& faces, const Scene& scene)
    {
        const auto source = scene.photo ? document.model().textures.find(scene.photo->texture) : document.model().textures.end();
        if (source == document.model().textures.end())
            return 0;
        const Camera& camera = scene.camera;
        const Transform place = document.activeTransform();
        const Vec3 forward = camera.forward();
        struct Seen
        {
            Id face;
            bool back;
            Placement placement;
        };
        std::vector<Seen> seen;
        const Mesh& mesh = document.activeContent().mesh;
        for (const Id f : faces)
        {
            const Face& face = mesh.faces[f];
            const auto corners = mesh.points(face.outer);
            const Plane plane = place.plane(face.plane);
            const double before = plane.distance(camera.eye);
            // Not what is seen from its edge, nor what goes past the eye.
            if (corners.empty() || std::abs(before) < TOLERANCE || std::ranges::any_of(corners, [&](Vec3 p) { return dot(place.point(p) - camera.eye, forward) < 1; }))
                continue;
            seen.push_back({f, before < 0, thrownFrom(camera, face.plane, place, corners.front())});
        }
        if (seen.empty())
            return 0;
        const auto image = decodeImage(*source->second);
        run(document, "Project Photo", [&] {
            Model& model = document.change();
            Id material = NONE;
            for (const Id m : model.materials.ids())
                if (const Material& one = model.materials[m]; one.texture == scene.photo->texture && one.height == 1000 && std::abs(one.width - scene.photo->aspect * 1000) < 1e-6 && one.color.a == 255 && !one.colorize && !one.isTinted())
                    material = m;
            if (material == NONE)
            {
                Material one;
                one.name = model.freeMaterialName(scene.name);
                one.texture = scene.photo->texture;
                one.width = scene.photo->aspect * 1000;
                one.height = 1000;
                if (image)
                    one.color = image->mean();
                one.color.a = 255;
                material = model.materials.add(std::move(one));
            }
            Mesh& to = document.mesh();
            for (const Seen& one : seen)
            {
                FaceLook& look = to.faces[one.face].look;
                (one.back ? look.back : look.front) = material;
                (one.back ? look.backPlacement : look.frontPlacement) = one.placement;
            }
        });
        return static_cast<int>(seen.size());
    }

    Pictures picturesOf(const Model& model, const Style& style)
    {
        Pictures some;
        for (const Watermark& mark : style.watermarks)
            if (const auto at = model.textures.find(mark.texture); at != model.textures.end())
                some.insert(*at);
        return some;
    }
}
