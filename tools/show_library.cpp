// SPDX-License-Identifier: MIT
// Writes sheets of everything that comes with the program, to be looked at. usage: show_library directory
#include <cstdio>
#include <filesystem>

#include "core/File.hpp"
#include "core/Library.hpp"
#include "core/Preview.hpp"

using namespace sketch;

namespace
{
    /// Pictures side by side.
    void sheet(const std::filesystem::path& path, const std::vector<Image>& pictures, int across)
    {
        if (pictures.empty())
            return;
        const int size = pictures.front().width, room = 6, down = (static_cast<int>(pictures.size()) + across - 1) / across;
        Image all{across * (size + room), down * (size + room), {}};
        all.rgba.assign(static_cast<std::size_t>(all.width) * static_cast<std::size_t>(all.height) * 4, 255);
        for (std::size_t i = 0; i < pictures.size(); ++i)
        {
            const int left = static_cast<int>(i) % across * (size + room), top = static_cast<int>(i) / across * (size + room);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const std::uint8_t* from = &pictures[i].rgba[static_cast<std::size_t>(y * size + x) * 4];
                    std::uint8_t* to = &all.rgba[static_cast<std::size_t>((top + y) * all.width + left + x) * 4];
                    for (int c = 0; c < 3; ++c)
                        to[c] = static_cast<std::uint8_t>((from[c] * from[3] + ((x / 8 + y / 8) % 2 != 0 ? 200 : 240) * (255 - from[3])) / 255);
                }
        }
        file::writeBytes(path, encodePng(all));
    }
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return std::fprintf(stderr, "usage: %s directory\n", argv[0]), 2;
    const std::filesystem::path to = argv[1];
    std::filesystem::create_directories(to);
    for (const auto& group : library::materialGroups())
    {
        std::vector<Image> some;
        for (const auto& entry : library::materials())
            if (entry.group == group)
                some.push_back(library::thumbnailOf(entry.material, group.find("Color") != std::string::npos || group == "Markers" ? 32 : 160));
        sheet(to / ("materials " + group + ".png"), some, some.front().width < 100 ? 12 : 7);
    }
    std::vector<Image> components, styles;
    for (const auto& entry : library::components())
        components.push_back(previewOf(entry.build(), Model::ROOT, 200));
    for (const auto& entry : library::styles())
        styles.push_back(previewOf(entry.style, 160));
    sheet(to / "components.png", components, 7);
    sheet(to / "styles.png", styles, 8);
    std::printf("%zu materials, %zu components, %zu styles\n", library::materials().size(), library::components().size(), library::styles().size());
    return 0;
}
