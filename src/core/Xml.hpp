// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sketch
{
    /// An element of an XML file with everything in it. Names are without their namespace.
    struct Xml
    {
        std::string name;
        std::vector<std::pair<std::string, std::string>> attributes;
        std::string text; ///< all of it that is in this element itself
        std::vector<Xml> children;

        /// The first child of that name, or nullptr.
        [[nodiscard]] const Xml* child(std::string_view called) const;
        /// Follows names from child to child: "asset/unit".
        [[nodiscard]] const Xml* find(std::string_view path) const;
        /// The value of an attribute, or nothing at all.
        [[nodiscard]] std::string attribute(std::string_view called, std::string_view otherwise = {}) const;

        /// The outermost element of a file in UTF-8. Entities that a file defines itself are not known, and nothing outside of it is
        /// read. Throws std::runtime_error with a sentence for the user.
        [[nodiscard]] static Xml parse(std::string_view file);
        /// A text as it can stand between elements and in attributes; what is no UTF-8 becomes a question mark.
        [[nodiscard]] static std::string escaped(std::string_view text);
    };
}
