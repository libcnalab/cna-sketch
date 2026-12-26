// SPDX-License-Identifier: MIT
#pragma once

#include "core/Mesh.hpp"

namespace sketch
{
    /// Directions for light on a mesh: where faces go over smoothly into each other, their corners have the mean of theirs.
    /// The mesh has to stay as it is meanwhile.
    class SmoothNormals
    {
    public:
        explicit SmoothNormals(const Mesh& mesh) : mesh_(mesh) {}
        /// Of a face at one of its vertices, on the side of its front.
        [[nodiscard]] Vec3 at(Id face, Id vertex);

    private:
        const Mesh& mesh_;
        std::map<std::pair<Id, Id>, Vec3> known_;
    };
}
