// SPDX-License-Identifier: MIT
#include "core/Recovery.hpp"

#include <algorithm>
#include <charconv>

namespace sketch::recovery
{
    namespace
    {
        std::filesystem::path copyOf(const std::filesystem::path& directory, long process) { return directory / (std::to_string(process) + ".csk"); }
        std::filesystem::path noteOf(std::filesystem::path copy) { return copy.replace_extension(".origin"); }
    }

    void keep(const std::filesystem::path& directory, long process, const file::Contents& contents, const std::filesystem::path& origin)
    {
        std::filesystem::create_directories(directory);
        const auto copy = copyOf(directory, process);
        const auto name = origin.u8string();
        file::writeBytes(noteOf(copy), Bytes(name.begin(), name.end()));
        file::save(copy, contents);
    }

    void drop(const std::filesystem::path& directory, long process) { drop(Found{copyOf(directory, process), {}, {}}); }

    void drop(const Found& found)
    {
        std::error_code ignored;
        std::filesystem::remove(found.file, ignored);
        std::filesystem::remove(noteOf(found.file), ignored);
    }

    std::vector<Found> find(const std::filesystem::path& directory, const std::function<bool(long process)>& isRunning)
    {
        std::vector<Found> all;
        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(directory, ignored))
        {
            const std::string name = entry.path().stem().string();
            long process = 0;
            const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), process);
            if (entry.path().extension() != ".csk" || error != std::errc() || end != name.data() + name.size() || isRunning(process))
                continue;
            Found one{entry.path(), {}, entry.last_write_time(ignored)};
            try
            {
                const Bytes origin = file::readBytes(noteOf(entry.path()));
                one.origin = std::u8string(origin.begin(), origin.end());
            }
            catch (const std::exception&)
            {
                // Without it the model is one without a name.
            }
            all.push_back(std::move(one));
        }
        std::ranges::sort(all, std::greater{}, &Found::when);
        return all;
    }
}
