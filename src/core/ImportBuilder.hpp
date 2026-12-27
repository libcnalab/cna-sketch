// SPDX-License-Identifier: MIT
#pragma once

#include <map>
#include <set>
#include <tuple>
#include <unordered_map>

#include "core/ObjImport.hpp"

namespace sketch::imports
{
    /// Makes sound meshes of what files of other programs consist of: loose polygons with places, directions of light and places in
    /// a texture at their corners. Each kind of file has a reader that is derived from it.
    class Builder
    {
    protected:
        static constexpr double FARTHEST = 1e9; ///< millimetres; beyond that numbers are none that somebody has drawn

        /// Numbers in places_, textured_ and normals_; -1 for none.
        struct Corner
        {
            int place = -1, texture = -1, normal = -1;
        };
        /// What becomes one mesh.
        struct Part
        {
            std::string name;
            Mesh mesh;
            std::unordered_map<int, Id> vertexOf; ///< by the number in the file
            std::map<std::tuple<long long, long long, long long>, std::vector<Id>> near;
            struct Made
            {
                std::vector<std::pair<Id, Vec3>> normals; ///< of the file, at the vertices
                int smoothing = 0;
            };
            std::map<Id, Made> made;
            std::map<std::vector<Id>, Id> known; ///< faces by their sorted vertices
            std::set<Id> drawn; ///< edges that the file itself has as lines: they stay
        };

        Builder(bool merge, const std::function<std::optional<Bytes>(const std::string&)>& beside) : merge_(merge), beside_(beside) {}
        ~Builder() = default;

        /// Adds to places_, or throws if it is too far away.
        void place(Vec3 p);
        /// The vertex of the last part at one of the file's places, or NONE; places that are the same for the model are one.
        Id vertex(int place);
        /// To the last part, painted with material_.
        void addPolygon(const std::vector<Corner>& corners);
        /// Between two vertices of the last part.
        void addLine(Id from, Id to);
        /// The one of that name in the file, made if it is new.
        Id materialOf(const std::string& name);
        std::optional<Bytes> file(const std::string& name);
        void texture(Material& material, const std::string& name);
        /// Finishes all parts and makes the model of them: each is a group, a single one is the model itself.
        void groups();
        /// When everything is in it: joins the pieces of flat surfaces and finds the soft edges.
        void finish(Part& part) const;

        const bool merge_;
        const std::function<std::optional<Bytes>(const std::string&)>& beside_;
        Imported result_;
        std::vector<Part> parts_;
        std::vector<Vec3> places_, normals_;
        std::vector<Vec2> textured_;
        std::map<std::string, Id> materials_;
        Id material_ = NONE;
        Id layer_ = 0; ///< of what is added
        int smoothing_ = 0;
        bool manySmoothings_ = false; ///< each bit is a group of its own, and a face may be in several

    private:
        void add(const std::vector<Corner>& corners, const std::vector<Id>& loop);
        std::optional<Placement> placement(const std::vector<Corner>& corners, const std::vector<Id>& loop, const Plane& plane, bool back);
        [[nodiscard]] bool lieAlike(const Mesh& mesh, Id a, Id b) const;
        static void join(Mesh& mesh, const std::vector<Id>& inside);

        std::set<Id> sized_; ///< materials that know how large a tile is
    };
}
