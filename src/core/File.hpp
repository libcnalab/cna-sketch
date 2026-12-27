// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>

#include "core/Model.hpp"

/// Model files (.csk): a ZIP archive with the model as JSON and the pictures as they are. See docs/FORMAT.md.
namespace sketch::file
{
    inline constexpr int VERSION = 4;

    struct Contents
    {
        Model model;
        Camera camera;
        Bytes thumbnail; ///< PNG; may be empty
        int damaged = 0; ///< how many faces and edges of the file could not be used and are missing
    };

    [[nodiscard]] Bytes write(const Contents& contents);
    /// Throws std::runtime_error with a sentence for the user.
    [[nodiscard]] Contents read(const Bytes& data);

    /// Replaces the file whole or not at all.
    /// @param backup whether what was there stays beside it, as backupOf() names it
    void save(const std::filesystem::path& path, const Contents& contents, bool backup = false);
    /// "House.backup.csk" for "House.csk".
    [[nodiscard]] std::filesystem::path backupOf(const std::filesystem::path& path);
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
    /// A file that another one names, such as a texture: at the place it says, else in the directory of the other one. Old programs did not
    /// tell small letters from capitals, so neither does this if there is none written the same way.
    /// @param name in UTF-8, with slashes
    [[nodiscard]] std::optional<Bytes> readNamed(const std::filesystem::path& by, const std::string& name);
    void writeBytes(const std::filesystem::path& path, const Bytes& data);
}
