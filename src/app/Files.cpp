// SPDX-License-Identifier: MIT
#include "app/Files.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>

#include "CNAUI/scene/control/Alert.hpp"
#include "CNAUI/stage/DirectoryChooser.hpp"
#include "CNAUI/stage/FileChooser.hpp"
#include "app/Configuration.hpp"
#include "app/Ui.hpp"

namespace sketch::app::files
{
    namespace
    {
        std::filesystem::path pathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }

        /// Lines of a place, a tabulator and a directory.
        std::map<std::string, std::filesystem::path>& places()
        {
            static std::map<std::string, std::filesystem::path> known = [] {
                std::map<std::string, std::filesystem::path> read;
                std::ifstream file(configurationFile("directories"));
                for (std::string line; std::getline(file, line);)
                    if (const auto tab = line.find('\t'); tab != std::string::npos)
                        read[line.substr(0, tab)] = pathOf(line.substr(tab + 1));
                return read;
            }();
            return known;
        }
        void remember(const std::string& place, const std::filesystem::path& directory)
        {
            if (places()[place] == directory)
                return;
            places()[place] = directory;
            // It is only a convenience: when it cannot be kept, nothing is lost.
            std::error_code error;
            const auto path = configurationFile("directories");
            std::filesystem::create_directories(path.parent_path(), error);
            std::ofstream file(path);
            for (const auto& [name, where] : places())
                file << name << '\t' << utf8(where) << '\n';
        }
        std::filesystem::path beginning(const std::string& place, const std::filesystem::path& beside, const std::filesystem::path& usual)
        {
            std::error_code error;
#if defined(_WIN32)
            const char* home = std::getenv("USERPROFILE");
#else
            const char* home = std::getenv("HOME");
#endif
            const std::filesystem::path own = home != nullptr ? home : "";
            for (const auto& one : {beside, usual, places()[place], place == pictures().place ? own / "Pictures" : own, own})
                if (!one.empty() && std::filesystem::is_directory(one, error))
                    return one;
            return std::filesystem::current_path(error);
        }
        bool isOf(const std::filesystem::path& path, const Kind& kind)
        {
            std::string extension = utf8(path.extension());
            std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return std::ranges::find(kind.extensions, extension) != kind.extensions.end();
        }
        void prepare(stage::FileChooser& chooser, const std::string& title, const Kind& kind, const std::filesystem::path& beside, const std::filesystem::path& usual)
        {
            chooser.setTitle(title);
            const auto add = [&](const std::string& name, const std::vector<std::string>& extensions) {
                std::vector<std::string> patterns;
                for (const auto& extension : extensions)
                    patterns.push_back("*" + extension);
                if (patterns.empty())
                    patterns.emplace_back("*");
                chooser.getExtensionFilters().add(stage::FileChooser::ExtensionFilter(name, patterns));
            };
            if (kind.parts.empty())
                add(kind.name, kind.extensions);
            for (const auto& [name, extensions] : kind.parts)
                add(name, extensions);
            chooser.setInitialDirectory(beginning(kind.place, beside, usual));
        }
    }

    const Kind& models()
    {
        static const Kind kind{"CNA Sketch models", {".csk"}, "models"};
        return kind;
    }
    const Kind& components()
    {
        static const Kind kind{"CNA Sketch components", {".csk"}, "Components"};
        return kind;
    }
    const Kind& programs()
    {
#if defined(_WIN32)
        static const Kind kind{"Programs", {".exe"}, "programs"};
#else
        static const Kind kind{"All files", {}, "programs"};
#endif
        return kind;
    }
    const Kind& shortcuts()
    {
        static const Kind kind{"Shortcuts", {".keys"}, "shortcuts"};
        return kind;
    }
    const Kind& imports()
    {
        static const Kind kind{"Models and pictures", {}, "imports", {{"Models", {".csk", ".dae", ".3ds", ".obj", ".dxf"}}, {"Ground", {".dem", ".asc"}}, {"Pictures", pictures().extensions}, {"All files", {}}}};
        return kind;
    }
    const Kind& pictures()
    {
        static const Kind kind{"Pictures", {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tga"}, "pictures"};
        return kind;
    }

    std::filesystem::path usualDirectory(const std::string& place) { return pathOf(settings::get("directory of " + place)); }
    void setUsualDirectory(const std::string& place, const std::filesystem::path& directory)
    {
        if (directory != usualDirectory(place))
            settings::set("directory of " + place, utf8(directory));
    }

    std::optional<std::filesystem::path> askOpen(stage::Window& owner, const std::string& title, const Kind& kind, const std::filesystem::path& beside)
    {
        stage::FileChooser chooser;
        const auto usual = usualDirectory(kind.place);
        prepare(chooser, title, kind, usual.empty() ? beside : std::filesystem::path(), usual);
        // The same part is offered the next time.
        static std::map<std::string, int> parts;
        const auto& filters = chooser.getExtensionFilters();
        if (const int part = parts[kind.place]; part > 0 && part < filters.size())
            chooser.setSelectedExtensionFilter(filters.get(part));
        const auto path = chooser.showOpenDialog(&owner);
        if (path)
        {
            remember(kind.place, path->parent_path());
            if (const auto& used = chooser.getSelectedExtensionFilter())
                parts[kind.place] = std::max(0, filters.indexOf(*used));
        }
        return path;
    }

    std::optional<std::filesystem::path> askSave(stage::Window& owner, const std::string& title, const Kind& kind, const std::string& name, const std::filesystem::path& beside)
    {
        stage::FileChooser chooser;
        prepare(chooser, title, kind, beside, usualDirectory(kind.place));
        chooser.setInitialFileName(name);
        auto path = chooser.showSaveDialog(&owner);
        if (!path)
            return std::nullopt;
        remember(kind.place, path->parent_path());
        if (!isOf(*path, kind))
        {
            *path += kind.extensions.front();
            // The dialog has asked for the name without the ending only.
            std::error_code error;
            if (std::filesystem::exists(*path, error))
            {
                Alert alert(Alert::AlertType::CONFIRMATION, "It will be replaced.", ButtonType::OK, ButtonType::CANCEL);
                alert.initOwner(&owner);
                alert.setTitle(APP_NAME);
                alert.setHeaderText("There is a file \"" + utf8(path->filename()) + "\" already.");
                if (const auto answer = alert.showAndWait(); !answer || *answer != ButtonType::OK)
                    return std::nullopt;
            }
        }
        return path;
    }

    std::optional<std::filesystem::path> askDirectory(stage::Window& owner, const std::string& title, const std::string& place)
    {
        stage::DirectoryChooser chooser;
        chooser.setTitle(title);
        chooser.setInitialDirectory(beginning(place, {}, usualDirectory(place)));
        const auto path = chooser.showDialog(&owner);
        if (path)
            remember(place, *path);
        return path;
    }
}
