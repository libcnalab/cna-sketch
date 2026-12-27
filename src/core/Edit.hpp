// SPDX-License-Identifier: MIT
#pragma once

#include <functional>

#include "core/Document.hpp"

/// Changes to several entities of the open group at once. All of them belong into a running operation of the document.
namespace sketch
{
    /// The box around entities, in the coordinates of the open group turned by @p axes.
    [[nodiscard]] Box boundsOf(const Document& document, const Selection& entities, const Transform& axes = {});
    /// Moves entities; edges that hang on them are stretched. Locked instances stay.
    /// Of texts and dimensions that are moved by themselves only the text and the line go, not what they point at or measure.
    /// What sticks to a face that moves goes with it, and so do the ends of dimensions and texts that are on what moves.
    void transformEntities(Document& document, const Selection& entities, const Transform& by);
    /// Moving entities stretches the faces around them; a face stays flat only as long as nothing leaves its plane.
    /// @return the directions, at right angles to each other, in which no movement may go to keep all of them flat: none when every
    /// movement does, three when none does
    [[nodiscard]] std::vector<Vec3> bendingDirections(const Mesh& mesh, const Selection& entities);
    /// The vertices of a curve in their order, and whether it is closed; empty when it is not in one piece.
    [[nodiscard]] std::pair<std::vector<Id>, bool> verticesAlong(const Mesh& mesh, Id curve);
    /// Whether a vertex can be moved by itself. It cannot be within a curve, except where it gives a circle another size.
    [[nodiscard]] bool canPull(const Mesh& mesh, Id vertex);
    /// Radius and diameter dimensions of a circle or an arc that becomes another one go with it.
    /// @param carried where a place on it comes
    void refit(Definition& definition, const Curve& before, const Curve& now, const std::function<Vec3(Vec3)>& carried);
    /// Moves one vertex. A quarter of a circle or a corner of a polygon changes the radius, the end of an arc bends the
    /// arc as a whole, and its middle makes it flatter or rounder.
    /// @return what hangs on what has moved
    Selection pull(Document& document, Id vertex, Vec3 to);
    /// Mesh::pushPull in the open group, with what sticks to the face.
    Id pushPull(Document& document, Id face, double by, bool keepStart = false);
    /// Puts copies of entities elsewhere, joined to what is there. @return the copies
    Selection copyEntities(Document& document, const Selection& entities, const Transform& by);
    /// Joins what was moved to what it has met. @return the entities that are now what these were
    Selection settle(Document& document, const Selection& entities);
    /// The entities of a mesh as a selection.
    [[nodiscard]] Selection selectionOf(const Mesh::Change& change);
}
