// SPDX-License-Identifier: MIT
#include "core/Pdf.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <zlib.h>

namespace sketch::pdf
{
    namespace
    {
        constexpr double POINTS = 72 / 25.4; ///< in a millimetre
        constexpr int MOST_PIXELS = 8192;

        std::string number(double value)
        {
            std::ostringstream text;
            text.imbue(std::locale::classic());
            text << std::fixed << std::setprecision(3) << value;
            return text.str();
        }

        /// A text as PDF wants it for any language: UTF-16 with the high byte first.
        std::string textOf(const std::string& utf8)
        {
            std::ostringstream hex;
            hex << "<FEFF" << std::hex << std::uppercase << std::setfill('0');
            const auto unit = [&](std::uint32_t c) { hex << std::setw(4) << c; };
            for (std::size_t i = 0; i < utf8.size();)
            {
                const auto first = static_cast<unsigned char>(utf8[i]);
                const std::size_t length = first < 0x80 ? 1 : first >> 5U == 6 ? 2 : first >> 4U == 14 ? 3 : first >> 3U == 30 ? 4 : 0;
                if (length == 0 || i + length > utf8.size())
                {
                    ++i; // no character
                    continue;
                }
                std::uint32_t c = length == 1 ? first : first & (0x7FU >> length);
                for (std::size_t k = 1; k < length; ++k)
                    c = c << 6U | (static_cast<unsigned char>(utf8[i + k]) & 0x3FU);
                i += length;
                if (c >= 0x10000)
                {
                    unit(0xD800 + ((c - 0x10000) >> 10U));
                    unit(0xDC00 + ((c - 0x10000) & 0x3FFU));
                }
                else
                    unit(c);
            }
            hex << '>';
            return hex.str();
        }

        /// Every row as the difference to the one above, which packs far better.
        Bytes packedPixels(const Image& picture)
        {
            const std::size_t width = static_cast<std::size_t>(picture.width) * 3;
            std::vector<std::uint8_t> above(width), row(width);
            Bytes raw;
            raw.reserve((width + 1) * static_cast<std::size_t>(picture.height));
            const std::uint8_t* from = picture.rgba.data();
            for (int y = 0; y < picture.height; ++y)
            {
                raw.push_back(2);
                for (std::size_t x = 0; x < width; x += 3, from += 4)
                    for (std::size_t k = 0; k < 3; ++k)
                    {
                        row[x + k] = static_cast<std::uint8_t>((from[k] * from[3] + 255 * (255 - from[3]) + 127) / 255);
                        raw.push_back(static_cast<std::uint8_t>(row[x + k] - above[x + k]));
                    }
                above.swap(row);
            }
            uLongf size = compressBound(static_cast<uLong>(raw.size()));
            Bytes packed(size);
            if (compress2(packed.data(), &size, raw.data(), static_cast<uLong>(raw.size()), Z_DEFAULT_COMPRESSION) != Z_OK)
                throw std::runtime_error("The picture cannot be packed.");
            packed.resize(size);
            return packed;
        }
    }

    Sheet layOut(double paperWidth, double paperHeight, bool landscape, double border, double shape, std::optional<double> scale, double pixelsPerInch)
    {
        Sheet sheet;
        sheet.pageWidth = landscape ? std::max(paperWidth, paperHeight) : std::min(paperWidth, paperHeight);
        sheet.pageHeight = landscape ? std::min(paperWidth, paperHeight) : std::max(paperWidth, paperHeight);
        const double width = sheet.pageWidth - 2 * border, height = sheet.pageHeight - 2 * border;
        if (!(width > 1) || !(height > 1) || !(shape > 0))
            throw std::runtime_error("There is no room on the page.");
        sheet.width = scale ? width : std::min(width, height * shape);
        sheet.height = scale ? height : sheet.width / shape;
        sheet.x = (sheet.pageWidth - sheet.width) / 2;
        sheet.y = (sheet.pageHeight - sheet.height) / 2;
        const double most = MOST_PIXELS / std::max(sheet.width, sheet.height), density = std::min(pixelsPerInch / 25.4, most);
        sheet.pixelsWide = std::max(1, static_cast<int>(std::lround(sheet.width * density)));
        sheet.pixelsHigh = std::max(1, static_cast<int>(std::lround(sheet.height * density)));
        if (scale)
            sheet.shownHeight = sheet.height * *scale;
        return sheet;
    }

    Bytes write(const Sheet& sheet, const Image& picture, const std::string& title)
    {
        if (picture.width <= 0 || picture.height <= 0 || picture.rgba.size() != static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) * 4)
            throw std::runtime_error("There is no picture.");
        Bytes file;
        std::vector<std::size_t> places;
        const auto put = [&](const std::string& text) { file.insert(file.end(), text.begin(), text.end()); };
        const auto object = [&](const std::string& head, const Bytes* stream = nullptr) {
            places.push_back(file.size());
            put(std::to_string(places.size()) + " 0 obj\n" + head + "\n");
            if (stream)
            {
                put("stream\n");
                file.insert(file.end(), stream->begin(), stream->end());
                put("\nendstream\n");
            }
            put("endobj\n");
        };
        put("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
        object("<< /Type /Catalog /Pages 2 0 R >>");
        object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + number(sheet.pageWidth * POINTS) + " " + number(sheet.pageHeight * POINTS) + "] /Resources << /XObject << /View 4 0 R >> >> /Contents 5 0 R >>");
        const Bytes pixels = packedPixels(picture);
        const std::string columns = std::to_string(picture.width);
        object("<< /Type /XObject /Subtype /Image /Width " + columns + " /Height " + std::to_string(picture.height) + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /DecodeParms << /Predictor 15 /Colors 3 /Columns " + columns + " >> /Length " +
                   std::to_string(pixels.size()) + " >>",
               &pixels);
        const std::string drawing = "q " + number(sheet.width * POINTS) + " 0 0 " + number(sheet.height * POINTS) + " " + number(sheet.x * POINTS) + " " + number((sheet.pageHeight - sheet.y - sheet.height) * POINTS) + " cm /View Do Q";
        const Bytes content(drawing.begin(), drawing.end());
        object("<< /Length " + std::to_string(content.size()) + " >>", &content);
        object("<< /Title " + textOf(title) + " /Producer (CNA Sketch) >>");
        const std::size_t table = file.size();
        std::ostringstream end;
        end << "xref\n0 " << places.size() + 1 << "\n0000000000 65535 f \n" << std::setfill('0');
        for (const std::size_t place : places)
            end << std::setw(10) << place << " 00000 n \n";
        end << "trailer\n<< /Size " << places.size() + 1 << " /Root 1 0 R /Info 6 0 R >>\nstartxref\n" << table << "\n%%EOF\n";
        put(end.str());
        return file;
    }
}
