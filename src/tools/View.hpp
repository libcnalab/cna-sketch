// SPDX-License-Identifier: MIT
#pragma once

#include <limits>
#include <algorithm>
#include <functional>
#include <memory>
#include <unordered_map>

#include "core/Document.hpp"
#include "core/Openings.hpp"

namespace sketch
{
    /// A definition prepared for being looked through: flat lists with boxes around their parts.
    struct Shape
    {
        struct FaceShape
        {
            Id id;
            Plane plane;
            Box box;
            std::vector<Vec3> corners; ///< of triangles, beside the openings
            bool cut = false;          ///< whether there are any
        };
        struct EdgeShape
        {
            Id id;
            Vec3 a, b;
        };
        std::vector<FaceShape> faces;
        std::vector<EdgeShape> edges;
        std::vector<Vec3> centers; ///< of circles and arcs
        Box box;                   ///< without what is in instances
        /// Faces are in the order of their numbers.
        [[nodiscard]] const FaceShape& face(Id id) const { return *std::ranges::lower_bound(faces, id, {}, &FaceShape::id); }
    };

    /// Keeps the shapes of definitions as long as these do not change.
    class Shapes
    {
    public:
        [[nodiscard]] const Shape& of(const Model& model, const Definition& definition);
        /// Corners of the triangles of a face beside its openings.
        [[nodiscard]] const std::vector<Vec3>& corners(const Model& model, const Definition& definition, Id face);
        /// Forgets what @p model does not use any more.
        void sweep(const Model& model);
        [[nodiscard]] std::size_t size() const { return shapes_.size(); }

    private:
        std::unordered_map<std::uint64_t, std::unique_ptr<Shape>> shapes_;
    };

    /// What is shown while a group is open.
    struct Surroundings
    {
        bool hideRest = false, hideSimilar = false;
        double fadeRest = 0.55, fadeSimilar = 0.35; ///< how far towards the background, 0 to 1
        bool componentAxes = false;                 ///< whether the axes of each component are shown
    };

    /// A definition in its place in the model.
    struct Place
    {
        enum class Where { Active, Inside, Outside }; ///< the open group, inside one of its instances, anywhere else
        Id definition = Model::ROOT;
        Transform world;
        Transform shadow;         ///< the same as the sun sees it
        bool castsShadows = true, receivesShadows = true;
        bool turnedToSun = false; ///< whether that is something else
        Where where = Where::Active;
        bool similar = false;     ///< for Outside: another instance of what is open
        Id instance = NONE;       ///< for Inside: the instance in the open group
        Id material = NONE;       ///< of the instances around it, for faces without their own
        std::vector<Plane> cuts;  ///< what is in front of one of these is cut away
        bool hiddenShown = false; ///< it or something around it is hidden and only shown as hidden geometry
    };

    /// Goes through everything that is shown: the model, its groups and theirs.
    void walk(const Document& document, const Camera& camera, Surroundings surroundings, const std::function<void(const Place&)>& visit);
    /// Where an instance is; one that faces the camera is turned to it.
    [[nodiscard]] Transform placeOf(const Instance& instance, const Definition& definition, const Transform& parent, const Camera& camera);
    [[nodiscard]] bool isShown(const Model& model, const Edge& edge);
    [[nodiscard]] bool isShown(const Model& model, const Face& face);
    [[nodiscard]] bool isShown(const Model& model, const Guide& guide);
    [[nodiscard]] bool isShown(const Model& model, const Note& note);
    [[nodiscard]] bool isShown(const Model& model, const Dimension& dimension);
    [[nodiscard]] bool isShown(const Model& model, const Section& section);

    struct FaceHit
    {
        Place place;
        Id face = NONE;
        Vec3 point;
        double distance = 0;
        Plane plane; ///< in the model
        [[nodiscard]] bool isActive() const { return place.where == Place::Where::Active; }
    };
    struct EdgeHit
    {
        Place place;
        Id edge = NONE;
        Vec3 a, b, point; ///< in the model
        double pixels = 0;
        [[nodiscard]] bool isActive() const { return place.where == Place::Where::Active; }
    };

    /// The model as it is seen: finds what is under the mouse. Made anew for every question, it only collects what is shown.
    class View
    {
    public:
        View(const Document& document, const Projection& projection, Shapes& shapes, Surroundings surroundings = {});

        [[nodiscard]] std::optional<FaceHit> faceAlong(const Ray& ray) const;
        [[nodiscard]] std::optional<FaceHit> faceAt(Vec2 pixel) const { return faceAlong(projection_.ray(pixel)); }
        /// The nearest face of the open group, through everything else.
        [[nodiscard]] std::optional<FaceHit> activeFaceAt(Vec2 pixel) const;
        /// Edges near a pixel, the nearest first, whether something hides them or not. @param soft those that are not seen, too
        [[nodiscard]] std::vector<EdgeHit> edgesNear(Vec2 pixel, double radius, bool soft = false) const;
        /// Whether no face hides a point.
        [[nodiscard]] bool isVisible(Vec3 p) const;
        [[nodiscard]] const std::vector<Place>& places() const { return places_; }
        [[nodiscard]] const Projection& projection() const { return projection_; }
        [[nodiscard]] const Document& document() const { return document_; }
        [[nodiscard]] const Shape& shape(const Place& place) const { return shapes_.of(document_.model(), document_.model().definition(place.definition)); }

        /// What a click at a pixel means: an entity of the open group.
        [[nodiscard]] std::optional<Entity> pick(Vec2 pixel) const;
        /// Everything in a rectangle on the screen; with @p touching also what is only partly inside.
        [[nodiscard]] Selection pickRectangle(Vec2 a, Vec2 b, bool touching) const;

    private:
        [[nodiscard]] std::optional<FaceHit> hit(const Ray& ray, bool activeOnly, double anyBefore = -std::numeric_limits<double>::infinity()) const;
        const Document& document_;
        Projection projection_;
        Shapes& shapes_;
        std::vector<Place> places_;
    };

    /// Where a note is on the screen, and how large; the same for drawing and for picking.
    struct LabelBox
    {
        Vec2 at, size;
        double angle = 0; ///< turned around its middle, clockwise as it is seen
        bool toRight = false; ///< its lines end below each other: it stands to the left of what it is about
        [[nodiscard]] Vec2 middle() const { return at + size * 0.5; }
        /// A place as it would be if the box was not turned.
        [[nodiscard]] Vec2 turnedBack(Vec2 p) const
        {
            const Vec2 d = p - middle();
            const double c = std::cos(angle), s = std::sin(angle);
            return middle() + Vec2{d.x * c + d.y * s, d.y * c - d.x * s};
        }
        [[nodiscard]] bool contains(Vec2 p) const
        {
            const Vec2 q = turnedBack(p);
            return q.x >= at.x && q.y >= at.y && q.x <= at.x + size.x && q.y <= at.y + size.y;
        }
    };
    [[nodiscard]] Vec2 labelSize(const std::string& text, double height = 13, const std::string& font = "");
    /// Whoever can draw letters says how wide a line of them is; until then it is guessed.
    void measureLinesWith(std::function<double(const std::string& line, double height, const std::string& font)> measure);
    /// Where the line of a text ends, in the model. @param scale pixels of the projection for one of the user interface
    [[nodiscard]] std::optional<Vec3> textEndOf(const Note& note, const Transform& world, const Projection& projection, double scale = 1);
    /// The last part of that line is level: so long it is, in pixels, to the right or, below 0, to the left.
    inline constexpr double LEVEL_PART = 14;
    [[nodiscard]] double levelPartOf(const Note& note, const Transform& world, const Projection& projection, double scale = 1);
    [[nodiscard]] std::optional<LabelBox> labelOf(const Note& note, const Transform& world, const Projection& projection, const Notation& notation);
    [[nodiscard]] std::optional<LabelBox> labelOf(const Dimension& dimension, const Transform& world, const Projection& projection, const Model& model);
    /// Whether its line is long enough, and not seen too much from its end, for what the model wants to be shown.
    [[nodiscard]] bool isLegible(const Dimension& dimension, const Transform& world, const Projection& projection, const Notation& notation);
    /// The line with the number, in the model.
    [[nodiscard]] std::pair<Vec3, Vec3> lineOf(const Dimension& dimension, const Transform& world);
    [[nodiscard]] std::string textOf(const Dimension& dimension, const Transform& world, const Units& units);
    /// The four corners of what is drawn for a section plane.
    [[nodiscard]] std::array<Vec3, 4> cornersOf(const Section& section);
    /// The head of an arrow that is as long as @p way, to be seen from everywhere: corners of triangles.
    [[nodiscard]] std::vector<Vec3> arrowHead(Vec3 from, Vec3 way);
}
