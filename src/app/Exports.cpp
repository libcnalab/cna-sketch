// SPDX-License-Identifier: MIT
#include "app/Exports.hpp"

#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/control/DialogPane.hpp"
#include "app/Configuration.hpp"
#include "app/Files.hpp"
#include "core/Commands.hpp"
#include "core/Export.hpp"
#include "core/File.hpp"

namespace sketch::app
{
    namespace
    {
        constexpr int LARGEST = 8192;

        std::shared_ptr<CheckBox> option(const std::string& text, bool value)
        {
            auto box = std::make_shared<CheckBox>(text);
            box->setMinWidth(Region::USE_PREF_SIZE);
            box->setSelected(value);
            return box;
        }
        std::shared_ptr<HBox> line(const std::string& label, const std::shared_ptr<Node>& control, const std::string& after = {})
        {
            auto name = std::make_shared<Label>(label);
            name->setMinWidth(70);
            auto row = std::make_shared<HBox>(8);
            row->setAlignment(Pos::CENTER_LEFT);
            row->getChildren().addAll(name, control);
            if (!after.empty())
                row->getChildren().add(std::make_shared<Label>(after));
            return row;
        }
        std::filesystem::path named(const std::filesystem::path& model, const std::string& extension)
        {
            std::filesystem::path name = model.empty() ? std::filesystem::path("Untitled") : model.stem();
            return name += extension;
        }
    }

    bool Exports::ask(const std::string& title, const std::shared_ptr<Node>& content, std::shared_ptr<Node> focus)
    {
        Alert alert(Alert::AlertType::NONE, "", ButtonType::OK, ButtonType::CANCEL);
        alert.initOwner(&stage_);
        alert.setTitle(title);
        alert.setHeaderText("");
        auto name = std::make_shared<Label>(title);
        name->setStyle("-fx-font-weight: bold; -fx-font-size: 1.15em;");
        auto all = std::make_shared<VBox>(10);
        all->getChildren().addAll(name, content);
        alert.getDialogPane()->setContent(all);
        // Return means OK, wherever the focus would have been.
        if (!focus)
            focus = alert.getDialogPane()->lookupButton(ButtonType::OK);
        application::Platform::runLater([focus] {
            if (focus)
                focus->requestFocus();
        });
        return alert.showAndWait() == ButtonType::OK;
    }

    Model Exports::content(bool selectionOnly) const
    {
        if (!selectionOnly)
            return editor_.document.model();
        commands::Clip clip = commands::copy(editor_.document);
        Definition group = std::move(clip.content);
        group.kind = Definition::Kind::Group;
        group.name = "Selection";
        group.touch();
        Instance instance;
        instance.definition = clip.model.definitions.add(std::make_shared<const Definition>(std::move(group)));
        instance.at = clip.place;
        Definition root;
        root.kind = Definition::Kind::Model;
        root.instances.add(instance);
        clip.model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
        return std::move(clip.model);
    }

    void Exports::write(const std::string& title, const std::string& kind, const std::vector<std::string>& extensions, const std::filesystem::path& model,
                        const std::function<std::vector<std::pair<std::string, Bytes>>(const std::filesystem::path&)>& make)
    {
        const auto path = files::askSave(stage_, title, {kind, extensions, "exports"}, utf8(named(model, extensions.front())));
        if (!path)
            return;
        try
        {
            const auto all = make(*path);
            // The user was asked about the first one; the others may belong to something else.
            std::string there;
            for (std::size_t i = 1; i < all.size(); ++i)
                if (std::filesystem::exists(path->parent_path() / std::filesystem::path(std::u8string(all[i].first.begin(), all[i].first.end()))))
                    there += "\n" + all[i].first;
            const auto save = [this, all, path = *path] {
                try
                {
                    for (std::size_t i = 0; i < all.size(); ++i)
                    {
                        const auto to = i == 0 ? path : path.parent_path() / std::filesystem::path(std::u8string(all[i].first.begin(), all[i].first.end()));
                        std::filesystem::create_directories(to.parent_path());
                        file::writeBytes(to, all[i].second);
                    }
                    tell("Exported \"" + utf8(path.filename()) + "\"" + (all.size() > 1 ? " with " + std::to_string(all.size() - 1) + (all.size() == 2 ? " more file." : " more files.") : "."));
                }
                catch (const std::exception& error)
                {
                    fail("\"" + utf8(path.filename()) + "\" cannot be exported.", error.what());
                }
            };
            if (there.empty())
                save();
            else
                editor_.confirm("These files are there already. Replace them?\n" + there, save);
        }
        catch (const std::exception& error)
        {
            fail("\"" + utf8(path->filename()) + "\" cannot be exported.", error.what());
        }
    }

    void Exports::picture(const std::filesystem::path& model)
    {
        const double shape = std::max(1.0, viewport_.getHeight()) / std::max(1.0, viewport_.getWidth());
        const int start = width_ > 0 ? width_ : static_cast<int>(viewport_.getWidth());
        auto width = std::make_shared<TextField>(std::to_string(start)), height = std::make_shared<TextField>(std::to_string(static_cast<int>(std::lround(start * shape))));
        width->setPrefColumnCount(6);
        height->setPrefColumnCount(6);
        auto keep = option("Keep the proportions of the view", true), smooth = option("Smooth edges", smooth_), transparent = option("Transparent background", transparent_);
        const auto follow = [keep](const std::shared_ptr<TextField>& from, const std::shared_ptr<TextField>& to, double times) {
            return [keep, times, to = to.get(), from = from.get()] {
                // Only what the user types counts; the other one follows.
                if (const auto value = parseNumber(from->getText()); value && *value >= 1 && *value <= 1e6 && keep->isSelected() && from->isFocused())
                    to->setText(std::to_string(std::max(1L, std::lround(*value * times))));
            };
        };
        width->textProperty().addListener([then = follow(width, height, shape)](const auto&, const std::string&, const std::string&) { then(); });
        height->textProperty().addListener([then = follow(height, width, 1 / shape)](const auto&, const std::string&, const std::string&) { then(); });
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Width", width, "pixels"), line("Height", height, "pixels"), keep, smooth, transparent);
        if (!ask("Export a Picture", box, width))
            return;
        const auto w = parseNumber(width->getText()), h = parseNumber(height->getText());
        if (!w || !h || *w < 1 || *h < 1 || *w > LARGEST || *h > LARGEST)
        {
            fail("The picture cannot be exported.", "Width and height are numbers from 1 to " + std::to_string(LARGEST) + ".");
            return;
        }
        width_ = static_cast<int>(*w);
        smooth_ = smooth->isSelected();
        transparent_ = transparent->isSelected();
        const auto path = files::askSave(stage_, "Export a Picture", {"PNG pictures", {".png"}, "exports"}, utf8(named(model, ".png")));
        if (!path)
            return;
        editor_.tool().cancel();
        viewport_.take({width_, static_cast<int>(*h), transparent_, smooth_}, [this, path = *path](const sketch::Image& image, const std::string& reason) {
            try
            {
                if (!reason.empty())
                    throw std::runtime_error(reason);
                file::writeBytes(path, encodePng(image));
                tell("Exported \"" + utf8(path.filename()) + "\", " + std::to_string(image.width) + " x " + std::to_string(image.height) + " pixels.");
            }
            catch (const std::exception& error)
            {
                fail("\"" + utf8(path.filename()) + "\" cannot be exported.", error.what());
            }
        });
    }

    void Exports::obj(const std::filesystem::path& model)
    {
        static const std::vector<std::pair<std::string, double>> units{{"Millimeters", 1}, {"Centimeters", 10}, {"Meters", 1000}, {"Inches", 25.4}, {"Feet", 304.8}};
        auto unit = std::make_shared<ComboBox<std::string>>();
        for (const auto& one : units)
            unit->getItems().add(one.first);
        unit->getSelectionModel()->select(unit_);
        const bool any = !editor_.document.selection().empty();
        auto only = option("Only what is selected", false), up = option("Y is up", yUp_), triangles = option("Divide all faces into triangles", triangles_), sides = option("Both sides of faces that have two materials", bothSides_), edges = option("Edges", objEdges_);
        only->setDisable(!any);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Units", unit), only, up, triangles, sides, edges);
        if (!ask("Export Wavefront OBJ", box))
            return;
        unit_ = std::max(0, unit->getSelectionModel()->getSelectedIndex());
        yUp_ = up->isSelected();
        triangles_ = triangles->isSelected();
        bothSides_ = sides->isSelected();
        objEdges_ = edges->isSelected();
        editor_.tool().cancel();
        write("Export Wavefront OBJ", "Wavefront OBJ", {".obj"}, model, [&](const std::filesystem::path& path) {
            std::vector<std::pair<std::string, Bytes>> all;
            for (auto& one : exports::toObj(content(any && only->isSelected()), utf8(path.stem()), {units[static_cast<std::size_t>(unit_)].second, yUp_, triangles_, objEdges_, bothSides_}))
                all.emplace_back(std::move(one.name), std::move(one.data));
            return all;
        });
    }

    void Exports::gltf(const std::filesystem::path& model)
    {
        const bool any = !editor_.document.selection().empty();
        auto only = option("Only what is selected", false), edges = option("Edges", gltfEdges_);
        only->setDisable(!any);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(std::make_shared<Label>("A file that ends with .glb holds everything; with .gltf\nthe geometry and the textures are in files beside it."), only, edges);
        if (!ask("Export glTF", box))
            return;
        gltfEdges_ = edges->isSelected();
        editor_.tool().cancel();
        write("Export glTF", "glTF 2.0", {".glb", ".gltf"}, model, [&](const std::filesystem::path& path) {
            std::vector<std::pair<std::string, Bytes>> all;
            for (auto& one : exports::toGltf(content(any && only->isSelected()), utf8(path.stem()), {gltfEdges_, path.extension() != ".gltf"}))
                all.emplace_back(std::move(one.name), std::move(one.data));
            return all;
        });
    }
}
