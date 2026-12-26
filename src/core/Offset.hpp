// SPDX-License-Identifier: MIT
#pragma once

#include <vector>

#include "core/Math.hpp"

namespace sketch
{
    struct OffsetPath
    {
        std::vector<Vec2> points;
        std::vector<int> sources; ///< for every piece, from its point to the next, the piece of the given path it is beside
        bool closed = true;
    };

    /// The lines beside a path at a distance, with sharp corners; positive to the right of its way, which for a
    /// counter-clockwise loop is outside. Parts that would come nearer to the path than that are left out, so a loop may
    /// become several, or none.
    [[nodiscard]] std::vector<OffsetPath> offsetPath(const std::vector<Vec2>& path, bool closed, double distance);
}
