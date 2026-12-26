// SPDX-License-Identifier: MIT
#pragma once

#include "core/Document.hpp"

/// Where faces meet, and bodies made of other bodies.
namespace sketch::solids
{
    using Segments = std::vector<std::pair<Vec3, Vec3>>;

    /// A face by itself, wherever it comes from.
    struct Flat
    {
        Plane plane;
        Segments border; ///< of the outer loop and of the holes
        Box box;
        /// On the border counts as inside.
        [[nodiscard]] bool contains(Vec3 p) const;
    };
    [[nodiscard]] Flat flatOf(const Mesh& mesh, Id face, const Transform& at = {});
    /// The lines along which two faces meet. For two in one plane: the border of @p b as far as it is on @p a.
    void meet(const Flat& a, const Flat& b, Segments& into);

    enum class Operation : std::uint8_t { OuterShell, Union, Intersect, Subtract, Trim, Split };
    [[nodiscard]] const char* nameOf(Operation operation);
    /// Whether an operation makes a difference between the first and the second body.
    [[nodiscard]] constexpr bool isOrdered(Operation operation) { return operation >= Operation::Subtract; }

    enum class Join : std::uint8_t { Union, Intersect, Subtract };
    /// Two solid bodies as one, or the first without the second. The result has its fronts outside and may be empty.
    /// Nothing if what comes out is no solid body, as where two touch along an edge only.
    [[nodiscard]] std::optional<Mesh> join(const Mesh& a, const Mesh& b, Join how);
    /// Removes the hollows inside a solid body, and whatever is in them.
    void fillHollows(Mesh& mesh);
}

namespace sketch::commands
{
    enum class With : std::uint8_t { Model, Selection, Context };
    /// Draws edges into the open group where the selected faces, also those in selected groups, meet others.
    /// @return how many lines there are
    std::size_t intersectFaces(Document& document, With with);

    /// Whether an instance of the open group is a solid body, so that it can be joined with others.
    [[nodiscard]] bool isSolid(const Document& document, Id instance);
    /// Makes groups of solid ones and selects them.
    /// @param bodies at least two (for the outer shell one is enough); where the order matters, the first is the one that cuts
    /// @return why it cannot be done, for the user; empty when it is done
    std::string combine(Document& document, solids::Operation operation, const std::vector<Id>& bodies);

    /// Gives a definition other axes: @p to in its present coordinates. Everything stays where it is.
    void changeAxes(Document& document, Id definition, const Transform& to);
    /// Puts the axes elsewhere: of the model, of the group that is open, or of an instance in the open one.
    /// @param axes in the model; turned and moved only
    void setAxes(Document& document, const Transform& axes, Id instance = NONE);
}
