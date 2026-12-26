// SPDX-License-Identifier: MIT
#include "core/Zip.hpp"

#include <zlib.h>

#include <stdexcept>

namespace sketch::zip
{
    namespace
    {
        constexpr std::uint32_t LOCAL = 0x04034b50, CENTRAL = 0x02014b50, END = 0x06054b50;
        constexpr std::size_t LOCAL_SIZE = 30, CENTRAL_SIZE = 46, END_SIZE = 22;
        constexpr std::uint64_t MOST_BYTES = 2ULL << 30U; ///< of all that is unpacked
        constexpr std::uint32_t DATE = (1U << 21U) | (1U << 16U); ///< 1980-01-01: equal models give equal files

        void put(Bytes& to, std::uint32_t value, int bytes)
        {
            for (int i = 0; i < bytes; ++i)
                to.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        }
        std::uint32_t get(const Bytes& from, std::size_t at, int bytes)
        {
            std::uint32_t value = 0;
            for (int i = 0; i < bytes; ++i)
                value |= static_cast<std::uint32_t>(from.at(at + static_cast<std::size_t>(i))) << (8 * i);
            return value;
        }
        std::uint32_t checksum(const Bytes& data) { return static_cast<std::uint32_t>(crc32_z(0, data.data(), data.size())); }

        Bytes deflated(const Bytes& data)
        {
            z_stream stream{};
            if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
                throw std::runtime_error("The file could not be compressed.");
            Bytes out(deflateBound(&stream, static_cast<uLong>(data.size())));
            stream.next_in = const_cast<Bytef*>(data.data()); // NOLINT(cppcoreguidelines-pro-type-const-cast): zlib only reads it
            stream.avail_in = static_cast<uInt>(data.size());
            stream.next_out = out.data();
            stream.avail_out = static_cast<uInt>(out.size());
            const int result = deflate(&stream, Z_FINISH);
            out.resize(stream.total_out);
            deflateEnd(&stream);
            if (result != Z_STREAM_END)
                throw std::runtime_error("The file could not be compressed.");
            return out;
        }
        Bytes inflated(const Bytes& archive, std::size_t from, std::size_t packed, std::size_t size)
        {
            Bytes out(size);
            z_stream stream{};
            if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
                throw std::runtime_error("The file could not be unpacked.");
            std::uint8_t nothing = 0;
            stream.next_in = const_cast<Bytef*>(archive.data() + from); // NOLINT(cppcoreguidelines-pro-type-const-cast): zlib only reads it
            stream.avail_in = static_cast<uInt>(packed);
            stream.next_out = size > 0 ? out.data() : &nothing;
            stream.avail_out = static_cast<uInt>(size);
            const int result = inflate(&stream, Z_FINISH);
            const bool whole = result == Z_STREAM_END && stream.total_out == size;
            inflateEnd(&stream);
            if (!whole)
                throw std::runtime_error("The file is damaged: a part of it cannot be unpacked.");
            return out;
        }
    }

    Bytes pack(const std::vector<Entry>& entries)
    {
        Bytes archive, directory;
        for (const Entry& entry : entries)
        {
            if (entry.data.size() > 0xf0000000U || archive.size() > 0xf0000000U)
                throw std::runtime_error("The model is too large for a file.");
            const std::uint32_t crc = checksum(entry.data);
            Bytes packed = entry.compress ? deflated(entry.data) : entry.data;
            const bool stored = !entry.compress || packed.size() >= entry.data.size();
            if (stored)
                packed = entry.data;
            const auto offset = static_cast<std::uint32_t>(archive.size());
            const auto header = [&](Bytes& to) {
                put(to, 20, 2);     // the version that can read it
                put(to, 0x0800, 2); // the name is UTF-8
                put(to, stored ? 0 : 8, 2);
                put(to, DATE, 4);
                put(to, crc, 4);
                put(to, static_cast<std::uint32_t>(packed.size()), 4);
                put(to, static_cast<std::uint32_t>(entry.data.size()), 4);
                put(to, static_cast<std::uint32_t>(entry.name.size()), 2);
                put(to, 0, 2);
            };
            put(archive, LOCAL, 4);
            header(archive);
            archive.insert(archive.end(), entry.name.begin(), entry.name.end());
            archive.insert(archive.end(), packed.begin(), packed.end());
            put(directory, CENTRAL, 4);
            put(directory, 20, 2);
            header(directory);
            put(directory, 0, 2); // comment
            put(directory, 0, 2); // disk
            put(directory, 0, 2);
            put(directory, 0, 4);
            put(directory, offset, 4);
            directory.insert(directory.end(), entry.name.begin(), entry.name.end());
        }
        const auto start = static_cast<std::uint32_t>(archive.size());
        archive.insert(archive.end(), directory.begin(), directory.end());
        put(archive, END, 4);
        put(archive, 0, 4);
        put(archive, static_cast<std::uint32_t>(entries.size()), 2);
        put(archive, static_cast<std::uint32_t>(entries.size()), 2);
        put(archive, static_cast<std::uint32_t>(directory.size()), 4);
        put(archive, start, 4);
        put(archive, 0, 2);
        return archive;
    }

    std::map<std::string, Bytes> unpack(const Bytes& archive)
    {
        try
        {
            // The end record is at the end, before a comment of at most 64 KiB.
            std::size_t end = archive.size();
            for (std::size_t back = END_SIZE; back <= archive.size() && back <= END_SIZE + 0xffff; ++back)
                if (get(archive, archive.size() - back, 4) == END)
                {
                    end = archive.size() - back;
                    break;
                }
            if (end == archive.size())
                throw std::runtime_error("This is not a model file.");
            const std::uint32_t count = get(archive, end + 10, 2);
            std::size_t at = get(archive, end + 16, 4);
            std::map<std::string, Bytes> files;
            std::uint64_t total = 0;
            for (std::uint32_t i = 0; i < count; ++i)
            {
                if (get(archive, at, 4) != CENTRAL)
                    throw std::runtime_error("The file is damaged: its table of contents is not whole.");
                const std::uint32_t flags = get(archive, at + 8, 2), method = get(archive, at + 10, 2), crc = get(archive, at + 16, 4), packed = get(archive, at + 20, 4),
                                    size = get(archive, at + 24, 4), nameSize = get(archive, at + 28, 2), extra = get(archive, at + 30, 2), comment = get(archive, at + 32, 2),
                                    offset = get(archive, at + 42, 4);
                if ((flags & 1U) != 0 || (method != 0 && method != 8))
                    throw std::runtime_error("The file is packed in a way that is not supported.");
                total += size;
                if (total > MOST_BYTES)
                    throw std::runtime_error("The file is too large.");
                std::string name;
                for (std::uint32_t k = 0; k < nameSize; ++k)
                    name += static_cast<char>(archive.at(at + CENTRAL_SIZE + k));
                if (get(archive, offset, 4) != LOCAL)
                    throw std::runtime_error("The file is damaged: a part of it is not where it should be.");
                const std::size_t from = std::size_t{offset} + LOCAL_SIZE + get(archive, offset + 26, 2) + get(archive, offset + 28, 2);
                if (from + packed > archive.size())
                    throw std::runtime_error("The file is damaged: its end is missing.");
                Bytes data;
                if (method == 8)
                    data = inflated(archive, from, packed, size);
                else
                {
                    if (packed != size)
                        throw std::runtime_error("The file is damaged: a part of it has the wrong size.");
                    data.assign(archive.begin() + static_cast<std::ptrdiff_t>(from), archive.begin() + static_cast<std::ptrdiff_t>(from + size));
                }
                if (checksum(data) != crc)
                    throw std::runtime_error("The file is damaged: \"" + name + "\" does not have its checksum.");
                files[name] = std::move(data);
                at += CENTRAL_SIZE + nameSize + extra + comment;
            }
            return files;
        }
        catch (const std::out_of_range&)
        {
            throw std::runtime_error("The file is damaged: its end is missing.");
        }
    }
}
