// SPDX-License-Identifier: MIT
#pragma once

#include <array>

#include "core/Solids.hpp"

/// Ground that goes up and down: faces of which none is over another, mostly triangles with soft edges.
namespace sketch::terrain
{
    using Lines = std::vector<std::pair<Vec3, Vec3>>;

    /// Triangles between points so that they are as little pointed as can be, seen from above, counter-clockwise.
    /// @param lines pairs of points between which there has to be an edge, as far as they do not cross each other
    [[nodiscard]] std::vector<std::array<int, 3>> triangulated(const std::vector<Vec2>& points, const std::vector<std::pair<int, int>>& lines);

    /// Level ground from the origin, in squares that can be bent: each has a soft line across.
    /// Empty if it would have too many of them.
    [[nodiscard]] Mesh grid(double width, double depth, double step);
    /// The ground between lines of equal height, or any others. Empty if they are too few to span something.
    [[nodiscard]] Mesh fromContours(const Lines& lines);

    /// Raises everything around a point, less the farther away it is. @return whether something has moved
    bool smoove(Mesh& mesh, Vec3 center, double radius, double by);
    /// The same along lines; a line may be a single point.
    bool smoove(Mesh& mesh, const Lines& along, double radius, double by);
    /// How far a point is from the nearest of the lines, seen from above.
    [[nodiscard]] double awayFrom(const Lines& lines, Vec3 p);
    /// Draws lines onto the ground straight below or above them. @return how many pieces
    std::size_t drape(Mesh& mesh, const Lines& lines);
    /// Divides triangles into four, and their neighbours so that they still fit. @return whether something was divided
    bool refine(Mesh& mesh, const std::set<Id>& faces);
    /// Puts a vertex onto a face, joined to all of its corners. @return the vertex, or NONE at a border
    Id addPoint(Mesh& mesh, Id face, Vec3 at);
    /// Lets the edge between two triangles go the other way across them. @return the new one, or NONE where it cannot
    Id flip(Mesh& mesh, Id edge);

    using Outline = std::vector<Vec2>;
    /// What a body stands on, seen from above and counter-clockwise: the outlines of its lowest flat faces, else its shadow.
    [[nodiscard]] std::vector<Outline> footprintOf(const std::vector<solids::Flat>& faces);
    /// Presses a footprint into the ground at a height; around it the ground goes there within a distance.
    /// @return why it cannot be done, for the user; empty when it is done
    std::string stamp(Mesh& mesh, const std::vector<Outline>& footprint, double height, double around);
}

/// The same on what the user has: ground is up along the blue axis of the model, however the group lies that it is in.
namespace sketch::commands
{
    /// Level ground as a group. @param at its corner and directions, in the model
    /// @return the group, or NONE if it would have no square or too many
    Id makeGrid(Document& document, const Transform& at, double width, double depth, double step);
    /// The ground between the selected lines, also those in selected groups, as a group.
    /// @return the group, or NONE if they span nothing
    Id makeGround(Document& document);

    /// The mesh of the open group, or of an instance in it, with its place in the model.
    struct Ground
    {
        Id instance = NONE; ///< in the open group, or NONE for what is loose in it
    };
    /// Lets something work on the mesh as it lies in the model. Belongs in an operation.
    void onGround(Document& document, Ground ground, const std::function<void(Mesh&)>& what);
    /// Flat faces of these things with everything in them, in the model.
    [[nodiscard]] std::vector<solids::Flat> facesOf(const Document& document, const Selection& things);
    /// Their lines that are seen; in the model.
    [[nodiscard]] terrain::Lines linesOf(const Document& document, const Selection& things);
}
