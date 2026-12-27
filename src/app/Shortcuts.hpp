// SPDX-License-Identifier: MIT
#pragma once

#include "app/Ui.hpp"

namespace sketch::app
{
    /// An entry of the menus and the keys that call it.
    struct Shortcut
    {
        std::shared_ptr<MenuItem> item;
        std::string path; ///< the menus and the entry: "Camera/Standard Views/Top"
        KeyCombination usual, now;
    };

    namespace shortcuts
    {
        /// All entries of a menu bar, with the keys that they have now as the usual ones.
        [[nodiscard]] std::vector<Shortcut> of(const MenuBar& bar, const std::vector<std::shared_ptr<Menu>>& without);
        /// Reads what the user has chosen before and lets the entries have it.
        void load(std::vector<Shortcut>& all);
        /// Lets the entries have what `now` says, and keeps it.
        void apply(std::vector<Shortcut>& all);
        /// Shows all of them, to be found by a part of their names and given other keys; changes only @p all.
        [[nodiscard]] std::shared_ptr<Node> editor(stage::Window& owner, std::vector<Shortcut>& all);
    }
}
