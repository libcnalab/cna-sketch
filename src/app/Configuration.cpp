// SPDX-License-Identifier: MIT
#include "app/Configuration.hpp"

#include <cstdlib>
#include <fstream>
#include <map>
#include <system_error>

namespace sketch::app
{
    std::filesystem::path configurationFile(const std::filesystem::path& name)
    {
#if defined(_WIN32)
        const char* base = std::getenv("APPDATA");
        const std::filesystem::path directory = base != nullptr ? base : ".";
#elif defined(__APPLE__)
        const char* home = std::getenv("HOME");
        const std::filesystem::path directory = std::filesystem::path(home != nullptr ? home : ".") / "Library/Application Support";
#else
        const char *base = std::getenv("XDG_CONFIG_HOME"), *home = std::getenv("HOME");
        const std::filesystem::path directory = base != nullptr && *base != 0 ? std::filesystem::path(base) : std::filesystem::path(home != nullptr ? home : ".") / ".config";
#endif
        return directory / "cna-sketch" / name;
    }

    std::string utf8(const std::filesystem::path& path)
    {
        const auto text = path.u8string();
        return {text.begin(), text.end()};
    }

    namespace settings
    {
        namespace
        {
            /// Lines of a name, "=" and a value.
            std::map<std::string, std::string>& all()
            {
                static std::map<std::string, std::string> known = [] {
                    std::map<std::string, std::string> read;
                    std::ifstream file(configurationFile("settings"));
                    for (std::string line; std::getline(file, line);)
                        if (const auto at = line.find('='); at != std::string::npos)
                            read[line.substr(0, at)] = line.substr(at + 1);
                    return read;
                }();
                return known;
            }
        }

        std::string get(const std::string& name, const std::string& otherwise)
        {
            const auto at = all().find(name);
            return at == all().end() ? otherwise : at->second;
        }

        void set(const std::string& name, const std::string& value)
        {
            if (const auto at = all().find(name); at != all().end() && at->second == value)
                return;
            all()[name] = value;
            // When it cannot be kept, it ends with the program.
            std::error_code ignored;
            const auto path = configurationFile("settings");
            std::filesystem::create_directories(path.parent_path(), ignored);
            std::ofstream file(path);
            for (const auto& [one, text] : all())
                file << one << '=' << text << '\n';
        }
    }
}
