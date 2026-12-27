// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <fstream>

#include "core/Model.hpp"

/// The scenes of a model one after another, picture by picture.
namespace sketch::film
{
    /// One picture: on the way to a scene, or at it.
    struct Frame
    {
        std::size_t scene;
        double part = 1; ///< of the way there, from 0 to 1
        bool operator==(const Frame&) const = default;
    };
    /// The scenes that belong to the animation, with the time that the model gives them. Empty if there are fewer than two.
    /// @param again whether the way back to the first one is there, too, so that it may be played over and over
    [[nodiscard]] std::vector<Frame> frames(const Model& model, double perSecond, bool again);

    /// An AVI file whose pictures are JPEGs, which every player knows. It has its name only after finish(); before, or
    /// when that never comes, there is nothing in its place.
    class Avi
    {
    public:
        /// The format counts in 32 bits, and old players with a sign.
        static constexpr std::uint64_t LARGEST = 0x7f000000;

        Avi(std::filesystem::path path, int width, int height, int perSecond);
        ~Avi();
        Avi(const Avi&) = delete;
        Avi& operator=(const Avi&) = delete;
        void add(const Bytes& jpeg);
        void finish();

    private:
        void header();
        std::filesystem::path path_, beside_;
        std::ofstream to_;
        int width_, height_, perSecond_;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> index_; ///< where each picture begins, and its size
        std::uint32_t data_ = 0, most_ = 0; ///< all of the pictures, and the largest one
    };
}
