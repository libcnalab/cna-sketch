// SPDX-License-Identifier: MIT
#pragma once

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
    /// Mesh::pushPull in the open group, with what sticks to the face.
    Id pushPull(Document& document, Id face, double by, bool keepStart = false);
    /// Puts copies of entities elsewhere, joined to what is there. @return the copies
    Selection copyEntities(Document& document, const Selection& entities, const Transform& by);
    /// Joins what was moved to what it has met. @return the entities that are now what these were
    Selection settle(Document& document, const Selection& entities);
    /// The entities of a mesh as a selection.
    [[nodiscard]] Selection selectionOf(const Mesh::Change& change);
}
