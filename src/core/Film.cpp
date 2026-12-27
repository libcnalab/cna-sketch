// SPDX-License-Identifier: MIT
#include "core/Film.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace sketch::film
{
    std::vector<Frame> frames(const Model& model, double perSecond, bool again)
    {
        std::vector<std::size_t> all;
        for (std::size_t s = 0; s < model.scenes.size(); ++s)
            if (model.scenes[s].inAnimation)
                all.push_back(s);
        std::vector<Frame> made;
        if (all.size() < 2)
            return made;
        const auto count = [perSecond](double seconds) { return static_cast<int>(std::lround(std::max(0.0, seconds) * perSecond)); };
        const int way = count(model.sceneSeconds), stay = count(model.sceneDelay);
        const auto go = [&](std::size_t scene) {
            for (int i = 1; i < way; ++i)
                made.push_back({scene, static_cast<double>(i) / way});
        };
        for (const std::size_t scene : all)
        {
            if (!made.empty())
                go(scene);
            made.insert(made.end(), static_cast<std::size_t>(std::max(1, stay)), {scene, 1});
        }
        if (again)
            go(all.front());
        return made;
    }

    namespace
    {
        /// Numbers with the lowest byte first.
        struct Writer
        {
            Bytes bytes;
            void name(std::string_view four) { bytes.insert(bytes.end(), four.begin(), four.end()); }
            void two(std::uint32_t value)
            {
                for (int i = 0; i < 2; ++i)
                    bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
            }
            void four(std::uint32_t value)
            {
                two(value & 0xffffU);
                two(value >> 16U);
            }
        };
        constexpr std::uint32_t HEADER_LIST = 4 + (8 + 56) + (8 + 4 + (8 + 56) + (8 + 40));
        constexpr std::uint32_t HEADER = 12 + (8 + HEADER_LIST) + 12; ///< up to the first picture
    }

    Avi::Avi(std::filesystem::path path, int width, int height, int perSecond) : path_(std::move(path)), beside_(path_), width_(width), height_(height), perSecond_(perSecond)
    {
        beside_ += ".saving";
        to_.open(beside_, std::ios::binary | std::ios::trunc);
        header();
    }

    Avi::~Avi()
    {
        if (!to_.is_open())
            return;
        to_.close();
        std::error_code ignored;
        std::filesystem::remove(beside_, ignored);
    }

    void Avi::header()
    {
        const auto count = static_cast<std::uint32_t>(index_.size()), rate = static_cast<std::uint32_t>(perSecond_);
        const auto width = static_cast<std::uint32_t>(width_), height = static_cast<std::uint32_t>(height_);
        Writer w;
        w.name("RIFF");
        w.four(HEADER - 8 + data_ + 8 + 16 * count);
        w.name("AVI LIST");
        w.four(HEADER_LIST);
        w.name("hdrlavih");
        w.four(56);
        w.four(1'000'000U / rate);
        w.four(most_ * rate);
        w.four(0);
        w.four(0x10); // there is an index
        w.four(count);
        w.four(0);
        w.four(1);
        w.four(most_);
        w.four(width);
        w.four(height);
        for (int i = 0; i < 4; ++i)
            w.four(0);
        w.name("LIST");
        w.four(4 + (8 + 56) + (8 + 40));
        w.name("strlstrh");
        w.four(56);
        w.name("vidsMJPG");
        w.four(0);
        w.four(0);
        w.four(0);
        w.four(1);
        w.four(rate);
        w.four(0);
        w.four(count);
        w.four(most_);
        w.four(0xffffffffU);
        w.four(0);
        w.two(0);
        w.two(0);
        w.two(width);
        w.two(height);
        w.name("strf");
        w.four(40);
        w.four(40);
        w.four(width);
        w.four(height);
        w.two(1);
        w.two(24);
        w.name("MJPG");
        w.four(width * height * 3);
        for (int i = 0; i < 4; ++i)
            w.four(0);
        w.name("LIST");
        w.four(4 + data_);
        w.name("movi");
        to_.write(reinterpret_cast<const char*>(w.bytes.data()), static_cast<std::streamsize>(w.bytes.size()));
        if (!to_ || w.bytes.size() != HEADER)
            throw std::runtime_error("\"" + path_.string() + "\" cannot be written.");
    }

    void Avi::add(const Bytes& jpeg)
    {
        const std::uint64_t padded = jpeg.size() + jpeg.size() % 2;
        if (HEADER + data_ + 8 + padded + 8 + 16 * (index_.size() + 1) > LARGEST)
            throw std::runtime_error("The film gets larger than two gigabytes, which this format cannot hold. Smaller or fewer pictures would do.");
        Writer w;
        w.name("00dc");
        w.four(static_cast<std::uint32_t>(jpeg.size()));
        w.bytes.insert(w.bytes.end(), jpeg.begin(), jpeg.end());
        w.bytes.resize(8 + padded);
        to_.write(reinterpret_cast<const char*>(w.bytes.data()), static_cast<std::streamsize>(w.bytes.size()));
        if (!to_)
            throw std::runtime_error("\"" + path_.string() + "\" cannot be written. Is the disk full?");
        index_.emplace_back(4 + data_, static_cast<std::uint32_t>(jpeg.size()));
        data_ += static_cast<std::uint32_t>(w.bytes.size());
        most_ = std::max(most_, static_cast<std::uint32_t>(jpeg.size()));
    }

    void Avi::finish()
    {
        Writer w;
        w.name("idx1");
        w.four(static_cast<std::uint32_t>(16 * index_.size()));
        for (const auto& [at, size] : index_)
        {
            w.name("00dc");
            w.four(0x10); // each picture is whole
            w.four(at);
            w.four(size);
        }
        to_.write(reinterpret_cast<const char*>(w.bytes.data()), static_cast<std::streamsize>(w.bytes.size()));
        to_.seekp(0);
        header(); // now that the numbers are known
        to_.flush();
        if (!to_)
            throw std::runtime_error("\"" + path_.string() + "\" cannot be written. Is the disk full?");
        to_.close();
        std::error_code error;
        std::filesystem::rename(beside_, path_, error);
        if (error)
        {
            std::error_code ignored;
            std::filesystem::remove(beside_, ignored);
            throw std::runtime_error("\"" + path_.string() + "\" cannot be replaced: " + error.message() + ".");
        }
    }
}
