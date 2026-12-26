// SPDX-License-Identifier: MIT
#include "core/Collections.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace sketch::collections
{
    namespace
    {
        std::string utf8(const std::filesystem::path& path)
        {
            const auto text = path.u8string();
            return {text.begin(), text.end()};
        }
        std::filesystem::path fromUtf8(const std::string& text) { return std::u8string(text.begin(), text.end()); }

        template <typename Wanted>
        std::vector<std::filesystem::path> entriesOf(const std::filesystem::path& directory, const Wanted& wanted)
        {
            std::vector<std::filesystem::path> found;
            std::error_code error;
            for (std::filesystem::directory_iterator at(directory, error), end; !error && at != end; at.increment(error))
                if (wanted(*at))
                    found.push_back(at->path());
            std::ranges::sort(found);
            return found;
        }
    }

    std::string nameOf(const std::filesystem::path& path) { return utf8(path.stem()); }

    std::vector<std::filesystem::path> filesOf(const std::filesystem::path& directory, const std::string& extension)
    {
        return entriesOf(directory, [&](const std::filesystem::directory_entry& entry) {
            std::error_code error;
            return entry.is_regular_file(error) && entry.path().extension() == extension;
        });
    }

    std::vector<std::filesystem::path> directoriesOf(const std::filesystem::path& directory)
    {
        return entriesOf(directory, [](const std::filesystem::directory_entry& entry) {
            std::error_code error;
            return entry.is_directory(error);
        });
    }

    std::filesystem::path freePath(const std::filesystem::path& directory, const std::string& name, const std::string& extension)
    {
        std::string stem;
        for (const char c : name)
            stem += static_cast<unsigned char>(c) < 32 || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos ? '_' : c;
        while (!stem.empty() && (stem.back() == ' ' || stem.back() == '.'))
            stem.pop_back();
        if (stem.empty() || stem.front() == '.')
            stem.insert(0, "Unnamed");
        std::filesystem::path path = directory / fromUtf8(stem + extension);
        std::error_code error;
        for (int n = 2; std::filesystem::exists(path, error); ++n)
            path = directory / fromUtf8(stem + " " + std::to_string(n) + extension);
        return path;
    }

    std::vector<std::filesystem::path> readList(const std::filesystem::path& file)
    {
        std::vector<std::filesystem::path> paths;
        std::ifstream in(file);
        for (std::string text; std::getline(in, text);)
            if (!text.empty())
                paths.push_back(fromUtf8(text));
        return paths;
    }

    void writeList(const std::filesystem::path& file, const std::vector<std::filesystem::path>& paths)
    {
        std::filesystem::create_directories(file.parent_path());
        std::string text;
        for (const auto& path : paths)
            text += utf8(path) + "\n";
        file::writeBytes(file, {text.begin(), text.end()});
    }
}
