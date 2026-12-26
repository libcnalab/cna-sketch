// SPDX-License-Identifier: MIT
#pragma once

#include "core/Image.hpp"
#include "core/Model.hpp"

/// Small pictures drawn by the processor, for lists of components and styles: no device and no window is needed.
namespace sketch
{
    /// A definition seen from the front, the right and above, on nothing.
    [[nodiscard]] Image previewOf(const Model& model, Id definition, int size);
    /// What a style does to a small house.
    [[nodiscard]] Image previewOf(const Style& style, int size);
}
