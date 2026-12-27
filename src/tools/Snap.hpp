// SPDX-License-Identifier: MIT
#pragma once

#include <deque>

#include "tools/View.hpp"

namespace sketch
{
    namespace colors
    {
        inline constexpr Color RED{214, 40, 40, 255}, GREEN{30, 150, 50, 255}, BLUE{40, 80, 220, 255}, MAGENTA{200, 40, 190, 255}, VIOLET{150, 70, 215, 255}, CYAN{0, 160, 190, 255}, BLACK{0, 0, 0, 255},
            ORANGE{240, 140, 20, 255}, PREVIEW{105, 105, 105, 255};
    }
    /// The color of the axis along which something lies; black for none.
    [[nodiscard]] Color colorAlong(const Transform& axes, Vec3 direction);

    /// A point in the model that the mouse means.
    struct Snap
    {
        enum class Kind
        {
            Free,  ///< on the ground or another plane, for want of anything better
            Plane, ///< on the plane that a tool works in
            Face,
            Edge,
            Guide,
            Direction, ///< on a line from the point before: along an axis, an edge or at a right angle to one
            Aligned,   ///< on a line from a point that the mouse visited
            Intersection,
            Midpoint,
            Center,
            GuidePoint,
            Origin,
            Endpoint,
        };
        Kind kind = Kind::Free;
        Vec3 point;
        std::string tip; ///< what to call it, or empty
        Color color = colors::BLACK;
        /// The line that led here, from its beginning.
        std::optional<Vec3> from;
        Vec3 direction; ///< of that line, or of the edge
        /// Another line that leads here, from a point that the mouse visited.
        struct Trace
        {
            Vec3 from;
            Color color;
        };
        std::optional<Trace> trace = {};
        std::optional<Plane> plane; ///< of the face
        Id face = NONE;             ///< in the open group
        std::optional<std::pair<Vec3, Vec3>> edge = {}; ///< the ends of the edge
        bool refers = false;        ///< to a place elsewhere in the model, which says how far to go
        /// Whether only the hand says how far it is, so that the distance may be rounded.
        [[nodiscard]] bool isLoose() const { return !refers && (kind == Kind::Free || kind == Kind::Plane || kind == Kind::Face || kind == Kind::Direction); }
        [[nodiscard]] bool isPoint() const { return kind >= Kind::Intersection; }
    };

    /// A restriction that stays while the mouse goes elsewhere.
    struct Lock
    {
        enum class Kind { Line, Plane };
        Kind kind = Kind::Line;
        Vec3 point, direction; ///< of the line, or the normal of the plane
        Color color = colors::BLACK;
        std::string name;
    };

    /// Finds what the user points at. It remembers the points and edges visited last, from which it offers lines.
    class Inference
    {
    public:
        struct Request
        {
            Vec2 pixel;
            std::optional<Vec3> base; ///< the point before, from which directions are offered
            std::optional<Lock> lock;
            std::optional<Plane> plane; ///< where to go if there is nothing else, instead of the ground
            bool planeOnly = false;     ///< everything is brought onto that plane
            Transform axes;             ///< whose directions are red, green and blue
            bool edges = true;          ///< whether to look at edges and points at all
            /// Where lines from other points may lead away from the plane that is meant.
            enum class Air { Anywhere, AxisPlanes, Never };
            Air air = Air::Anywhere;
            bool aligns = false; ///< offers lines from other points also where `planeOnly` holds
        };
        [[nodiscard]] Snap find(const View& view, const Request& request);
        void forget();

    private:
        void visit(Vec3 point);
        std::deque<Vec3> points_;
        std::optional<Vec3> edge_; ///< direction of the edge visited last
        std::vector<Vec3> ends_;   ///< of that edge
    };

    /// The plane in which a point is meant when the mouse is over nothing: the one of the ground, or an upright one where
    /// the ground is seen from the side.
    [[nodiscard]] Plane planeBehind(const Projection& projection, Vec2 pixel, Vec3 through, const Transform& axes);
}
