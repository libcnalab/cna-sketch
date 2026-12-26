// SPDX-License-Identifier: MIT
#include "core/Smooth.hpp"

#include <algorithm>

namespace sketch
{
    namespace
    {
        /// Whether a face goes round its border along an edge from its first end to its second.
        bool goesAlong(const Mesh& mesh, Id face, const Edge& edge)
        {
            const auto along = [&](const Loop& loop) {
                for (std::size_t i = 0; i < loop.size(); ++i)
                    if (loop[i] == edge.a && loop[(i + 1) % loop.size()] == edge.b)
                        return true;
                return false;
            };
            return along(mesh.faces[face].outer) || std::ranges::any_of(mesh.faces[face].holes, along);
        }
    }

    Vec3 SmoothNormals::at(Id face, Id vertex)
    {
        const auto known = known_.find({face, vertex});
        if (known != known_.end())
            return known->second;
        // Fronts may look to different sides; which ones do shows how two faces pass the edge between them.
        std::vector<std::pair<Id, bool>> around{{face, false}};
        Vec3 sum;
        for (std::size_t i = 0; i < around.size(); ++i)
        {
            const auto [one, turned] = around[i];
            sum += turned ? -mesh_.faces[one].plane.normal : mesh_.faces[one].plane.normal;
            for (const Id e : mesh_.vertices[vertex].edges)
            {
                const Edge& edge = mesh_.edges[e];
                if (edge.smooth && std::ranges::find(edge.faces, one) != edge.faces.end())
                    for (const Id other : edge.faces)
                        if (std::ranges::find(around, other, &std::pair<Id, bool>::first) == around.end())
                            around.emplace_back(other, turned != (goesAlong(mesh_, one, edge) == goesAlong(mesh_, other, edge)));
            }
        }
        const Vec3 n = length(sum) > 1e-6 ? normalized(sum) : mesh_.faces[face].plane.normal;
        for (const auto& [one, turned] : around)
            known_[{one, vertex}] = turned ? -n : n;
        return known_[{face, vertex}];
    }
}
