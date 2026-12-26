// SPDX-License-Identifier: MIT
#pragma once

#include <map>
#include <string>

#include "core/Model.hpp"

/// ZIP archives in memory: what a model file needs of them, which is deflated or stored entries without encryption.
namespace sketch::zip
{
    struct Entry
    {
        std::string name;
        Bytes data;
        bool compress = true; ///< pictures are compressed already
    };
    [[nodiscard]] Bytes pack(const std::vector<Entry>& entries);
    /// Throws std::runtime_error with a sentence for the user when the archive is damaged or unreasonably large.
    [[nodiscard]] std::map<std::string, Bytes> unpack(const Bytes& archive);
}
