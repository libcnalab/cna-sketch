// SPDX-License-Identifier: MIT
#pragma once

#include <optional>

#include "core/Model.hpp"

namespace sketch
{
    /// Rows from the top, four bytes a pixel, not multiplied by alpha.
    struct Image
    {
        int width = 0, height = 0;
        std::vector<std::uint8_t> rgba;
        /// The mean of all pixels.
        [[nodiscard]] Color mean() const;
    };
    /// PNG, JPEG, BMP, GIF or TGA; nothing if it is none of these or larger than any picture should be.
    [[nodiscard]] std::optional<Image> decodeImage(const Bytes& file);
    [[nodiscard]] Bytes encodePng(const Image& image);
    /// Without its transparency. @param quality from 1 to 100
    [[nodiscard]] Bytes encodeJpeg(const Image& image, int quality);
    /// Smaller or larger; what is made smaller is averaged.
    [[nodiscard]] Image resized(const Image& image, int width, int height);
}
