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
}
