// SPDX-License-Identifier: MIT
#pragma once

#include <functional>

#include "core/Model.hpp"

/// Reading the files of other programs.
namespace sketch::imports
{
    struct ObjOptions
    {
        double unit = 1000; ///< millimetres of one unit in the file, which does not say so itself
        bool yUp = true;    ///< otherwise the third axis points up
        bool merge = true;  ///< pieces of one flat surface become one face
    };
    struct Imported
    {
        Model model;              ///< every object of the file is a group, a single one is the model itself
        std::size_t faces = 0;    ///< in the model
        std::size_t skipped = 0;  ///< pieces without an area
        std::vector<std::string> missing; ///< files that were not there or could not be read
    };
    /// Wavefront OBJ. Throws std::runtime_error with a sentence for the user.
    /// @param beside reads a file that the first one names: the materials, a texture
    [[nodiscard]] Imported fromObj(const Bytes& data, const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string& name)>& beside);

    /// 3D Studio (.3ds), in which the third axis usually points up. Its objects stand where the file has their corners; cameras, lights and movement
    /// are left out.
    [[nodiscard]] Imported from3ds(const Bytes& data, const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string& name)>& beside);
    /// COLLADA (.dae), which says itself in what it is measured and which axis points up. What is used several times becomes a component.
    /// Cameras, lights, animation, skins and shapes other than polygons are left out.
    /// @param merge pieces of one flat surface become one face
    [[nodiscard]] Imported fromCollada(const Bytes& data, bool merge, const std::function<std::optional<Bytes>(const std::string& name)>& beside);

    /// Heights of the ground in rows and columns, in millimetres.
    struct Heights
    {
        int columns = 0, rows = 0;
        double stepX = 0, stepY = 0;
        std::vector<double> up; ///< from west to east, the rows from south to north; not a number where nothing is known
        [[nodiscard]] std::size_t at(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(x); }
    };
    struct GroundOptions
    {
        std::size_t points = 1000; ///< at most so many of the heights are taken: those that matter most
        bool fromZero = false;     ///< the lowest place comes to the height of the origin
        bool colored = false;      ///< painted by height, as on a map
    };
    /// A digital elevation model of the USGS (.dem) or an Esri ASCII grid (.asc).
    [[nodiscard]] Heights heightsOf(const Bytes& data);
    /// Triangles with soft edges, more of them where the ground goes up and down.
    [[nodiscard]] Mesh groundOf(const Heights& heights, std::size_t points);
    [[nodiscard]] Imported fromHeights(const Bytes& data, const GroundOptions& options);
}
