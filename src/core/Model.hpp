// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/Photo.hpp"
#include "core/Camera.hpp"
#include "core/Mesh.hpp"
#include "core/Units.hpp"

namespace sketch
{
    struct Color
    {
        std::uint8_t r = 255, g = 255, b = 255, a = 255;
        friend constexpr bool operator==(Color, Color) = default;
    };

    struct Material
    {
        std::string name;
        Color color; ///< with a texture: its mean colour, for where the texture is not shown
        std::string texture; ///< a name in Model::textures, or empty
        double width = 1000, height = 1000; ///< of one tile of the texture, in millimetres
        std::optional<Color> base = {};     ///< the mean colour of the texture, where color says that it is to look different
        bool colorize = false;              ///< the texture gets the one hue of the colour instead of being turned towards it
        [[nodiscard]] bool isTinted() const { return !texture.empty() && base && (colorize || base->r != color.r || base->g != color.g || base->b != color.b); }
        friend bool operator==(const Material&, const Material&) = default;
    };

    struct Layer
    {
        std::string name;
        bool visible = true;
        Color color{128, 128, 128, 255};
        friend bool operator==(const Layer&, const Layer&) = default;
    };

    /// A group or a component in its place.
    struct Instance
    {
        Id definition = NONE;
        Transform at;
        std::string name;
        Id material = NONE; ///< for faces inside without one of their own
        Id layer = 0;
        Hiding hidden = {};
        bool locked = false;
        bool castsShadows = true, receivesShadows = true; ///< with everything in it
        bool glued = false; ///< sticks to the face on which it lies, if its definition can; see Openings.hpp
    };

    /// A line without ends, or a point, to measure and to snap to.
    struct Guide
    {
        Vec3 point, direction; ///< no direction: a point
        Hiding hidden = {};
        std::optional<Vec3> from = {}; ///< of a point: where it was measured from; a dashed line comes from there
        [[nodiscard]] bool isLine() const { return direction != Vec3{}; }
    };

    /// How the texts and dimensions of a model look.
    struct Notation
    {
        enum class End : std::uint8_t { None, Slash, Dot, Arrow, OpenArrow };
        enum class Place : std::uint8_t { Level, Above, Within, Beyond }; ///< the first as the screen, the others along the line
        End dimensionEnd = End::Arrow, textEnd = End::Arrow;
        Place place = Place::Level;
        int dimensionSize = 13, textSize = 13, screenSize = 13; ///< in pixels
        std::string dimensionFont, textFont, screenFont; ///< names of families; empty: that of the program
        std::optional<Color> dimensionColor, textColor, screenColor; ///< none: what is seen best before the background
        int shortest = 0;   ///< in pixels: dimensions whose line looks shorter are not shown
        int flattest = 0;   ///< in degrees: nor those whose line is seen at a smaller angle
        friend bool operator==(const Notation&, const Notation&) = default;
    };

    /// The letters of a text or a dimension.
    struct Writing
    {
        std::string font;
        int size = 13;
        std::optional<Color> color;
        friend bool operator==(const Writing&, const Writing&) = default;
    };
    /// What one text or dimension has differently from the others of the model.
    struct OwnWriting
    {
        std::optional<std::string> font;
        std::optional<int> size;
        std::optional<Color> color;
        [[nodiscard]] Writing over(const Writing& usual) const { return {font.value_or(usual.font), size.value_or(usual.size), color ? color : usual.color}; }
        friend bool operator==(const OwnWriting&, const OwnWriting&) = default;
    };

    /// A note that points at a place, or one that stands still on the screen.
    struct Note
    {
        std::string text;
        Vec3 anchor, offset; ///< the text is at anchor + offset
        bool onScreen = false;
        Vec2 place; ///< on the screen, from 0 to 1
        Id layer = 0;
        Hiding hidden = {};
        std::optional<Notation::End> end = {}; ///< of the line; none: as usual in the model
        /// What the line does when the view turns: its text stays at its place in the model, or beside the anchor as it is
        /// seen; or there is no line, and the text stays in the model.
        enum class Leader : std::uint8_t { Fixed, View, None };
        Leader leader = Leader::Fixed;
        Vec2 beside = {}; ///< for View: from the anchor to the text, in pixels
        OwnWriting own = {};
        [[nodiscard]] Writing writing(const Notation& of) const { return own.over(onScreen ? Writing{of.screenFont, of.screenSize, of.screenColor} : Writing{of.textFont, of.textSize, of.textColor}); }
    };

    struct Dimension
    {
        /// Of a round dimension b is on the circle, a in its center or opposite to b, and the offset leads from b to the text.
        enum class Kind : std::uint8_t { Linear, Radius, Diameter };
        Vec3 a, b, offset; ///< the line is beside the measured points by the offset
        std::string text;  ///< instead of the length, if not empty; "<>" in it is the length
        Id layer = 0;
        Kind kind = Kind::Linear;
        Hiding hidden = {};
        /// Where the text of a linear one is: in the middle of the line, or beyond one of its ends.
        enum class Where : std::uint8_t { Middle, Start, End };
        Where where = Where::Middle;
        std::optional<Notation::End> end = {};     ///< none: as usual in the model
        std::optional<Notation::Place> place = {}; ///< the same
        OwnWriting own = {};
        [[nodiscard]] Writing writing(const Notation& of) const { return own.over({of.dimensionFont, of.dimensionSize, of.dimensionColor}); }
        [[nodiscard]] Vec3 center() const { return kind == Kind::Diameter ? (a + b) * 0.5 : a; }
    };

    struct Section
    {
        std::string name;
        Plane plane; ///< what is in front of it is cut away
        Vec3 center;
        double size = 1000;
        bool active = false;
        Id layer = 0;
        Hiding hidden = {}; ///< it cuts all the same
    };

    /// The content of the model itself, of a group or of a component.
    struct Definition
    {
        enum class Kind : std::uint8_t { Model, Group, Component };
        Kind kind = Kind::Model;
        std::string name, description;
        Mesh mesh;
        Slots<Instance> instances;
        Slots<Guide> guides;
        Slots<Note> notes;
        Slots<Dimension> dimensions;
        Slots<Section> sections;
        bool facesCamera = false; ///< always turned to the viewer, about the vertical axis
        bool shadowsFaceSun = true; ///< if so: its shadow is that of something turned to the sun
        /// The faces to which a component sticks with the plane of its red and green axes.
        enum class Glue : std::uint8_t { None, Any, Horizontal, Vertical, Sloped };
        Glue glue = Glue::None;
        bool cutsOpening = false; ///< in the face to which it sticks
        bool isPicture = false;   ///< one face with a texture that lies on others: it is seen before what is in its plane
        /// Two definitions with one stamp have the same content, so that what was computed from it can be kept.
        /// Whoever changes a copy calls touch(); Document::edit does.
        std::uint64_t stamp = freshStamp();
        void touch() { stamp = freshStamp(); }
        [[nodiscard]] static std::uint64_t freshStamp();
        [[nodiscard]] bool empty() const { return mesh.empty() && instances.empty() && guides.empty() && notes.empty() && dimensions.empty() && sections.empty(); }
    };

    /// Calls @p what with the Hiding of everything in a definition that can be hidden.
    template <typename D, typename What>
    void forEachHiding(D& d, const What& what)
    {
        for (const Id e : d.mesh.edges.ids())
            what(d.mesh.edges[e].hidden);
        for (const Id f : d.mesh.faces.ids())
            what(d.mesh.faces[f].look.hidden);
        const auto all = [&](auto& slots) {
            for (const Id i : slots.ids())
                what(slots[i].hidden);
        };
        all(d.instances);
        all(d.guides);
        all(d.notes);
        all(d.dimensions);
        all(d.sections);
    }

    /// A picture behind the model or over it, as paper or a logo.
    struct Watermark
    {
        std::string name, texture; ///< a name in Model::textures
        bool inFront = false;
        int opacity = 60; ///< 0 to 100
        enum class Fit : std::uint8_t { Stretch, Whole, Tile, Place };
        Fit fit = Fit::Whole;  ///< over all, as large as fits, side by side, or at a place
        double scale = 0.3;    ///< of the height of the view, for Tile and Place
        double x = 1, y = 1;   ///< for Place: 0 is left and top, 1 right and bottom
        friend bool operator==(const Watermark&, const Watermark&) = default;
    };

    struct Style
    {
        enum class Faces : std::uint8_t { Wireframe, HiddenLine, Shaded, Textured, Monochrome };
        Faces faces = Faces::Textured;
        bool xray = false, edges = true, backEdges = false, profiles = true, depthCue = false, extension = false, endpoints = false, jitter = false;
        int profileWidth = 2, extensionLength = 6, depthCueWidth = 4;
        enum class EdgeColors : std::uint8_t { Same, ByMaterial, ByAxis };
        EdgeColors edgeColors = EdgeColors::Same;
        Color edge{0, 0, 0, 255}, front{255, 255, 255, 255}, back{164, 178, 187, 255}, background{255, 255, 255, 255}, sky{172, 200, 222, 255}, ground{150, 160, 140, 150};
        bool showSky = true;
        bool showGround = false, groundFromBelow = true; ///< a plane that covers what is on its other side; how much of it says ground.a
        bool showAxes = true, showGuides = true, showHidden = false, showSections = true, sectionCuts = true, colorByLayer = false;
        bool transparency = true; ///< otherwise glass is shown as if one could not see through it
        int endpointLength = 9, sectionCutWidth = 3;
        Color selected{30, 90, 240, 255}, locked{210, 40, 40, 255}, guides{60, 60, 60, 255}, inactiveSection{130, 130, 130, 255}, activeSection{225, 125, 20, 255}, sectionCut{0, 0, 0, 255};
        bool showWatermarks = true;
        std::vector<Watermark> watermarks; ///< the first is the farthest
        friend bool operator==(const Style&, const Style&) = default;
    };
    /// A style that is kept in the model or comes from a collection.
    struct NamedStyle
    {
        std::string name, description;
        Style style;
        friend bool operator==(const NamedStyle&, const NamedStyle&) = default;
    };
    /// The parts that a style is mixed of.
    enum class StylePart : std::uint8_t { Edges, Faces, Background, Watermarks, Modeling };
    /// Takes one part of a style from another.
    void mix(Style& into, const Style& from, StylePart part);

    /// What can be read on a background: black, or nearly white.
    [[nodiscard]] constexpr Color inkOn(Color background)
    {
        return background.r * 0.3 + background.g * 0.59 + background.b * 0.11 > 110 ? Color{0, 0, 0, 255} : Color{240, 244, 250, 255};
    }

    struct Shadows
    {
        bool shown = false, onFaces = true, onGround = true, useSunForShading = false;
        bool fromEdges = false; ///< also from lines that belong to no face
        int month = 11, day = 8, minute = 13 * 60 + 30; ///< minutes after midnight, local time
        double latitude = 50.08, longitude = 14.43, zone = 1; ///< degrees; hours to the east of UTC
        double north = 0;                                     ///< degrees from the green axis, clockwise
        int light = 80, dark = 45;                            ///< 0 to 100
        friend bool operator==(const Shadows&, const Shadows&) = default;
    };

    struct Fog
    {
        bool shown = false, useBackground = true;
        double from = 0, to = 1; ///< of the distance to the farthest part of the model
        Color color{255, 255, 255, 255};
        friend bool operator==(const Fog&, const Fog&) = default;
    };

    using Bytes = std::vector<std::uint8_t>;

    /// A view that is kept under a name.
    struct Scene
    {
        std::string name, description;
        Camera camera;
        Style style;
        Shadows shadows;
        Fog fog;
        std::vector<Id> hiddenLayers;
        Id activeSection = NONE; ///< of the model itself
        bool keepsCamera = true, keepsStyle = true, keepsShadows = true, keepsLayers = true, keepsSections = true, keepsAxes = true;
        bool keepsHidden = false; ///< what is hidden, in all groups; see mark
        static constexpr int MARKS = 64;
        int mark = -1; ///< the bit of this scene in Hiding::scenes; none: nothing is known about it
        Transform axes;
        bool inAnimation = true;
        std::shared_ptr<const Bytes> picture; ///< a small PNG of what it shows; may be missing
        std::optional<PhotoMatch> photo;      ///< which the camera of the scene is matched to
    };

    /// Everything that is saved and that the history takes back. Copying one is cheap: what is large is shared.
    struct Model
    {
        Model();
        static constexpr Id ROOT = 0;

        Slots<std::shared_ptr<const Definition>> definitions; ///< the first is the model itself
        Slots<Material> materials;
        std::map<std::string, std::shared_ptr<const Bytes>> textures; ///< picture files as they were
        Slots<Layer> layers; ///< the first is always there
        Id activeLayer = 0;
        std::vector<Scene> scenes;
        Style style;                            ///< how it is shown now
        std::vector<NamedStyle> styles{{"Default", "White faces, light gray backs and a sky", {}}}; ///< never empty
        std::size_t activeStyle = 0;            ///< the one that style began as
        Shadows shadows;
        Fog fog;
        Units units;
        Notation notation;
        Transform axes; ///< where red, green and blue are; turned and moved only
        std::string title, description;
        double sceneSeconds = 2, sceneDelay = 1; ///< of the animation

        [[nodiscard]] const Definition& definition(Id id) const { return *definitions[id]; }
        [[nodiscard]] const Definition& root() const { return *definitions[ROOT]; }
        /// Of everything inside, in the coordinates of the definition.
        [[nodiscard]] Box bounds(Id definition = ROOT, bool visibleOnly = false) const;
        [[nodiscard]] bool isLayerVisible(Id layer) const { return !layers.has(layer) || layers[layer].visible; }
        /// How many instances of a definition there are, everywhere.
        [[nodiscard]] int uses(Id definition) const;
        /// Whether @p inner is in @p outer, at any depth, or the same.
        [[nodiscard]] bool isWithin(Id inner, Id outer) const;
        [[nodiscard]] std::string freeDefinitionName(const std::string& wanted) const;
        [[nodiscard]] std::string freeMaterialName(const std::string& wanted) const;
        [[nodiscard]] Id findMaterial(const std::string& name) const;
        /// Removes the contents of groups that are not there any more.
        void dropUnusedGroups();
        /// Those that something is on, and the active one.
        [[nodiscard]] std::set<Id> usedLayers() const;
        /// Removes definitions, materials and textures that nothing uses. @return how many
        int purge(bool components, bool someMaterials, bool someLayers);
    };
}
