// SPDX-License-Identifier: MIT
#include <algorithm>

#include "CNAUI/scene/control/ButtonBar.hpp"
#include "app/Configuration.hpp"
#include "app/Browser.hpp"
#include "app/Dialogs.hpp"
#include "app/Files.hpp"
#include "app/MainWindow.hpp"
#include "app/Programs.hpp"
#include "core/Edit.hpp"
#include "core/File.hpp"
#include "core/Recovery.hpp"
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

    std::vector<std::string> MainWindow::unitNames()
    {
        std::vector<std::string> names;
        for (const auto length : {Units::Length::Millimeters, Units::Length::Centimeters, Units::Length::Meters, Units::Length::Inches, Units::Length::Feet, Units::Length::FeetAndInches})
            names.emplace_back(nameOf(length));
        return names;
    }

    std::pair<std::vector<std::string>, int> MainWindow::beginnings()
    {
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
        return {std::move(starts), begins};
    }

    void MainWindow::keepBeginning(const std::vector<std::string>& starts, int chosen) { settings::set("start", chosen > 1 ? TEMPLATE + starts[static_cast<std::size_t>(chosen)] : chosen == 1 ? "empty" : "person"); }

    void MainWindow::keepSafe()
    {
        const Document& document = editor_.document;
        if (settings::get("recovery", "on") != "on" || !document.isModified() || document.isRunning() || document.revision() == keptRevision_)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (now - keptAt_ < std::chrono::minutes(std::clamp(std::atoi(settings::get("minutes", "5").c_str()), 1, 60)))
            return;
        keptRevision_ = document.revision();
        keptAt_ = now;
        // The user goes on meanwhile.
        keeping_ = std::jthread([contents = file::Contents{document.model(), editor_.camera(), {}}, origin = path_] {
            try
            {
                recovery::keep(configurationFile("recovery"), programs::ownNumber(), contents, origin);
            }
            catch (const std::exception&)
            {
                // It is only for an emergency; saving says what is wrong.
            }
        });
    }

    void MainWindow::dropSafe()
    {
        if (keeping_.joinable())
            keeping_.join();
        if (keptRevision_ != 0)
            recovery::drop(configurationFile("recovery"), programs::ownNumber());
        keptRevision_ = 0;
        keptAt_ = std::chrono::steady_clock::now();
    }

    bool MainWindow::offerRecovered()
    {
        const auto all = recovery::find(configurationFile("recovery"), programs::isRunning);
        for (const auto& one : all)
        {
            const std::string name = one.origin.empty() ? "Untitled" : utf8(one.origin.filename());
            const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(std::filesystem::file_time_type::clock::now() - one.when).count();
            const std::string ago = minutes < 2 ? "a moment ago" : minutes < 120 ? std::to_string(minutes) + " minutes ago" : minutes < 48 * 60 ? std::to_string(minutes / 60) + " hours ago" : std::to_string(minutes / 60 / 24) + " days ago";
            const ButtonType restore("Restore", ButtonBar::ButtonData::YES), forget("Delete It", ButtonBar::ButtonData::NO), later("Later", ButtonBar::ButtonData::CANCEL_CLOSE);
            Alert alert(Alert::AlertType::CONFIRMATION, "There is a copy of it with changes that were not saved, made " + ago + ".", restore, forget, later);
            alert.initOwner(&stage_);
            alert.setTitle(APP_NAME);
            alert.setHeaderText("The program has not ended properly with \"" + name + "\".");
            const auto answer = alert.showAndWait();
            if (answer == forget)
                recovery::drop(one);
            if (answer != restore)
                continue;
            try
            {
                file::Contents contents = file::load(one.file);
                dropSafe();
                reset();
                editor_.document.replace(std::move(contents.model));
                editor_.document.adjust([](Model&) {}, true); // it still has to be saved
                editor_.setCamera(contents.camera);
                path_ = one.origin;
                // The copy is kept until this program has one of its own.
                recovery::keep(configurationFile("recovery"), programs::ownNumber(), {editor_.document.model(), editor_.camera(), {}}, path_);
                keptRevision_ = editor_.document.revision();
                recovery::drop(one);
                update();
                showStatus("Restored. Save it to keep it.");
                return true;
            }
            catch (const std::exception& error)
            {
                showError("The copy of \"" + name + "\" cannot be read.", error.what());
            }
        }
        return false;
    }

    void MainWindow::resetWorkspace()
    {
        for (const auto& [kind, one] : panels_)
        {
            one->hide();
            one->forgetPlace();
        }
        resetBars();
        update();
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
            const bool isGround = extension == ".dem" || extension == ".asc", isDxf = extension == ".dxf";
            if (extension != ".obj" && extension != ".3ds" && extension != ".dae" && !isGround && !isDxf)
            {
                if (!decodeImage(data))
                    throw std::runtime_error("It is no picture that can be read.");
                const auto use = dialogs::askPictureUse(stage_);
                viewport_->requestFocus();
                if (use == dialogs::PictureUse::Photo)
                    addPhoto(utf8(path->filename()), data);
                else if (use)
                    editor_.placePicture(utf8(path->filename()), data, *use == dialogs::PictureUse::Texture);
                update();
                return;
            }
            // COLLADA says itself in what it is measured.
            static bool objUp = true, threeUp = false;
            const auto ground = isGround ? dialogs::askGround(stage_) : std::nullopt;
            const auto dxf = isDxf ? dialogs::askDxf(stage_, imports::unitOfDxf(data)) : std::nullopt;
            const auto options = extension == ".dae" || isGround || isDxf ? imports::ObjOptions{} : extension == ".3ds" ? dialogs::askObj(stage_, "Import 3DS", threeUp) : dialogs::askObj(stage_, "Import Wavefront OBJ", objUp);
            viewport_->requestFocus();
            if (!options || (isGround && !ground) || (isDxf && !dxf))
                return;
            const auto fileBeside = [&](const std::string& other) -> std::optional<Bytes> {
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
            };
            const imports::Imported read = isGround ? imports::fromHeights(data, *ground) : isDxf ? imports::fromDxf(data, *dxf) : extension == ".dae" ? imports::fromCollada(data, options->merge, fileBeside) : extension == ".3ds" ? imports::from3ds(data, *options, fileBeside) : imports::fromObj(data, *options, fileBeside);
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
            if (read.faces == 0)
                told = "Imported: " + std::to_string(read.edges) + (read.edges == 1 ? " edge." : " edges.");
            if (!read.unread.empty())
            {
                told += " Left out:";
                for (const std::string& kind : read.unread)
                    told += (told.ends_with(':') ? " " : ", ") + kind;
                told += ".";
            }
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

    void MainWindow::exportPicture(Id material)
    {
        const Model& model = editor_.document.model();
        const auto picture = model.materials.has(material) ? model.textures.find(model.materials[material].texture) : model.textures.end();
        if (picture == model.textures.end())
            return;
        const auto bytes = picture->second;
        const std::string name = picture->first, extension = utf8(std::filesystem::path(std::u8string(name.begin(), name.end())).extension());
        if (const auto path = files::askSave(stage_, "Export Picture", {"Pictures", {extension.empty() ? ".png" : extension}, files::pictures().place}, name))
            try
            {
                file::writeBytes(*path, *bytes);
            }
            catch (const std::exception& error)
            {
                showError("\"" + utf8(path->filename()) + "\" cannot be saved.", error.what());
            }
    }

    void MainWindow::reloadPicture(Id material)
    {
        const auto chosen = choosePicture(panelContext_);
        if (!chosen || !editor_.document.model().materials.has(material))
            return;
        Material now = editor_.document.model().materials[material];
        now.texture = chosen->first;
        commands::changeMaterial(editor_.document, material, now, chosen->second);
        update();
    }

    void MainWindow::reloadComponent(Id definition)
    {
        const auto path = files::askOpen(stage_, "Reload Component", files::components());
        if (!path || !editor_.document.model().definitions.has(definition))
            return;
        try
        {
            const auto clip = commands::clipOf(file::load(*path).model, editor_.document.model().definition(definition).name);
            editor_.tool().cancel();
            commands::replaceContent(editor_.document, definition, clip);
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path->filename()) + "\" cannot be loaded.", error.what());
        }
    }

    void MainWindow::saveComponent(Id definition)
    {
        if (!editor_.document.model().definitions.has(definition))
            return;
        const auto path = files::askSave(stage_, "Save Component As", files::components(), editor_.document.model().definition(definition).name + ".csk");
        if (!path)
            return;
        try
        {
            file::save(*path, {commands::modelOf(editor_.document.model(), definition), editor_.camera(), {}});
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path->filename()) + "\" cannot be saved.", error.what());
        }
    }
}
