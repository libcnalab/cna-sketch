// SPDX-License-Identifier: MIT
#pragma once

#include <functional>

#include "core/Image.hpp"
#include "core/Model.hpp"

/// Materials, styles and components that come with the program. All of it is computed, so that there is nothing of anybody
/// else in it and nothing to install.
namespace sketch::library
{
    struct Entry
    {
        std::string group;
        Material material;
    };
    [[nodiscard]] const std::vector<Entry>& materials();
    /// The groups of materials(), in the order in which they are offered.
    [[nodiscard]] const std::vector<std::string>& materialGroups();
    /// The picture of one of these materials, as a PNG file; empty for a plain colour. It is made when it is first asked for.
    [[nodiscard]] const Bytes& pictureOf(const Material& material);
    /// The same small and at once, for choosing.
    [[nodiscard]] Image thumbnailOf(const Material& material, int size);

    struct StyleEntry
    {
        std::string group, name, description;
        Style style;
    };
    [[nodiscard]] const std::vector<StyleEntry>& styles();

    struct ComponentEntry
    {
        std::string group, name, description;
        std::function<Model()> build; ///< the component is the model itself; its origin is where it is put down
    };
    [[nodiscard]] const std::vector<ComponentEntry>& components();

    /// What a new drawing begins with: sky, green ground, and somebody beside the origin to compare sizes with.
    [[nodiscard]] Model startModel();
}
