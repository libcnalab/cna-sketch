// SPDX-License-Identifier: MIT
#include "core/Image.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wshadow"
#endif
// Static: CNA has a copy of its own in the same program.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 16384
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace sketch
{
    Color Image::mean() const
    {
        // What cannot be seen has no colour that would count.
        std::uint64_t sum[3]{}, alpha = 0;
        for (std::size_t i = 0; i + 3 < rgba.size(); i += 4)
        {
            const std::uint64_t a = rgba[i + 3];
            for (std::size_t c = 0; c < 3; ++c)
                sum[c] += rgba[i + c] * a;
            alpha += a;
        }
        if (alpha == 0)
            return {128, 128, 128, 255};
        return {static_cast<std::uint8_t>(sum[0] / alpha), static_cast<std::uint8_t>(sum[1] / alpha), static_cast<std::uint8_t>(sum[2] / alpha), 255};
    }

    std::optional<Image> decodeImage(const Bytes& file)
    {
        Image image;
        int channels = 0;
        if (file.empty() || file.size() > 0x7fffffffU)
            return std::nullopt;
        stbi_uc* pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &image.width, &image.height, &channels, 4);
        if (pixels == nullptr)
            return std::nullopt;
        image.rgba.assign(pixels, pixels + static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4);
        stbi_image_free(pixels);
        return image;
    }

    Bytes encodePng(const Image& image)
    {
        Bytes out;
        const auto take = [](void* context, void* data, int size) {
            auto& bytes = *static_cast<Bytes*>(context);
            bytes.insert(bytes.end(), static_cast<const std::uint8_t*>(data), static_cast<const std::uint8_t*>(data) + size);
        };
        if (image.width <= 0 || image.height <= 0 || stbi_write_png_to_func(take, &out, image.width, image.height, 4, image.rgba.data(), image.width * 4) == 0)
            throw std::runtime_error("The picture cannot be written.");
        return out;
    }

    Bytes encodeJpeg(const Image& image, int quality)
    {
        Bytes out;
        const auto take = [](void* context, void* data, int size) {
            auto& bytes = *static_cast<Bytes*>(context);
            bytes.insert(bytes.end(), static_cast<const std::uint8_t*>(data), static_cast<const std::uint8_t*>(data) + size);
        };
        if (image.width <= 0 || image.height <= 0 || stbi_write_jpg_to_func(take, &out, image.width, image.height, 4, image.rgba.data(), quality) == 0)
            throw std::runtime_error("The picture cannot be written.");
        return out;
    }

    Image resized(const Image& image, int width, int height)
    {
        Image out{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
        if (image.width <= 0 || image.height <= 0)
            return out;
        std::size_t to = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const auto range = [](int i, int n, int of) {
                    const int from = static_cast<int>(static_cast<std::int64_t>(i) * of / n);
                    return std::pair{from, std::max(from + 1, static_cast<int>(static_cast<std::int64_t>(i + 1) * of / n))};
                };
                const auto [x0, x1] = range(x, width, image.width);
                const auto [y0, y1] = range(y, height, image.height);
                std::uint64_t sum[4]{}, count = 0;
                for (int j = y0; j < y1; ++j)
                    for (int i = x0; i < x1; ++i, ++count)
                    {
                        const std::uint8_t* p = &image.rgba[(static_cast<std::size_t>(j) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(i)) * 4];
                        for (int c = 0; c < 4; ++c)
                            sum[c] += p[c];
                    }
                for (const std::uint64_t part : sum)
                    out.rgba[to++] = static_cast<std::uint8_t>(part / count);
            }
        return out;
    }
}
