// SPDX-License-Identifier: MIT
#include <algorithm>

#include "CNAUI/scene/control/Tab.hpp"
#include "CNAUI/scene/control/TabPane.hpp"
#include "app/Configuration.hpp"
#include "app/Dialogs.hpp"
#include "app/Files.hpp"
#include "app/MainWindow.hpp"
#include "core/Edit.hpp"
#include "core/File.hpp"
#include "core/Terrain.hpp"

/// Commands of the menus that ask for something or remember something.
namespace sketch::app
{
    namespace
    {
        const std::string TEMPLATE = "template:"; ///< before a name in the settings
        std::filesystem::path templateFile(const std::string& name)
        {
            return configurationFile("templates") / std::filesystem::path(std::u8string(name.begin(), name.end()) + u8".csk");
        }
    }

    void MainWindow::hide()
    {
        editor_.tool().cancel();
        hiddenLast_ = {editor_.document.activeDefinition(), editor_.document.selection()};
        commands::setHidden(editor_.document, true);
    }

    void MainWindow::unhideLast()
    {
        editor_.tool().cancel();
        const auto [definition, hidden] = std::exchange(hiddenLast_, {NONE, {}});
        if (definition != editor_.document.activeDefinition())
        {
            showStatus("What was hidden last is in another group.");
            hiddenLast_ = {definition, hidden};
            return;
        }
        Selection there;
        std::ranges::copy_if(hidden, std::inserter(there, there.end()), [this](Entity one) { return editor_.document.exists(one); });
        editor_.document.select(there);
        commands::setHidden(editor_.document, false);
        update();
    }

    void MainWindow::unlockAll()
    {
        editor_.tool().cancel();
        Selection locked;
        const auto& instances = editor_.document.activeContent().instances;
        for (const Id i : instances.ids())
            if (instances[i].locked)
                locked.insert({Entity::Kind::Instance, i});
        if (locked.empty())
        {
            showStatus("Nothing is locked here.");
            return;
        }
        editor_.document.select(locked);
        commands::setLocked(editor_.document, false);
    }

    void MainWindow::groundFromContours()
    {
        editor_.tool().cancel();
        if (commands::makeGround(editor_.document) == NONE)
            showStatus("The selected lines span no ground. Select at least two lines of different places.");
    }

    void MainWindow::placeText()
    {
        editor_.tool().cancel();
        const auto options = dialogs::askText(stage_, editor_.units());
        viewport_->requestFocus();
        if (!options)
            return;
        try
        {
            const Model letters = lettering::make(*options);
            editor_.place(commands::clipOf(letters, letters.title), "3D Text");
        }
        catch (const std::exception& error)
        {
            showError("This text cannot be made.", error.what());
        }
        update();
    }

    void MainWindow::askPreferences()
    {
        const std::vector<Units::Length> lengths{Units::Length::Millimeters, Units::Length::Centimeters, Units::Length::Meters, Units::Length::Inches, Units::Length::Feet, Units::Length::FeetAndInches};
        std::vector<std::string> names;
        for (const auto length : lengths)
            names.emplace_back(nameOf(length));
        const int present = static_cast<int>(std::ranges::find(names, settings::get("units", names.front())) - names.begin());
        std::vector<std::string> starts{"Sky, ground and a person", "Nothing"};
        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(configurationFile("templates"), ignored))
            if (entry.path().extension() == ".csk")
                starts.push_back(utf8(entry.path().stem()));
        std::sort(starts.begin() + 2, starts.end());
        int begins = settings::get("start") == "empty" ? 1 : 0;
        for (std::size_t i = 2; i < starts.size(); ++i)
            if (settings::get("start") == TEMPLATE + starts[i])
                begins = static_cast<int>(i);
        auto start = dialogs::choice(starts, begins);
        auto units = dialogs::choice(names, present);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(std::make_shared<Label>("New drawings"), dialogs::line("Begin with", start), dialogs::line("Units", units), std::make_shared<Label>("A template brings its own units."), std::make_shared<Label>("Toolbars are chosen in View > Toolbars."));
        box->setPadding(Insets(10, 0, 0, 0));
        std::vector<Shortcut> keys = shortcuts_;
        auto pages = std::make_shared<TabPane>();
        pages->setTabClosingPolicy(TabPane::TabClosingPolicy::UNAVAILABLE);
        pages->getTabs().addAll(std::make_shared<Tab>("General", box), std::make_shared<Tab>("Shortcuts", shortcuts::editor(keys)));
        if (dialogs::ask(stage_, "Preferences", pages))
        {
            const int chosen = dialogs::chosenIn(*start);
            settings::set("start", chosen > 1 ? TEMPLATE + starts[static_cast<std::size_t>(chosen)] : chosen == 1 ? "empty" : "person");
            settings::set("units", names[static_cast<std::size_t>(dialogs::chosenIn(*units))]);
            shortcuts_ = std::move(keys);
            shortcuts::apply(shortcuts_);
            showShortcuts();
        }
        viewport_->requestFocus();
    }

    void MainWindow::import()
    {
        editor_.tool().cancel();
        const auto path = files::askOpen(stage_, "Import", files::imports(), path_.parent_path());
        viewport_->requestFocus();
        if (!path)
            return;
        const std::string name = utf8(path->stem());
        std::string extension = utf8(path->extension());
        std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        try
        {
            if (extension == ".csk")
            {
                editor_.place(commands::clipOf(file::load(*path).model, name), "Import");
                update();
                return;
            }
            const Bytes data = file::readBytes(*path);
            const auto options = dialogs::askObj(stage_);
            viewport_->requestFocus();
            if (!options)
                return;
            const imports::Imported read = imports::fromObj(data, *options, [&](const std::string& other) -> std::optional<Bytes> {
                std::error_code error;
                const auto beside = path->parent_path() / std::filesystem::path(std::u8string(other.begin(), other.end()));
                if (!std::filesystem::is_regular_file(beside, error))
                    return std::nullopt;
                try
                {
                    return file::readBytes(beside);
                }
                catch (const std::exception&)
                {
                    return std::nullopt;
                }
            });
            Document& document = editor_.document;
            const commands::Clip clip = commands::clipOf(read.model, name);
            document.begin("Import");
            Selection made;
            try
            {
                made = commands::insert(document, clip, document.activeTransform().inverse() * Transform::translation(document.model().axes.t));
            }
            catch (...)
            {
                document.abort();
                throw;
            }
            document.commit();
            document.select(made);
            editor_.zoomExtents();
            update();
            std::string told = "Imported: " + std::to_string(read.faces) + (read.faces == 1 ? " face." : " faces.");
            if (read.skipped > 0)
                told += " Without an area and left out: " + std::to_string(read.skipped) + ".";
            if (!read.missing.empty())
                told += " Not found beside it: " + read.missing.front() + (read.missing.size() > 1 ? " and " + std::to_string(read.missing.size() - 1) + " more." : ".");
            showStatus(told);
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path->filename()) + "\" cannot be imported.", error.what());
        }
    }

    void MainWindow::saveCopy()
    {
        editor_.tool().cancel();
        const auto path = files::askSave(stage_, "Save A Copy As", files::models(), path_.empty() ? "Copy.csk" : utf8(path_.stem()) + " copy.csk", path_.parent_path());
        viewport_->requestFocus();
        if (!path)
            return;
        try
        {
            file::save(*path, {editor_.document.model(), editor_.camera(), viewport_->thumbnail()});
            showStatus("Saved as \"" + utf8(path->filename()) + "\". You go on with the first one.");
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path->filename()) + "\" cannot be saved.", error.what());
        }
    }

    void MainWindow::saveTemplate()
    {
        editor_.tool().cancel();
        editor_.askText("Name of the template. New drawings begin like this one.", path_.empty() ? "My Template" : utf8(path_.stem()), [this](const std::string& text) {
            std::string name = text;
            std::erase_if(name, [](unsigned char c) { return c < 32 || std::string_view("/\\:*?\"<>|").contains(static_cast<char>(c)); });
            while (!name.empty() && (name.front() == '.' || name.front() == ' '))
                name.erase(0, 1);
            if (name.empty())
                return;
            const auto path = templateFile(name);
            const auto write = [this, path, name] {
                try
                {
                    std::filesystem::create_directories(path.parent_path());
                    file::save(path, {editor_.document.model(), editor_.camera(), viewport_->thumbnail()});
                    settings::set("start", TEMPLATE + name);
                    showStatus("New drawings begin with \"" + name + "\". Window > Preferences changes that.");
                }
                catch (const std::exception& error)
                {
                    showError("The template cannot be saved.", error.what());
                }
            };
            if (std::error_code ignored; std::filesystem::exists(path, ignored))
                editor_.confirm("There is a template \"" + name + "\" already. Replace it?", write);
            else
                write();
        });
    }

    bool MainWindow::beginWithTemplate()
    {
        const std::string start = settings::get("start");
        if (!start.starts_with(TEMPLATE))
            return false;
        try
        {
            file::Contents contents = file::load(templateFile(start.substr(TEMPLATE.size())));
            editor_.document.replace(std::move(contents.model));
            editor_.setCamera(contents.camera);
            return true;
        }
        catch (const std::exception&)
        {
            showStatus("The template \"" + start.substr(TEMPLATE.size()) + "\" cannot be read.");
            return false;
        }
    }

    void MainWindow::revert()
    {
        editor_.confirm("Go back to what was saved last? The changes since then are lost.", [this] { open(std::filesystem::path(path_)); });
    }
}
