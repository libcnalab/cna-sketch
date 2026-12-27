// SPDX-License-Identifier: MIT
#pragma once

#include "core/Model.hpp"

/// The model for other programs. Written is what can be seen: nothing hidden and no layer that is switched off. Faces
/// have the openings of their windows, components that turn to the viewer stand as they were drawn.
namespace sketch::exports
{
    struct File
    {
        std::string name; ///< beside the first one, perhaps in a directory
        Bytes data;
    };

    struct ObjOptions
    {
        double unit = 1000;     ///< millimetres of one unit in the file
        bool yUp = true;        ///< otherwise the blue axis stays the third
        bool triangles = false; ///< otherwise faces that every program can read stay whole
        bool edges = false;
        bool bothSides = false; ///< a face with two materials is written twice
    };
    /// Wavefront OBJ: the model first, then its materials and textures.
    /// @param name of the model's file, without its ending
    [[nodiscard]] std::vector<File> toObj(const Model& model, const std::string& name, const ObjOptions& options = {});

    /// A list for a spreadsheet (CSV): how often each component and group is there, how large it is, its area and, of a solid, its
    /// volume; then the area that each material covers. Things that differ in size, layer or material are counted apart.
    [[nodiscard]] std::vector<File> toReport(const Model& model, const std::string& name);

    struct GltfOptions
    {
        bool edges = false;
        bool binary = true; ///< everything in one file (.glb)
    };
    /// glTF 2.0: metres, Y up. Components are there once, however often they are used.
    [[nodiscard]] std::vector<File> toGltf(const Model& model, const std::string& name, const GltfOptions& options = {});

    struct ColladaOptions
    {
        bool edges = true;
        bool bothSides = true;  ///< a face with two materials is written twice
        bool triangles = false; ///< otherwise faces that every program can read stay whole
    };
    struct DxfOptions
    {
        double unit = 1; ///< millimetres of one unit in the file
        bool faces = true, edges = true;
    };
    /// DXF as text, of the kind that AutoCAD 12 wrote and every program reads: faces of three and four corners, lines, layers. Groups
    /// and components are blocks. The colours are the nearest of 255; textures are not in it.
    [[nodiscard]] std::vector<File> toDxf(const Model& model, const std::string& name, const DxfOptions& options = {});

    /// COLLADA 1.4.1 (.dae): metres, the blue axis up. Components are there once, however often they are used; the textures lie beside the file.
    [[nodiscard]] std::vector<File> toCollada(const Model& model, const std::string& name, const ColladaOptions& options = {});
}
