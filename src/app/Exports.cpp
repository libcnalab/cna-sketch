// SPDX-License-Identifier: MIT
#include "app/Exports.hpp"

#include <array>
#include <cmath>

#include "app/Configuration.hpp"
#include "app/Dialogs.hpp"
#include "app/Files.hpp"
#include "app/Printing.hpp"
#include "core/Commands.hpp"
#include "core/Export.hpp"
#include "core/File.hpp"

namespace sketch::app
{
    using dialogs::line;
    using dialogs::option;

    namespace
    {
        constexpr int LARGEST = 8192;

        std::filesystem::path named(const std::filesystem::path& model, const std::string& extension)
        {
            std::filesystem::path name = model.empty() ? std::filesystem::path("Untitled") : model.stem();
            return name += extension;
        }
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
        if (!dialogs::ask(stage_, "Export a Picture", box, width))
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
        viewport_.take({width_, static_cast<int>(*h), transparent_, smooth_, std::nullopt}, [this, path = *path](const sketch::Image& image, const std::string& reason) {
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

    std::pair<std::shared_ptr<VBox>, std::function<std::optional<Exports::Page>()>> Exports::askPage()
    {
        struct Paper
        {
            const char* name;
            double width, height;
        };
        static constexpr std::array PAPERS{Paper{"A4", 210, 297}, Paper{"A3", 297, 420}, Paper{"A5", 148, 210}, Paper{"Letter", 215.9, 279.4}, Paper{"Legal", 215.9, 355.6}};
        const double shape = std::max(1.0, viewport_.getWidth()) / std::max(1.0, viewport_.getHeight());
        std::vector<std::string> names;
        for (const Paper& one : PAPERS)
            names.emplace_back(one.name);
        auto paper = dialogs::choice(names, paper_), way = dialogs::choice({"Portrait", "Landscape"}, shape > 1 ? 1 : 0);
        auto white = option("White instead of sky and ground", white_);
        auto scale = std::make_shared<TextField>(scale_);
        scale->setPrefColumnCount(6);
        scale->setPromptText("fits");
        const bool parallel = !editor_.camera().perspective;
        scale->setDisable(!parallel);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Paper", paper), line("Page", way), line("Scale  1 :", scale, parallel ? "empty: as large as it fits" : "only without perspective"), white);
        return {box, [this, paper, way, white, scale, shape, parallel]() -> std::optional<Page> {
                    std::optional<double> times;
                    if (const std::string text = scale->getText(); parallel && !text.empty())
                    {
                        times = parseNumber(text);
                        if (!times || *times < 0.001 || *times > 1e7)
                        {
                            fail("This is no scale.", "\"" + text + "\" is no number. Write 50 for 1 : 50.");
                            return std::nullopt;
                        }
                    }
                    if (parallel)
                        scale_ = scale->getText();
                    paper_ = dialogs::chosenIn(*paper);
                    white_ = white->isSelected();
                    const Paper& one = PAPERS[static_cast<std::size_t>(paper_)];
                    return Page{pdf::layOut(one.width, one.height, dialogs::chosenIn(*way) == 1, 10, shape, times), one.name};
                }};
    }

    void Exports::drawPage(const Page& page, const std::string& title, std::function<void(const Bytes&)> done)
    {
        editor_.tool().cancel();
        Viewport::Shot shot{page.sheet.pixelsWide, page.sheet.pixelsHigh, white_, true, std::nullopt};
        if (page.sheet.shownHeight)
        {
            shot.camera = editor_.camera();
            shot.camera->height = *page.sheet.shownHeight;
        }
        viewport_.take(shot, [this, sheet = page.sheet, title, done = std::move(done)](const sketch::Image& image, const std::string& reason) {
            try
            {
                if (!reason.empty())
                    throw std::runtime_error(reason);
                done(pdf::write(sheet, image, title));
            }
            catch (const std::exception& error)
            {
                fail("The page cannot be made.", error.what());
            }
        });
    }

    void Exports::pdf(const std::filesystem::path& model)
    {
        const auto [box, chosen] = askPage();
        if (!dialogs::ask(stage_, "Export a PDF", box))
            return;
        const auto page = chosen();
        if (!page)
            return;
        const auto path = files::askSave(stage_, "Export a PDF", {"PDF", {".pdf"}, "exports"}, utf8(named(model, ".pdf")));
        if (!path)
            return;
        drawPage(*page, utf8(path->stem()), [this, path = *path](const Bytes& file) {
            file::writeBytes(path, file);
            tell("Exported \"" + utf8(path.filename()) + "\".");
        });
    }

    void Exports::print(const std::filesystem::path& model)
    {
        const auto [box, chosen] = askPage();
        std::vector<std::string> names{"Default printer"};
        const auto all = printing::printers();
        names.insert(names.end(), all.begin(), all.end());
        auto printer = dialogs::choice(names, printer_ < static_cast<int>(names.size()) ? printer_ : 0);
        auto copies = std::make_shared<TextField>("1");
        copies->setPrefColumnCount(4);
        box->getChildren().add(0, line("Printer", printer));
        box->getChildren().add(line("Copies", copies));
        if (!dialogs::ask(stage_, "Print", box))
            return;
        const auto page = chosen();
        if (!page)
            return;
        const auto count = parseNumber(copies->getText());
        if (!count || *count < 1 || *count > 999 || *count != std::floor(*count))
        {
            fail("It cannot be printed.", "The number of copies is a number from 1 to 999.");
            return;
        }
        printer_ = dialogs::chosenIn(*printer);
        const std::string title = utf8(named(model, "")), to = printer_ == 0 ? "" : names[static_cast<std::size_t>(printer_)];
        drawPage(*page, title, [this, title, to, paper = page->paper, count = static_cast<int>(*count)](const Bytes& file) {
            // The printing system takes a copy, so the file is of no use afterwards.
            const auto path = configurationFile("print.pdf");
            file::writeBytes(path, file);
            const auto remove = [&] {
                std::error_code ignored;
                std::filesystem::remove(path, ignored);
            };
            try
            {
                printing::send(path, to, paper, title, count);
            }
            catch (...)
            {
                remove();
                throw;
            }
            remove();
            tell("Sent to " + (to.empty() ? std::string("the printer") : "\"" + to + "\"") + ".");
        });
    }

    void Exports::obj(const std::filesystem::path& model)
    {
        const auto& units = dialogs::units();
        std::vector<std::string> names;
        for (const auto& one : units)
            names.push_back(one.first);
        auto unit = dialogs::choice(names, unit_);
        const bool any = !editor_.document.selection().empty();
        auto only = option("Only what is selected", false), up = option("Y is up", yUp_), triangles = option("Divide all faces into triangles", triangles_), sides = option("Both sides of faces that have two materials", bothSides_), edges = option("Edges", objEdges_);
        only->setDisable(!any);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Units", unit), only, up, triangles, sides, edges);
        if (!dialogs::ask(stage_, "Export Wavefront OBJ", box))
            return;
        unit_ = dialogs::chosenIn(*unit);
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
        if (!dialogs::ask(stage_, "Export glTF", box))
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
