// SPDX-License-Identifier: MIT
#include <algorithm>

#include "CNAUI/scene/control/ListView.hpp"
#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "app/Configuration.hpp"
#include "app/Dialogs.hpp"
#include "app/Files.hpp"
#include "app/MainWindow.hpp"

/// The window in which the user says how the program is to be.
namespace sketch::app
{
    namespace
    {
        const std::vector<int> MINUTES{1, 2, 5, 10, 15, 30};

        bool isOn(const std::string& name, bool usual) { return settings::get(name, usual ? "on" : "off") == "on"; }

        std::shared_ptr<Label> heading(const std::string& text)
        {
            auto label = std::make_shared<Label>(text);
            label->setStyle("-fx-font-weight: bold;");
            label->setPadding(Insets(4, 0, 0, 0));
            return label;
        }
        std::shared_ptr<Label> remark(const std::string& text)
        {
            auto label = std::make_shared<Label>(text);
            label->setWrapText(true);
            label->setStyle("-fx-text-fill: #666666; -fx-font-size: 11px;");
            return label;
        }
        std::shared_ptr<VBox> page(const std::vector<std::shared_ptr<Node>>& content)
        {
            auto box = std::make_shared<VBox>(8);
            for (const auto& one : content)
                box->getChildren().add(one);
            return box;
        }
    }

    void MainWindow::applyPreferences()
    {
        Editor::Habits habits;
        const std::string lines = settings::get("lines");
        habits.lines = lines == "drag" ? Editor::Habits::Lines::Drag : lines == "click" ? Editor::Habits::Lines::Click : Editor::Habits::Lines::Either;
        habits.goOn = isOn("lines go on", true);
        habits.crosshairs = isOn("crosshairs", false);
        habits.pushSelected = isOn("push selected", true);
        habits.wheelTurned = isOn("wheel turned", false);
        editor_.habits = habits;
        viewport_->boxesOnly = isOn("boxes only", false);
        if (const double size = isOn("large buttons", false) ? 32 : 24; size != iconSize_)
        {
            iconSize_ = size;
            for (const auto& draw : icons_)
                draw();
        }
        viewport_->refresh();
    }

    void MainWindow::askPreferences()
    {
        // ---- General
        auto backup = dialogs::option("Keep the file as it was before, with \".backup\" in its name", isOn("backup", true));
        const int minutes = std::atoi(settings::get("minutes", "5").c_str());
        auto safe = dialogs::option("Keep a copy of what is not saved, every", isOn("recovery", true));
        std::vector<std::string> times;
        for (const int one : MINUTES)
            times.push_back(std::to_string(one));
        const auto usual = std::ranges::find(MINUTES, minutes);
        auto every = dialogs::choice(times, static_cast<int>((usual == MINUTES.end() ? MINUTES.begin() + 2 : usual) - MINUTES.begin()));
        every->setPrefWidth(70);
        auto often = std::make_shared<HBox>(8);
        often->setAlignment(Pos::CENTER_LEFT);
        often->getChildren().addAll(safe, every, std::make_shared<Label>("minutes"));
        const auto general = page({heading("Saving"), backup, often, remark("When the program has not ended properly, it offers the copy at the next start. The file itself is only changed by Save.")});

        // ---- Drawing
        auto group = std::make_shared<ToggleGroup>();
        const std::vector<std::pair<std::string, std::string>> ways{{"either", "Clicking or dragging, as it comes"}, {"drag", "Only by dragging from one end to the other"}, {"click", "Only by a click for each end"}};
        std::vector<std::shared_ptr<RadioButton>> lines;
        for (const auto& [name, text] : ways)
        {
            auto one = std::make_shared<RadioButton>(text);
            one->setToggleGroup(group);
            one->setSelected(settings::get("lines", "either") == name);
            lines.push_back(one);
        }
        auto goOn = dialogs::option("The next line begins where the last one ends", isOn("lines go on", true));
        auto crosshairs = dialogs::option("Show the directions of the axes at the mouse", isOn("crosshairs", false));
        auto pushSelected = dialogs::option("Push/Pull takes the selected face, wherever it is clicked", isOn("push selected", true));
        const auto drawing = page({heading("Lines"), lines[0], lines[1], lines[2], goOn, heading("Tools"), crosshairs, pushSelected});

        // ---- View
        auto boxes = dialogs::option("Show only a box around selected groups and components", isOn("boxes only", false));
        auto wheel = dialogs::option("Turn the wheel the other way to come nearer", isOn("wheel turned", false));
        const auto view = page({heading("Selection"), boxes, heading("Mouse"), wheel});

        // ---- Programs
        auto editor = std::make_shared<TextField>(settings::get("picture editor"));
        editor->setPromptText("The one that the system uses for pictures");
        editor->setPrefWidth(290);
        auto choose = std::make_shared<Button>("Choose...");
        choose->setMinWidth(Region::USE_PREF_SIZE);
        choose->setOnAction([this, editor = editor.get()] {
            if (const auto path = files::askOpen(stage_, "Program for Pictures", files::programs()))
                editor->setText(utf8(*path));
        });
        auto program = std::make_shared<HBox>(8);
        program->getChildren().addAll(editor, choose);
        const auto others = page({heading("Program for editing pictures"), program, remark("It opens the picture of a material from the Materials window. A name such as \"gimp\" is enough if the system knows it.")});

        // ---- Files
        static const std::vector<std::pair<std::string, std::string>> PLACES{{"Models", files::models().place}, {"Components", files::components().place}, {"Materials", "Materials"}, {"Styles", "Styles"}, {"Pictures", files::pictures().place}, {"Import", files::imports().place}, {"Export", "exports"}};
        std::vector<std::shared_ptr<TextField>> folders;
        std::vector<std::shared_ptr<Node>> rows{heading("Where to begin when a file is chosen")};
        for (const auto& [name, place] : PLACES)
        {
            auto folder = std::make_shared<TextField>(utf8(files::usualDirectory(place)));
            folder->setPromptText("Where the last one was");
            folder->setPrefWidth(230);
            auto find = std::make_shared<Button>("Choose...");
            find->setMinWidth(Region::USE_PREF_SIZE);
            find->setOnAction([this, folder = folder.get(), name, place] {
                if (const auto path = files::askDirectory(stage_, "Folder for " + name, place))
                    folder->setText(utf8(*path));
            });
            auto both = std::make_shared<HBox>(8);
            both->getChildren().addAll(folder, find);
            auto label = std::make_shared<Label>(name);
            label->setMinWidth(85);
            both->getChildren().add(0, label);
            both->setAlignment(Pos::CENTER_LEFT);
            rows.push_back(both);
            folders.push_back(folder);
        }
        const auto places = page(rows);

        // ---- New drawings
        const auto [starts, begins] = beginnings();
        const auto names = unitNames();
        auto start = dialogs::choice(starts, begins);
        auto units = dialogs::choice(names, static_cast<int>(std::ranges::find(names, settings::get("units", names.front())) - names.begin()));
        const auto fresh = page({heading("New drawings"), dialogs::line("Begin with", start), dialogs::line("Units", units), remark("A template brings its own units. File > Save As Template makes one of the present drawing.")});

        // ---- Workspace
        auto large = dialogs::option("Large buttons", isOn("large buttons", false));
        auto reset = std::make_shared<Button>("Put Toolbars and Windows Back");
        reset->setMinWidth(Region::USE_PREF_SIZE);
        reset->setOnAction([this] { resetWorkspace(); });
        const auto workspace = page({heading("Toolbars"), large, remark("Toolbars are chosen in View > Toolbars and dragged by their handles."), heading("Workspace"), reset, remark("Shows the first toolbar alone, at the top, and closes the other windows. This happens at once.")});

        std::vector<Shortcut> keys = shortcuts_;
        const std::vector<std::pair<std::string, std::shared_ptr<Node>>> pages{{"General", general}, {"Drawing", drawing}, {"Files", places}, {"View", view}, {"New Drawings", fresh}, {"Programs", others}, {"Shortcuts", shortcuts::editor(stage_, keys)}, {"Workspace", workspace}};

        static int last = 0; // the same page the next time
        auto list = std::make_shared<ListView<std::string>>();
        for (const auto& one : pages)
            list->getItems().add(one.first);
        list->setPrefSize(130, 340);
        list->setMinWidth(130);
        auto shown = std::make_shared<StackPane>();
        shown->setAlignment(Pos::TOP_LEFT);
        shown->setPrefSize(440, 340);
        for (const auto& one : pages)
            shown->getChildren().add(one.second);
        const auto show = [&pages, &shown](int at) {
            for (std::size_t i = 0; i < pages.size(); ++i)
            {
                pages[i].second->setVisible(static_cast<int>(i) == at);
                pages[i].second->setManaged(static_cast<int>(i) == at);
            }
            last = at;
        };
        list->getSelectionModel()->selectedIndexProperty().addListener([show](const auto&, const int&, const int& at) {
            if (at >= 0)
                show(at);
        });
        list->getSelectionModel()->select(last);
        show(last);
        auto content = std::make_shared<HBox>(16);
        content->getChildren().addAll(list, shown);

        if (dialogs::ask(stage_, "Preferences", content, list))
        {
            const auto keep = [](const char* name, const std::shared_ptr<CheckBox>& box) { settings::set(name, box->isSelected() ? "on" : "off"); };
            keep("backup", backup);
            keep("recovery", safe);
            settings::set("minutes", times[static_cast<std::size_t>(dialogs::chosenIn(*every))]);
            for (std::size_t i = 0; i < lines.size(); ++i)
                if (lines[i]->isSelected())
                    settings::set("lines", ways[i].first);
            keep("lines go on", goOn);
            keep("crosshairs", crosshairs);
            keep("push selected", pushSelected);
            keep("boxes only", boxes);
            keep("wheel turned", wheel);
            settings::set("picture editor", editor->getText());
            for (std::size_t i = 0; i < folders.size(); ++i)
            {
                const std::string text = folders[i]->getText();
                files::setUsualDirectory(PLACES[i].second, std::u8string(text.begin(), text.end()));
            }
            keepBeginning(starts, dialogs::chosenIn(*start));
            settings::set("units", names[static_cast<std::size_t>(dialogs::chosenIn(*units))]);
            keep("large buttons", large);
            shortcuts_ = std::move(keys);
            shortcuts::apply(shortcuts_);
            showShortcuts();
            applyPreferences();
        }
        viewport_->requestFocus();
    }
}
