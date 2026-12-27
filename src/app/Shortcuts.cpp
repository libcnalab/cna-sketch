// SPDX-License-Identifier: MIT
#include "app/Shortcuts.hpp"

#include <algorithm>
#include <sstream>

#include "CNAUI/scene/control/ListView.hpp"
#include "app/Configuration.hpp"
#include "app/Files.hpp"
#include "core/File.hpp"

namespace sketch::app::shortcuts
{
    namespace
    {
        const std::string PREFIX = "key "; ///< before a path in the settings

        std::string plain(std::string text)
        {
            std::erase(text, '_');
            if (text.ends_with("..."))
                text.resize(text.size() - 3);
            return text;
        }

        void collect(const Menu& menu, const std::string& path, const std::vector<std::shared_ptr<Menu>>& without, std::vector<Shortcut>& all)
        {
            for (const auto& item : const_cast<Menu&>(menu).getItems())
            {
                if (dynamic_cast<const SeparatorMenuItem*>(item.get()) != nullptr || std::ranges::any_of(without, [&](const auto& one) { return one == item; }))
                    continue;
                const std::string name = path + '/' + plain(item->getText());
                if (const auto* inner = dynamic_cast<const Menu*>(item.get()))
                    collect(*inner, name, without, all);
                else
                    all.push_back({item, name, item->getAccelerator(), item->getAccelerator()});
            }
        }

        /// Numbers and what belongs to them are typed into the measurement box, and some keys belong to the tools.
        bool isAllowed(const KeyEvent& event)
        {
            const KeyCode code = event.getCode();
            if (code == KeyCode::ESCAPE || code == KeyCode::ENTER || code == KeyCode::TAB || code == KeyCode::DELETE || code == KeyCode::BACK_SPACE || code == KeyCode::UNDEFINED)
                return false;
            return code.isLetterKey() || code.isFunctionKey() || code == KeyCode::SPACE || (code.isNavigationKey() && !code.isArrowKey()) || event.isShortcutDown() || event.isAltDown();
        }

        std::string shown(const Shortcut& one)
        {
            std::string name = one.path;
            for (std::size_t at = 0; (at = name.find('/', at)) != std::string::npos; at += 3)
                name.replace(at, 1, " > ");
            return one.now.isNull() ? name : name + "    [" + one.now.getDisplayText() + "]";
        }

        std::string lower(std::string text)
        {
            std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }
    }

    std::vector<Shortcut> of(const MenuBar& bar, const std::vector<std::shared_ptr<Menu>>& without)
    {
        std::vector<Shortcut> all;
        for (const auto& menu : const_cast<MenuBar&>(bar).getMenus())
            collect(*menu, plain(menu->getText()), without, all);
        return all;
    }

    void load(std::vector<Shortcut>& all)
    {
        for (Shortcut& one : all)
        {
            const std::string keys = settings::get(PREFIX + one.path, "usual");
            if (keys == "usual")
                continue;
            try
            {
                one.now = keys.empty() ? KeyCombination() : KeyCombination::valueOf(keys);
                one.item->setAccelerator(one.now);
            }
            catch (const std::invalid_argument&)
            {
                // The settings are a text that anybody can change.
            }
        }
    }

    void apply(std::vector<Shortcut>& all)
    {
        // First away with the old ones, so that no two entries have the same keys in between.
        for (Shortcut& one : all)
            if (one.item->getAccelerator() != one.now)
                one.item->setAccelerator({});
        for (Shortcut& one : all)
        {
            if (one.item->getAccelerator() != one.now)
                one.item->setAccelerator(one.now);
            const std::string name = PREFIX + one.path;
            if (one.now != one.usual || settings::get(name, "usual") != "usual")
                settings::set(name, one.now == one.usual ? "usual" : one.now.getName());
        }
    }

    std::shared_ptr<Node> editor(stage::Window& owner, std::vector<Shortcut>& all)
    {
        struct State
        {
            std::vector<std::size_t> rows; ///< which of all the list shows
            std::size_t chosen = static_cast<std::size_t>(-1);
        };
        auto state = std::make_shared<State>();
        auto filter = std::make_shared<TextField>();
        filter->setPromptText("Part of a name");
        auto list = std::make_shared<ListView<std::string>>();
        list->setPrefSize(420, 210);
        auto keys = std::make_shared<TextField>();
        keys->setEditable(false);
        keys->setPromptText("Click here and press the keys");
        keys->setPrefWidth(200);
        auto told = std::make_shared<Label>(" ");

        // The nodes that are caught here live as long as the box that holds them all.
        const auto fill = [&all, state, list = list.get(), filter = filter.get()] {
            const std::string part = lower(filter->getText());
            state->rows.clear();
            std::vector<std::string> names;
            for (std::size_t i = 0; i < all.size(); ++i)
                if (part.empty() || lower(all[i].path).contains(part))
                {
                    state->rows.push_back(i);
                    names.push_back(shown(all[i]));
                }
            const std::size_t chosen = state->chosen;
            list->getItems().setAll(names);
            if (const auto at = std::ranges::find(state->rows, chosen); at != state->rows.end())
                list->getSelectionModel()->select(static_cast<int>(at - state->rows.begin()));
        };
        const auto give = [&all, state, fill, keys = keys.get(), told = told.get()](const KeyCombination& now) {
            if (state->chosen >= all.size())
                return;
            told->setText(" ");
            if (!now.isNull())
                for (Shortcut& other : all)
                    if (&other != &all[state->chosen] && other.now.getDisplayText() == now.getDisplayText())
                    {
                        other.now = {};
                        told->setText("Taken away from " + other.path + ".");
                    }
            all[state->chosen].now = now;
            keys->setText(now.isNull() ? "" : now.getDisplayText());
            fill();
        };
        filter->textProperty().addListener([fill](const auto&, const std::string&, const std::string&) { fill(); });
        list->getSelectionModel()->selectedIndexProperty().addListener([&all, state, keys = keys.get()](const auto&, const int&, const int& index) {
            if (index < 0 || static_cast<std::size_t>(index) >= state->rows.size())
                return;
            state->chosen = state->rows[static_cast<std::size_t>(index)];
            const KeyCombination& now = all[state->chosen].now;
            keys->setText(now.isNull() ? "" : now.getDisplayText());
        });
        keys->addEventFilter(KeyEvent::KEY_PRESSED, [give, told = told.get()](KeyEvent& event) {
            const KeyCode code = event.getCode();
            if (code == KeyCode::SHIFT || code == KeyCode::CONTROL || code == KeyCode::ALT || code == KeyCode::META || code == KeyCode::TAB || code == KeyCode::ESCAPE || code == KeyCode::ENTER)
                return;
            event.consume();
            using Held = KeyCombination::ModifierValue;
            if (isAllowed(event))
                give({code, event.isShiftDown() ? Held::DOWN : Held::UP, Held::UP, event.isAltDown() ? Held::DOWN : Held::UP, Held::UP, event.isShortcutDown() ? Held::DOWN : Held::UP});
            else
                told->setText("Numbers are for typing lengths, arrows and Delete for the tools. With Ctrl or Alt they can be used.");
        });
        const auto button = [](const std::string& text, std::function<void()> action) {
            auto result = std::make_shared<Button>(text);
            result->setMinWidth(Region::USE_PREF_SIZE);
            result->setOnAction([action = std::move(action)] { action(); });
            return result;
        };
        auto line = std::make_shared<HBox>(8);
        line->setAlignment(Pos::CENTER_LEFT);
        line->getChildren().addAll(std::make_shared<Label>("Keys"), keys, button("Remove", [give] { give({}); }), button("Usual", [&all, state, give] {
                                       if (state->chosen < all.size())
                                           give(all[state->chosen].usual);
                                   }));
        const auto allUsual = button("All Usual", [&all, state, fill, keys = keys.get()] {
                                       for (Shortcut& one : all)
                                           one.now = one.usual;
                                       keys->setText(state->chosen < all.size() && !all[state->chosen].now.isNull() ? all[state->chosen].now.getDisplayText() : "");
                                       fill();
                                   });
        auto box = std::make_shared<VBox>(8);
        // Lines of an entry, a tabulator and its keys, for another computer.
        auto exchange = std::make_shared<HBox>(8);
        exchange->getChildren().addAll(allUsual, button("Import...", [&all, &owner, state, fill, keys = keys.get(), told = told.get()] {
                                           const auto path = files::askOpen(owner, "Import Shortcuts", files::shortcuts());
                                           if (!path)
                                               return;
                                           try
                                           {
                                               const Bytes data = file::readBytes(*path);
                                               std::istringstream text(std::string(data.begin(), data.end()));
                                               std::size_t known = 0;
                                               std::vector<Shortcut> read = all;
                                               for (std::string one; std::getline(text, one);)
                                                   if (const auto tab = one.find('\t'); tab != std::string::npos)
                                                       if (const auto at = std::ranges::find(read, one.substr(0, tab), &Shortcut::path); at != read.end())
                                                       {
                                                           const std::string name = one.substr(tab + 1);
                                                           at->now = name.empty() ? KeyCombination() : KeyCombination::valueOf(name);
                                                           ++known;
                                                       }
                                               for (std::size_t i = 0; i < all.size(); ++i)
                                                   all[i].now = read[i].now;
                                               told->setText(known == 0 ? "There are no shortcuts in this file." : "Imported.");
                                               keys->setText(state->chosen < all.size() && !all[state->chosen].now.isNull() ? all[state->chosen].now.getDisplayText() : "");
                                               fill();
                                           }
                                           catch (const std::exception&)
                                           {
                                               told->setText("This file cannot be read.");
                                           }
                                       }),
                                       button("Export...", [&all, &owner, told = told.get()] {
                                           const auto path = files::askSave(owner, "Export Shortcuts", files::shortcuts(), "My Shortcuts.keys");
                                           if (!path)
                                               return;
                                           std::string text;
                                           for (const Shortcut& one : all)
                                               text += one.path + '\t' + (one.now.isNull() ? "" : one.now.getName()) + '\n';
                                           try
                                           {
                                               file::writeBytes(*path, Bytes(text.begin(), text.end()));
                                               told->setText("Exported.");
                                           }
                                           catch (const std::exception& error)
                                           {
                                               told->setText(error.what());
                                           }
                                       }));
        box->getChildren().addAll(filter, list, line, exchange, told);
        fill();
        return box;
    }
}
