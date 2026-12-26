// SPDX-License-Identifier: MIT
#pragma once

#include "core/Model.hpp"

/// Components that stick to faces, and the openings that some of them cut there.
///
/// A component sticks with the plane of its own red and green axes; its blue axis points away from the face. Nothing is
/// changed about the face: the opening is computed whenever the face is shown, picked or measured. That is why the wall
/// is whole again as soon as the window is somewhere else.
namespace sketch
{
    /// Whether a component of this kind sticks to a face with that normal, in the coordinates of the model.
    [[nodiscard]] bool sticksTo(Definition::Glue glue, Vec3 normal);
    /// Axes on a face for what sticks to it: blue is the normal, green points up where the face allows it.
    [[nodiscard]] Transform frameOn(Vec3 point, Vec3 normal);
    /// How a component stands that sticks to nothing yet: doors and windows upright, all else as it was drawn.
    [[nodiscard]] Transform standing(Definition::Glue glue);

    /// The face of @p around that an instance in it sticks to, or NONE.
    [[nodiscard]] Id hostOf(const Model& model, const Definition& around, const Instance& instance);
    /// The same for one that does not stick yet: the face on which it lies with its plane.
    [[nodiscard]] Id faceUnder(const Model& model, const Definition& around, const Instance& instance);
    /// What sticks to one of these faces.
    [[nodiscard]] std::vector<Id> stuckTo(const Model& model, const Definition& around, const std::set<Id>& faces);

    /// The outline of what a component cuts, as loops in the plane of its red and green axes. Its own edges in that plane
    /// say what it is; where there are none, those of the groups in it do.
    [[nodiscard]] std::vector<std::vector<Vec3>> outlineOf(const Model& model, Id definition);

    /// A piece of a face that is left beside the openings.
    struct Piece
    {
        std::vector<Vec3> outer; ///< counter-clockwise seen from the front of the face
        std::vector<std::vector<Vec3>> holes;
    };
    /// Those faces that have openings, with what is left of them, which may be nothing.
    [[nodiscard]] std::map<Id, std::vector<Piece>> cutFaces(const Model& model, const Definition& definition);
    /// Corners of triangles, three each, in the order of the front.
    [[nodiscard]] std::vector<Vec3> trianglesOf(const std::vector<Piece>& pieces, const Plane& plane);
    /// The area of a face without its openings.
    [[nodiscard]] double areaOf(const Model& model, const Definition& definition, Id face);

    /// Like Definition::stamp, but it changes with the openings in the definition's faces, too.
    [[nodiscard]] std::uint64_t stampWithOpenings(const Model& model, const Definition& definition);
}
