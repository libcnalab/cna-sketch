// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>

#include "core/Model.hpp"

/// Model files (.csk): a ZIP archive with the model as JSON and the pictures as they are. See docs/FORMAT.md.
namespace sketch::file
{
    inline constexpr int VERSION = 3;

    struct Contents
    {
        Model model;
        Camera camera;
        Bytes thumbnail; ///< PNG; may be empty
    };

    [[nodiscard]] Bytes write(const Contents& contents);
    /// Throws std::runtime_error with a sentence for the user.
    [[nodiscard]] Contents read(const Bytes& data);

    /// Replaces the file whole or not at all.
    void save(const std::filesystem::path& path, const Contents& contents);
    [[nodiscard]] Contents load(const std::filesystem::path& path);

    /// One material (.cskm) or one style (.csks) by itself, as they are kept in collections. Its pictures come with it.
    struct MaterialFile
    {
        Material material;
        Bytes picture;
    };
    struct StyleFile
    {
        NamedStyle style;
        std::map<std::string, std::shared_ptr<const Bytes>> pictures; ///< of its watermarks
    };
    [[nodiscard]] Bytes write(const MaterialFile& one);
    [[nodiscard]] Bytes write(const StyleFile& one);
    [[nodiscard]] MaterialFile readMaterial(const Bytes& data);
    [[nodiscard]] StyleFile readStyle(const Bytes& data);

    [[nodiscard]] Bytes readBytes(const std::filesystem::path& path);
    void writeBytes(const std::filesystem::path& path, const Bytes& data);
}
