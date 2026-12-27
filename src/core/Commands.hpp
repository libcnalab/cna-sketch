// SPDX-License-Identifier: MIT
#pragma once

#include <optional>

#include "core/Document.hpp"

/// What the menus do to the selection or to the model. Every function is one operation that can be undone, and does
/// nothing at all where there is nothing to do.
namespace sketch::commands
{
    /// What was copied: entities with everything they refer to, so that they can be put into another model, too.
    struct Clip
    {
        Model model;        ///< where the definitions, materials and layers are looked up
        Definition content; ///< in the coordinates of the group it was copied from
        Transform place;    ///< of that group
        Box box;            ///< of the content
        std::optional<Vec3> grip = {}; ///< the point that is at the mouse when it is put down, if it is known
        [[nodiscard]] bool empty() const { return content.empty(); }
    };

    /// @name Groups and components
    /// @{
    /// Puts the selection into a group or component of its own; returns the instance, which is then selected.
    /// What is to stick to faces gets its axes from the face on which the selection lies, if there is one, and sticks to it.
    Id makeInstance(Document& document, Definition::Kind kind, const std::string& name = {}, const std::string& description = {}, bool facesCamera = false,
                    Definition::Glue glue = Definition::Glue::None, bool cutsOpening = false, bool shadowsFaceSun = true);
    /// What a new component is to be like.
    struct NewComponent
    {
        std::string name, description;
        bool facesCamera = false, shadowsFaceSun = true;
        Definition::Glue glue = Definition::Glue::None;
        bool cutsOpening = false;
        std::optional<Transform> axes = {}; ///< of its own, in the model; otherwise where axesOfNew() puts them
        bool replaces = true;               ///< it takes the place of the selection; otherwise that stays and there is only the component
    };
    /// What suits the selection: an outline within a face opens it, and what belongs to other faces, too, is not taken away.
    [[nodiscard]] NewComponent suggestComponent(const Document& document);
    /// Where its axes will be, in the model.
    [[nodiscard]] Transform axesOfNew(const Document& document, const NewComponent& wanted);
    /// Returns the instance, which is then selected, or NONE if nothing was replaced.
    Id makeComponent(Document& document, const NewComponent& wanted);
    /// Which faces a component sticks to, and whether it opens them. Its instances that lie on one stick to it then.
    void setGluing(Document& document, Definition::Glue glue, bool cutsOpening, Id definition);
    /// Whether something selected sticks to a face, or could stick to the one it lies on.
    [[nodiscard]] bool canUnglue(const Document& document);
    /// Gives the selected groups and components the size they were made with, where their origin is.
    void resetScale(Document& document);
    [[nodiscard]] bool canResetScale(const Document& document);
    /// The one that is selected is as it was made from now on: what it is made of takes the scale over. The others of its kind are seen as
    /// before; it is they that are scaled then.
    void scaleDefinition(Document& document);
    [[nodiscard]] bool canScaleDefinition(const Document& document);
    /// Makes the angles between their directions right again, as rotating and scaling one after the other can bend them.
    void resetSkew(Document& document);
    [[nodiscard]] bool canResetSkew(const Document& document);
    [[nodiscard]] bool canGlue(const Document& document);
    void setGlued(Document& document, bool glued);
    /// Whether something selected can be exploded.
    [[nodiscard]] bool canExplode(const Document& document);
    void explode(Document& document);
    /// Puts an instance into another group, where it stays in its place in the model; it is selected there then.
    /// @param what the instances on the way to it, from the model inwards @param into the same for the group, empty for the model
    /// @return why that cannot be; empty if it was done
    std::string regroup(Document& document, const std::vector<Id>& what, const std::vector<Id>& into);
    /// Gives the selected components a definition of their own.
    void makeUnique(Document& document);
    [[nodiscard]] bool canMakeUnique(const Document& document);
    void setLocked(Document& document, bool locked);
    /// @name How the selected texts and dimensions look; what is not set is as usual in the model
    /// @{
    void changeWriting(Document& document, const std::function<void(OwnWriting&)>& change);
    void setEnds(Document& document, std::optional<Notation::End> end);
    void setPlace(Document& document, std::optional<Notation::Place> place);
    /// @}
    /// Names one group or component of the open group.
    void renameInstance(Document& document, Id instance, const std::string& name);
    void rename(Document& document, Id definition, const std::string& name, const std::string& description);
    /// @}

    /// @name Clipboard
    /// @{
    [[nodiscard]] Clip copy(const Document& document);
    /// A whole model as a component, for putting it into another one.
    [[nodiscard]] Clip clipOf(const Model& model, const std::string& name);
    /// A picture as a group of one face, from the origin 1 mm to the right and as much upwards as its shape says.
    /// @throws std::runtime_error if it is no picture that can be read
    [[nodiscard]] Clip clipOfPicture(const std::string& fileName, const Bytes& file);
    /// The material of a definition that is a picture, or NONE.
    [[nodiscard]] Id pictureIn(const Model& model, Id definition);
    /// Puts a clip into the open group. Belongs into a running operation.
    Selection insert(Document& document, const Clip& clip, const Transform& at);
    void pasteInPlace(Document& document, const Clip& clip);
    /// @}

    /// @name The selection
    /// @{
    /// What is locked is not hidden.
    void setHidden(Document& document, bool hidden);
    /// Whether something selected is locked: it can neither be hidden nor become a part of something else.
    [[nodiscard]] bool isLocked(const Document& document);
    /// What is selected, in a few words for the user: "Face", "3 Edges", "2 Solid Components (5 in the model)".
    [[nodiscard]] std::string selectionName(const Document& document);
    /// Whether the selected faces and instances cast shadows, and whether shadows fall on them.
    void setCastsShadows(Document& document, bool casts);
    void setReceivesShadows(Document& document, bool receives);
    void showAll(Document& document);
    /// One section plane of the open group cuts at a time, or none.
    void activateSection(Document& document, Id section);
    void reverseSections(Document& document);
    void deleteGuides(Document& document);
    void reverseFaces(Document& document);
    /// Makes all fronts of a body look the same way as the front of the selected face.
    void orientFaces(Document& document);
    /// Mirrors about the middle, along red, green or blue (0 to 2) as @p axes says.
    void flip(Document& document, int axis, const Transform& axes);
    enum class Reach : std::uint8_t { BoundingEdges, ConnectedFaces, AllConnected, SameLayer, SameMaterial };
    /// The selection with what belongs to it in this way.
    [[nodiscard]] Selection extended(const Document& document, Reach how);
    /// Of the selected faces, or of all visible ones in the model that are on the layer of the selected ones; in the model.
    [[nodiscard]] double areaOfSelection(const Document& document);
    [[nodiscard]] double areaOnLayer(const Document& document, Id layer);
    /// Divides every selected edge into equal parts. Edges of a curve belong to no curve any more.
    void divide(Document& document, int parts);
    /// One edge, or the edges of one curve, in equal parts. Points are in the coordinates of the open group.
    struct Division
    {
        std::vector<Vec3> path;   ///< the corners of the line as it is; the first once more at the end if it is closed
        std::vector<Vec3> points; ///< where parts begin or end
        double length = 0;        ///< of one part, along its edges
    };
    /// How the selection would be divided. Nothing if it is something else than one edge or curve.
    [[nodiscard]] std::optional<Division> divisionOf(const Document& document, int parts);
    /// Divides it: arcs come of circles and arcs, as evenly made as they were. The first part is selected afterwards.
    bool divideLine(Document& document, int parts);
    /// Makes single edges of the curves of which something is selected.
    void explodeCurves(Document& document);
    /// Puts guide points at the centers of the selected circles, arcs and polygons. @return how many
    std::size_t markCenters(Document& document);
    /// Makes the selected edges soft and smooth, or hard again.
    void setSoft(Document& document, bool soft);
    /// Whether a circle, an arc or a polygon stands for itself, so that it can still get another size or number of segments.
    [[nodiscard]] bool canReshape(const Document& document, Id curve);
    /// The ends of an arc stay where they are, and it stays more or less than a half circle. @return false where it cannot be
    bool reshape(Document& document, Id curve, double radius, int segments);
    /// Whether an edge bounds nothing and has a free end, so that it can get another length.
    [[nodiscard]] bool canStretch(const Document& document, Id edge);
    /// Moves the free end of an edge, the second one if both are. @return false where it cannot be
    bool stretch(Document& document, Id edge, double length);
    /// How long edges are; those of circles and arcs as long as what they stand for.
    [[nodiscard]] double lengthOf(const Mesh& mesh, const std::set<Id>& edges);
    /// From now on the selected circles and arcs give edges between the sides that they are pulled up to.
    void convertToPolygons(Document& document);
    /// The lines in which a section plane cuts what is in the open group, as a group of its own. @return NONE where it cuts nothing
    Id groupFromSlice(Document& document, Id section);
    /// Edges between faces that meet at less than an angle become soft or smooth, the others hard.
    void soften(Document& document, double radians, bool smooth, bool coplanar);
    /// @}

    /// @name Materials
    /// @{
    struct NewMaterial
    {
        Material material;
        Bytes picture; ///< of its texture
    };
    Id addMaterial(Document& document, Material material, const Bytes& picture = {});
    /// Changes one that is there; with a picture also its texture.
    void changeMaterial(Document& document, Id material, const Material& to, const std::optional<Bytes>& picture = std::nullopt);
    /// What had it gets the default one.
    void removeMaterial(Document& document, Id material);
    /// How a texture lies where it was taken from.
    struct TextureSample
    {
        Placement placement;
        Plane plane;
        Transform place; ///< of the group in the model
        bool back = false;
    };
    /// @param sample how the texture lies on faces; without one it begins at the origin
    void paint(Document& document, const Selection& entities, Id material, bool back = false, const std::optional<TextureSample>& sample = std::nullopt);
    /// Paints with a material that is not in the model yet. @return what it is there
    Id paint(Document& document, const Selection& entities, const NewMaterial& material, bool back = false, const std::optional<TextureSample>& sample = std::nullopt);
    /// A material in another colour: its texture is shown in it, too.
    void recolor(Material& material, Color to);
    /// The texture as it came.
    void resetColor(Material& material);
    /// Everything of the open group that has a material.
    [[nodiscard]] Selection havingMaterial(const Document& document, Id material);
    /// Whether something selected has a material that other things have, too: a change of it shows there as well.
    [[nodiscard]] bool isShared(const Document& document, Id material);
    /// Gives what is selected a copy of its material, so that it can be changed without the rest. @return the copy, or NONE
    Id makeUniqueMaterial(Document& document, Id material);
    /// How large everything in the model is that shows a material, in square millimetres.
    [[nodiscard]] double areaOf(const Model& model, Id material);
    /// @}

    /// @name Textures on faces
    /// @{
    /// One of the two sides of a face.
    struct Side
    {
        Id face = NONE;
        bool back = false;
        friend bool operator==(const Side&, const Side&) = default;
    };
    /// The material of a side if it has a texture, else nothing.
    [[nodiscard]] Id texturedMaterial(const Document& document, Side side);
    /// With perspective: as if there was none in the middle of the face.
    [[nodiscard]] TexturePins pinsOf(const Document& document, Side side);
    /// Whether others that get the texture from here are painted as if a projector threw it.
    [[nodiscard]] bool isProjected(const Document& document, Side side);
    void setProjected(Document& document, Side side, bool projected);
    /// Belongs into a running operation. @return whether the texture can lie like this
    bool setPins(Document& document, Side side, const TexturePins& pins);
    void setPlacement(Document& document, Side side, const Placement& placement);
    void resetTexture(Document& document, Side side);
    /// Turns it about the middle of the face, counter-clockwise as it is seen.
    void turnTexture(Document& document, Side side, double degrees);
    void flipTexture(Document& document, Side side, bool upsideDown);
    /// Makes one tile as large as the face.
    void fitTexture(Document& document, Side side);
    /// Cuts what the face shows out of the texture and gives it to the face as a material of its own. @return the material
    Id makeUniqueTexture(Document& document, Side side);
    /// @}

    /// @name Components
    /// @{
    /// What a definition is made of.
    struct Statistics
    {
        int edges = 0, faces = 0, instances = 0, groups = 0, guides = 0, guidePoints = 0, texts = 0, dimensions = 0, sections = 0, curves = 0;
    };
    /// @param nested whether what is in groups and components inside counts, as often as it is there
    [[nodiscard]] Statistics statisticsOf(const Model& model, Id definition, bool nested);
    [[nodiscard]] Selection instancesOf(const Document& document, Id definition);
    /// Puts a component in the place of every selected group and component.
    void replaceSelected(Document& document, const Clip& clip);
    /// Gives a component the content of the one in the clip; its name and its instances stay.
    void replaceContent(Document& document, Id definition, const Clip& clip);
    /// Removes a component with all its instances.
    void removeComponent(Document& document, Id definition);
    /// A definition as a model of its own, as it is kept in a file.
    [[nodiscard]] Model modelOf(const Model& model, Id definition);
    /// @}

    /// @name Styles
    /// @{
    using Pictures = std::map<std::string, std::shared_ptr<const Bytes>>;
    /// Whether the model looks different from the style it is said to have.
    [[nodiscard]] bool isStyleChanged(const Model& model);
    /// Takes a style into the model, unless it is there, and shows it.
    void addStyle(Document& document, NamedStyle style, const Pictures& pictures = {});
    void useStyle(Document& document, std::size_t style);
    /// Keeps what is shown now: in the active style, or in a new one.
    void updateStyle(Document& document);
    void createStyle(Document& document);
    void renameStyle(Document& document, std::size_t style, const std::string& name, const std::string& description);
    /// The last one stays.
    void removeStyle(Document& document, std::size_t style);
    /// Removes all styles but the one that is shown.
    void purgeStyles(Document& document);
    void mixStyle(Document& document, const Style& from, const Pictures& pictures, const std::vector<StylePart>& parts);
    void addWatermark(Document& document, const std::string& name, const Bytes& picture, bool inFront);
    /// The pictures that a style needs.
    [[nodiscard]] Pictures picturesOf(const Model& model, const Style& style);
    /// @}

    /// @name Layers
    /// @{
    Id addLayer(Document& document);
    void changeLayer(Document& document, Id layer, const Layer& to);
    void activateLayer(Document& document, Id layer);
    /// The one that is drawn on stays visible.
    void showLayers(Document& document, const std::set<Id>& layers, bool visible);
    /// The first layer cannot be removed. @param into where what is on them moves; NONE: it goes, too
    void removeLayers(Document& document, std::set<Id> layers, Id into);
    void moveToLayer(Document& document, Id layer);
    /// @}

    /// Applies @p change to everything about how the model is shown, as one operation.
    void change(Document& document, const std::string& name, const std::function<void(Model&)>& change);
    void purge(Document& document);
    /// Takes away faces and edges that cannot be as they are. @return how many
    int repair(Document& document);

    /// @name Scenes
    /// @{
    /// Everything about the present view, under a name.
    [[nodiscard]] Scene sceneOf(const Document& document, const Camera& camera, const std::string& name);
    /// Lets a scene of the model keep what is hidden at the moment. Of more than Scene::MARKS scenes the last ones cannot.
    void keepHidden(Model& model, std::size_t scene);
    /// Adds a scene that is matched to a photograph. @return which it is; throws std::runtime_error if this is no picture
    std::size_t addPhoto(Document& document, const std::string& name, const Bytes& picture, Scene scene);
    /// Paints faces of the open group with the photograph of a scene, each as if it was thrown there from its camera: the
    /// side that is seen from there. @return how many can be seen from there at all
    int projectPhoto(Document& document, const std::vector<Id>& faces, const Scene& scene);
    /// Shows the model as a scene keeps it, except for the camera. This is looking, not changing: there is nothing to undo.
    void show(Document& document, const Scene& scene);
    /// What a scene can take over from the present view.
    struct SceneParts
    {
        bool camera = true, style = true, shadows = true, layers = true, hidden = true, sections = true, axes = true;
    };
    /// Also what the scenes do not use at the moment, except for what is hidden. A scene with a photograph stays where that was taken.
    void updateScenes(Document& document, const std::set<std::size_t>& scenes, const Camera& camera, const SceneParts& parts);
    void removeScenes(Document& document, const std::set<std::size_t>& scenes);
    /// Changes places with the scene before or after it. @return where it is then
    std::size_t moveScene(Document& document, std::size_t scene, bool later);
    /// @}
}
