// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>

#include "core/Image.hpp"

/// A page with a picture of the model, to be printed or passed on.
namespace sketch::pdf
{
    /// Sizes are in millimetres; the picture lies on the page from its upper left corner.
    struct Sheet
    {
        double pageWidth = 210, pageHeight = 297;
        double x = 0, y = 0, width = 0, height = 0;
        int pixelsWide = 0, pixelsHigh = 0;
        std::optional<double> shownHeight; ///< of the model in the picture, where the scale is given
    };
    /// Where the picture goes. Without a scale it is as large as the page allows and as the view is shaped (width by
    /// height). With one it fills the page inside the border, and @p scale millimetres of the model are one on the paper.
    [[nodiscard]] Sheet layOut(double paperWidth, double paperHeight, bool landscape, double border, double shape, std::optional<double> scale, double pixelsPerInch = 200);
    /// A PDF file with one page. What is transparent in the picture becomes white.
    [[nodiscard]] Bytes write(const Sheet& sheet, const Image& picture, const std::string& title);
}
