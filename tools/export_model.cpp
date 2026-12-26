// SPDX-License-Identifier: MIT
// Writes a model for other programs without a window: export_model model.csk directory/name.obj (or .glb, .gltf)
#include <filesystem>
#include <iostream>

#include "core/Export.hpp"
#include "core/File.hpp"

int main(int argc, char** argv)
{
    using namespace sketch;
    if (argc < 3)
    {
        std::cerr << "usage: export_model model.csk directory/name.{obj,glb,gltf} [edges]\n";
        return 2;
    }
    try
    {
        const std::filesystem::path to = argv[2];
        const Model model = file::load(argv[1]).model;
        const std::string name = to.stem().string();
        const bool edges = argc > 3;
        exports::ObjOptions obj;
        obj.edges = edges;
        for (const auto& one : to.extension() == ".obj" ? exports::toObj(model, name, obj) : exports::toGltf(model, name, {edges, to.extension() != ".gltf"}))
        {
            const auto path = to.parent_path() / one.name;
            std::filesystem::create_directories(path.parent_path());
            file::writeBytes(path, one.data);
            std::cout << path.string() << ' ' << one.data.size() << '\n';
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
