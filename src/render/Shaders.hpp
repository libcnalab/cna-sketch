// SPDX-License-Identifier: MIT
#pragma once

#include <string>

/// The programs that the viewport is drawn with. Positions are relative to the eye, so that single precision is enough
/// however far from the origin one works. The matrices are those of XNA, with a depth from 0 to 1.
namespace sketch::shaders
{
    struct Program
    {
        std::string vertex, fragment;
    };
    [[nodiscard]] Program faces(bool es);
    [[nodiscard]] Program edges(bool es);
    [[nodiscard]] Program depth(bool es);
    [[nodiscard]] Program flat(bool es);
    [[nodiscard]] Program sky(bool es);
    /// A picture over or behind everything.
    [[nodiscard]] Program sheet(bool es);
}
