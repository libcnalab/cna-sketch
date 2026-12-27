// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

#include "core/Math.hpp"
#include "core/Placement.hpp"

namespace sketch
{
    using Id = std::uint32_t;
    inline constexpr Id NONE = 0xffffffffU;

    /// Storage whose elements keep their index while others come and go.
    template <typename T>
    class Slots
    {
    public:
        Id add(T value)
        {
            ++count_;
            if (!free_.empty())
            {
                const Id id = free_.back();
                free_.pop_back();
                items_[id] = std::move(value);
                return id;
            }
            items_.emplace_back(std::move(value));
            return static_cast<Id>(items_.size() - 1);
        }
        void remove(Id id)
        {
            if (!has(id))
                return;
            items_[id].reset();
            free_.push_back(id);
            --count_;
        }
        [[nodiscard]] bool has(Id id) const { return id < items_.size() && items_[id].has_value(); }
        [[nodiscard]] const T& operator[](Id id) const { return *items_[id]; }
        [[nodiscard]] T& operator[](Id id) { return *items_[id]; }
        [[nodiscard]] std::size_t size() const { return count_; }
        [[nodiscard]] bool empty() const { return count_ == 0; }
        /// One more than the largest index in use.
        [[nodiscard]] Id bound() const { return static_cast<Id>(items_.size()); }
        void clear() { *this = {}; }

        /// The indices in use, in ascending order. Elements may be removed, not added, while going through them.
        class Ids
        {
        public:
            struct Iterator
            {
                using iterator_category = std::input_iterator_tag;
                using value_type = Id;
                using difference_type = std::ptrdiff_t;
                using pointer = const Id*;
                using reference = Id;
                const Slots* slots;
                Id id;
                Id operator*() const { return id; }
                Iterator& operator++()
                {
                    ++id;
                    skip();
                    return *this;
                }
                void skip()
                {
                    while (id < slots->items_.size() && !slots->items_[id])
                        ++id;
                }
                bool operator==(const Iterator& o) const { return id == o.id; }
            };
            explicit Ids(const Slots& slots) : slots_(slots) {}
            [[nodiscard]] Iterator begin() const
            {
                Iterator i{&slots_, 0};
                i.skip();
                return i;
            }
            [[nodiscard]] Iterator end() const { return {&slots_, static_cast<Id>(slots_.items_.size())}; }
            /// A list of its own, for changing the elements meanwhile.
            [[nodiscard]] std::vector<Id> list() const { return std::vector<Id>(begin(), end()); }

        private:
            const Slots& slots_;
        };
        [[nodiscard]] Ids ids() const { return Ids(*this); }

    private:
        std::vector<std::optional<T>> items_;
        std::vector<Id> free_;
        std::size_t count_ = 0;
    };

    /// Whether something is hidden: now, and in which scenes, a bit for each (see Scene::mark). As a value it is what holds now;
    /// what is made out of something hidden inherits both.
    struct Hiding
    {
        constexpr Hiding(bool hidden = false) : now(hidden) {}
        constexpr Hiding& operator=(bool hidden)
        {
            now = hidden;
            return *this;
        }
        constexpr operator bool() const { return now; }
        friend constexpr bool operator==(const Hiding& a, const Hiding& b) { return a.now == b.now; }
        bool now;
        std::uint64_t scenes = 0;
    };

    struct Vertex
    {
        Vec3 position;
        std::vector<Id> edges;
    };

    struct Edge
    {
        Id a = NONE, b = NONE;
        std::vector<Id> faces;
        Id layer = 0;
        Id material = NONE;
        Id curve = NONE; ///< the arc or circle it is a part of
        bool soft = false, smooth = false;
        Hiding hidden = {};
        [[nodiscard]] Id other(Id vertex) const { return vertex == a ? b : a; }
    };

    using Loop = std::vector<Id>; ///< vertices; the last is joined to the first

    /// What a face carries besides its shape.
    struct FaceLook
    {
        Id front = NONE, back = NONE; ///< materials; none is the default one
        Id layer = 0;
        Hiding hidden = {};
        bool castsShadows = true, receivesShadows = true;
        /// Where the texture lies. Empty: it begins at the origin.
        std::optional<Placement> frontPlacement, backPlacement;
        friend bool operator==(const FaceLook&, const FaceLook&) = default;
    };

    /// Where three points of a texture lie on a face, seen from one of its sides: its beginning, below and left, and what is
    /// 1000 mm to the right and above.
    struct TexturePins
    {
        Vec3 origin, right, up;
        friend bool operator==(const TexturePins&, const TexturePins&) = default;
    };
    [[nodiscard]] TexturePins pinsOf(const Plane& plane, const std::optional<Placement>& placement, bool back);
    /// The opposite; nothing if the three are on one line. A placement with perspective has no such pins, only a straight() one.
    [[nodiscard]] std::optional<Placement> placementOf(const Plane& plane, const TexturePins& pins, bool back);

    struct Face
    {
        Plane plane; ///< the normal points out of the front side
        Loop outer;  ///< counter-clockwise seen from the front
        std::vector<Loop> holes;
        FaceLook look;
    };
    /// The point as a Placement counts it.
    [[nodiscard]] inline Vec2 onPlane(const PlaneFrame& frame, Vec3 p) { return {dot(p, frame.u), dot(p, frame.v)}; }

    /// A chain of edges that is one thing to the user: an arc, a circle, a polygon or a line drawn by hand.
    struct Curve
    {
        enum class Kind : std::uint8_t { Freehand, Arc, Circle, Polygon };
        Kind kind = Kind::Freehand;
        Vec3 center, normal = Z_AXIS;
        double radius = 0;
        int segments = 0;
    };

    /// The edges and faces of one group, component or of the model itself, with the rules that make them stick together:
    /// an edge that crosses another splits it, a closed flat loop gets a face, an edge across a face divides it, and
    /// faces without the edge between them are one.
    ///
    /// Copying a mesh is how the history keeps the state before a change.
    class Mesh
    {
    public:
        Slots<Vertex> vertices;
        Slots<Edge> edges;
        Slots<Face> faces;
        Slots<Curve> curves;

        [[nodiscard]] bool empty() const { return edges.empty() && faces.empty(); }
        [[nodiscard]] Vec3 position(Id vertex) const { return vertices[vertex].position; }
        [[nodiscard]] std::pair<Vec3, Vec3> ends(Id edge) const { return {position(edges[edge].a), position(edges[edge].b)}; }
        [[nodiscard]] double edgeLength(Id edge) const;
        [[nodiscard]] Id findVertex(Vec3 p, double tolerance = TOLERANCE) const;
        [[nodiscard]] Id findEdge(Id a, Id b) const;
        [[nodiscard]] std::vector<Vec3> points(const Loop& loop) const;
        [[nodiscard]] std::vector<Id> loopEdges(const Loop& loop) const;
        /// All edges around a face, those of its holes last.
        [[nodiscard]] std::vector<Id> faceEdges(Id face) const;
        /// The area without the holes.
        [[nodiscard]] double area(Id face) const;
        [[nodiscard]] bool faceContains(Id face, Vec3 p, bool withBorder = true) const;
        /// Corners of triangles, three each, in the order of the front.
        [[nodiscard]] std::vector<Vec3> triangles(Id face) const;
        /// The same with the vertices instead of their places.
        [[nodiscard]] std::vector<Id> triangleVertices(Id face) const;
        [[nodiscard]] Box bounds() const;
        [[nodiscard]] Box faceBounds(Id face) const;
        /// Everything that hangs together with an edge or face through common vertices.
        void connected(std::set<Id>& someEdges, std::set<Id>& someFaces) const;
        /// Whether the faces close a volume: every edge has exactly two faces and there are no loose edges.
        [[nodiscard]] bool isSolid() const;
        /// Of a solid; 0 for anything else.
        /// Hollows are not counted.
        [[nodiscard]] double volume() const;
        /// What hangs together.
        struct Part
        {
            std::set<Id> faces;
            double volume; ///< of what the faces enclose, never negative
            int depth;     ///< how many other parts it lies in
        };
        /// For solid bodies only.
        [[nodiscard]] std::vector<Part> parts() const;

        /// What a change made or touched.
        struct Change
        {
            std::vector<Id> edges; ///< along the lines that were asked for, new or already there
            std::vector<Id> faces; ///< new ones
        };
        struct Drawing
        {
            /// The side from which new faces should show their front; without a direction the front of a face on the
            /// ground is below, as the bottom of what will stand there.
            std::optional<Vec3> viewDirection;
            bool makeFaces = true;
            Id curve = NONE;
            Id layer = 0;
            bool soft = false, smooth = false;
        };
        /// Draws straight lines from each point to the next, joined to everything that is there.
        Change addPath(std::span<const Vec3> points, bool closed, const Drawing& drawing);
        Change addPath(std::initializer_list<Vec3> points, bool closed = false) { return addPath(std::span(points.begin(), points.size()), closed, Drawing{}); }
        /// The same for lines that need not hang together. All at once is much faster than one after another.
        Change addLines(std::span<const std::pair<Vec3, Vec3>> lines, const Drawing& drawing);
        /// Splits an edge at a point on it; returns the vertex there.
        Id splitEdge(Id edge, Vec3 at);
        /// Looks for closed flat loops along these edges and makes or divides faces.
        std::vector<Id> findFaces(const std::vector<Id>& along, const Drawing& drawing);

        /// Erases as the Eraser does: with an edge go the faces that it bounds, but two faces in one plane become one.
        void erase(const std::vector<Id>& someEdges, const std::vector<Id>& someFaces);
        void reverse(Id face);
        /// How the texture lies on a side as it is shown: without perspective if part of the face would be behind its horizon.
        [[nodiscard]] Placement shownPlacement(const Face& face, bool back) const;
        /// Turns the faces that hang together with this one so that all fronts are on the same side as its front.
        void orientLike(Id face);

        /// Moves a face along its normal; what is swept gets sides, and what lies in the plane of a side grows or shrinks with it.
        /// @return the moved face, or NONE if it was used up
        Id pushPull(Id face, double by, bool keepStart = false);
        /// What sweep() is going to do.
        struct Sweep
        {
            std::string problem;     ///< why it cannot be done; empty if it can
            std::vector<Vec3> path;  ///< from where the profile is
            std::vector<char> soft;
            std::vector<Vec3> profile;
            std::vector<std::size_t> next;           ///< for every corner of the profile the one after it
            std::vector<std::vector<Vec3>> sections; ///< the profile at every corner of the path
        };
        [[nodiscard]] Sweep planSweep(Id face, std::vector<Vec3> path, bool closed, std::vector<char> soft) const;
        /// Carries a face along a path, which makes a pipe, a moulding or a body of revolution. Of a body, whose wall the face
        /// is a piece of, it adds or cuts away. The path may be anywhere; the face is carried from its beginning, or from
        /// where a closed path passes it.
        /// @param soft for every point of the path whether the surface is smooth there
        /// @return what is in the way, for the user; empty when it is done
        std::string sweep(Id face, std::vector<Vec3> path, bool closed, std::vector<char> soft);
        /// How far a face can be pushed inwards until it meets another face of its body, be it the other side or a sloped one. It is
        /// 0 if a face next to it goes back below it.
        [[nodiscard]] std::optional<double> pushLimit(Id face) const;

        /// Moves vertices and mends what is around: edges that have become points go, points that have become one are
        /// joined, faces that are no longer flat are folded.
        /// @param turned faces whose loops the caller has reversed: they get a new plane even if nothing of them moves
        void moveVertices(const std::map<Id, Vec3>& to, const std::set<Id>& turned = {});
        /// Applies a transformation to everything.
        void transform(const Transform& by);

        /// Copies what is chosen of another mesh into this one and joins it to what is there.
        Change insert(const Mesh& other, const Transform& at, bool sticky = true);
        /// Those edges and faces alone, with the edges of the faces.
        [[nodiscard]] Mesh extract(const std::set<Id>& someEdges, const std::set<Id>& someFaces) const;

        /// What is wrong with the structure; empty when it is sound. For tests and for files.
        [[nodiscard]] std::vector<std::string> problems() const;
        /// Takes away the faces and edges that cannot be as they are; everything else stays. @return how many
        int repair();

        /// The low level, for reading files. @{
        Id addVertex(Vec3 p);
        Id addEdge(Id a, Id b);
        /// Edges that are missing are made. The plane comes from the outer loop.
        Id addFace(Loop outer, std::vector<Loop> holes, const FaceLook& look = {});
        void removeFace(Id face);
        void removeEdge(Id edge); ///< with the faces that it bounds and the vertices that are left without an edge
        /// @}
        /// Joins two edges that go on straight into one another at a vertex nothing else needs.
        bool heal(Id vertex);
        void dropLooseVertex(Id vertex);

    private:
        struct Cell;
        /// A piece of a plane that is to have a face.
        struct Region
        {
            std::vector<std::vector<Vec3>> loops; ///< even-odd
            FaceLook look;
            Vec3 normal;
            /// Fill: there is a face afterwards. Toggle: there is one where there was none, and none where there was one, as
            /// at the sides of a body that grows or shrinks.
            enum class Mode : std::uint8_t { Fill, Toggle } mode = Mode::Fill;
        };
        struct Seam
        {
            Vec3 from, to;
            bool mayMerge; ///< goes when it only divides one wall
        };
        /// Removes along these lines the edges that bound nothing any more, and those between two pieces of one wall.
        void sweepUp(const std::vector<Seam>& lines);
        [[nodiscard]] Region regionOf(Id face) const;
        /// The pieces into which the edges in a plane divide it.
        [[nodiscard]] std::vector<Cell> cellsOf(const Plane& plane, const PlaneFrame& frame) const;
        /// Makes the faces of a plane anew from its edges. A piece of the plane has a face if it had one, if a region
        /// says so, or if a seed is a part of its outer border.
        std::vector<Id> rebuildPlane(const Plane& plane, const std::vector<Region>& regions, const std::unordered_set<Id>& seeds, const Drawing& drawing);
        /// Those who draw much make one of these first; without it all edges and vertices are looked at for every line.
        struct Index;
        template <typename F>
        void eachVertexNear(const Box& box, const Index* index, const F& visit) const;
        template <typename F>
        void eachEdgeNear(const Box& box, const Index* index, const F& visit) const;
        [[nodiscard]] std::vector<Id> edgesAlong(Vec3 from, Vec3 to, const Index* index = nullptr) const;
        std::vector<Id> insertSegment(Vec3 from, Vec3 to, const Drawing& drawing, Index* index = nullptr);
        Id vertexAt(Vec3 p, Index* index = nullptr);
        Id splitAndJoin(Id edge, Vec3 at, Index* index);
        void unlinkEdge(Id edge);
        void orientNew(Id face, const Drawing& drawing);
        void foldFace(Id face);
        void mergeVertices(Id from, Id into);
        /// Joins a new vertex with the nearest other one, if that is at the same place.
        /// @return the one that is there then
        Id joinWithNear(Id vertex, const Index* index = nullptr);
        /// Those of some vertices that are where another vertex or an edge is.
        [[nodiscard]] std::vector<Id> thoseThatMeet(const std::set<Id>& some) const;
    };
}
