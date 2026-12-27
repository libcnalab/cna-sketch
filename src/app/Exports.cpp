// SPDX-License-Identifier: MIT
#include "app/Exports.hpp"

#include <array>
#include <cmath>

#include "CNAUI/scene/control/DialogPane.hpp"
#include "CNAUI/scene/control/ProgressBar.hpp"
#include "app/Configuration.hpp"
#include "app/Dialogs.hpp"
#include "app/Files.hpp"
#include "app/Printing.hpp"
#include "core/Commands.hpp"
#include "core/Export.hpp"
#include "core/File.hpp"
#include "core/Film.hpp"

namespace sketch::app
{
    using dialogs::line;
    using dialogs::option;

    namespace
    {
        constexpr int LARGEST = 8192;
        constexpr int FILM_QUALITY = 92;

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

    Exports::SizeFields Exports::askSize(double start)
    {
        const double shape = std::max(1.0, viewport_.getHeight()) / std::max(1.0, viewport_.getWidth());
        SizeFields made{std::make_shared<TextField>(std::to_string(std::lround(start))), std::make_shared<TextField>(std::to_string(std::lround(start * shape))), option("Keep the proportions of the view", true)};
        made.width->setPrefColumnCount(6);
        made.height->setPrefColumnCount(6);
        const auto follow = [keep = made.keep](const std::shared_ptr<TextField>& from, const std::shared_ptr<TextField>& to, double times) {
            return [keep, times, to = to.get(), from = from.get()] {
                // Only what the user types counts; the other one follows.
                if (const auto value = parseNumber(from->getText()); value && *value >= 1 && *value <= 1e6 && keep->isSelected() && from->isFocused())
                    to->setText(std::to_string(std::max(1L, std::lround(*value * times))));
            };
        };
        made.width->textProperty().addListener([then = follow(made.width, made.height, shape)](const auto&, const std::string&, const std::string&) { then(); });
        made.height->textProperty().addListener([then = follow(made.height, made.width, 1 / shape)](const auto&, const std::string&, const std::string&) { then(); });
        return made;
    }

    std::optional<std::pair<int, int>> Exports::sizeIn(const SizeFields& fields, int largest) const
    {
        const auto w = parseNumber(fields.width->getText()), h = parseNumber(fields.height->getText());
        if (w && h && *w >= 1 && *h >= 1 && *w <= largest && *h <= largest)
            return std::pair{static_cast<int>(*w), static_cast<int>(*h)};
        fail("This is no size of a picture.", "Width and height are numbers from 1 to " + std::to_string(largest) + ".");
        return std::nullopt;
    }

    void Exports::picture(const std::filesystem::path& model)
    {
        const auto [width, height, keep] = askSize(width_ > 0 ? width_ : viewport_.getWidth());
        auto smooth = option("Smooth edges", smooth_), transparent = option("Transparent background", transparent_);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Width", width, "pixels"), line("Height", height, "pixels"), keep, smooth, transparent);
        if (!dialogs::ask(stage_, "Export a Picture", box, width))
            return;
        const auto size = sizeIn({width, height, keep}, LARGEST);
        if (!size)
            return;
        width_ = size->first;
        smooth_ = smooth->isSelected();
        transparent_ = transparent->isSelected();
        const auto path = files::askSave(stage_, "Export a Picture", {"PNG pictures", {".png"}, "exports"}, utf8(named(model, ".png")));
        if (!path)
            return;
        editor_.tool().cancel();
        viewport_.take({width_, size->second, transparent_, smooth_, std::nullopt}, [this, path = *path](const sketch::Image& image, const std::string& reason) {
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

    /// A film that is being made. Whoever holds it last lets it end; the model is then as it was.
    struct Exports::Filming
    {
        Filming(Editor& of, Model model) : editor(of), before(std::move(model)) {}
        Filming(const Filming&) = delete;
        Filming& operator=(const Filming&) = delete;
        ~Filming()
        {
            editor.document.adjust([this](Model& model) { model = std::move(before); });
            editor.changed();
        }
        Editor& editor;
        Model before;
        std::vector<film::Frame> frames;
        std::size_t done = 0;
        Viewport::Shot shot;
        Camera from, to;
        std::optional<std::size_t> scene;
        std::optional<film::Avi> avi;
        std::filesystem::path path;
        std::vector<std::filesystem::path> written; ///< the single pictures
        std::shared_ptr<Alert> window;
        std::shared_ptr<ProgressBar> bar;
        std::shared_ptr<Label> says;
        bool isOver = false;
    };

    void Exports::animation(const std::filesystem::path& model)
    {
        constexpr int LARGEST_FILM = 4096;
        const auto [width, height, keep] = askSize(filmWidth_);
        auto rate = std::make_shared<TextField>(std::to_string(rate_));
        rate->setPrefColumnCount(6);
        auto kind = dialogs::choice({"Film (AVI)", "Single pictures (PNG)"}, filmKind_);
        auto again = option("Return to the first scene at the end", again_), smooth = option("Smooth edges", smooth_);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Kind", kind), line("Width", width, "pixels"), line("Height", height, "pixels"), keep, line("Speed", rate, "pictures a second"), again, smooth);
        if (!dialogs::ask(stage_, "Export the Animation", box, width))
            return;
        const auto size = sizeIn({width, height, keep}, LARGEST_FILM);
        if (!size)
            return;
        const auto speed = parseNumber(rate->getText());
        if (!speed || *speed < 1 || *speed > 60)
        {
            fail("This is no speed.", "A second has from 1 to 60 pictures.");
            return;
        }
        filmWidth_ = size->first;
        rate_ = static_cast<int>(*speed);
        filmKind_ = dialogs::chosenIn(*kind);
        again_ = again->isSelected();
        smooth_ = smooth->isSelected();
        const bool isFilm = filmKind_ == 0;
        auto frames = film::frames(editor_.document.model(), rate_, again_);
        if (frames.empty())
        {
            fail("There is no animation.", "It needs two scenes that are included in it.");
            return;
        }
        const auto path = files::askSave(stage_, "Export the Animation", isFilm ? files::Kind{"AVI films", {".avi"}, "exports"} : files::Kind{"PNG pictures", {".png"}, "exports"}, utf8(named(model, isFilm ? ".avi" : ".png")));
        if (!path)
            return;
        const auto start = [this, isFilm, frames = std::move(frames), path = *path, size = *size] {
            editor_.tool().cancel();
            auto filming = std::make_shared<Filming>(editor_, editor_.document.model());
            filming->frames = frames;
            filming->path = path;
            filming->shot = {size.first, size.second, false, smooth_, editor_.camera()};
            filming->to = editor_.camera();
            try
            {
                if (isFilm)
                    filming->avi.emplace(path, size.first, size.second, rate_);
            }
            catch (const std::exception& error)
            {
                fail("\"" + utf8(path.filename()) + "\" cannot be exported.", error.what());
                return;
            }
            filming->bar = std::make_shared<ProgressBar>(0);
            filming->bar->setPrefWidth(320);
            filming->says = std::make_shared<Label>();
            auto content = std::make_shared<VBox>(10);
            content->getChildren().addAll(filming->says, filming->bar);
            filming->window = std::make_shared<Alert>(Alert::AlertType::NONE, "", ButtonType::CANCEL);
            filming->window->initOwner(&stage_);
            filming->window->setTitle("Export the Animation");
            filming->window->setHeaderText("");
            filming->window->getDialogPane()->setContent(content);
            filming->window->setOnHidden([weak = std::weak_ptr(filming)](const auto&) {
                if (const auto one = weak.lock())
                    one->isOver = true;
            });
            filming->window->show();
            film(filming);
        };
        if (!isFilm)
            if (const auto first = pictureOf(*path, 1); std::filesystem::exists(first))
            {
                editor_.confirm("Pictures like \"" + utf8(first.filename()) + "\" are there already. Replace them?", start);
                return;
            }
        start();
    }

    std::filesystem::path Exports::pictureOf(const std::filesystem::path& path, std::size_t number)
    {
        std::string digits = std::to_string(number);
        digits.insert(0, digits.size() < 4 ? 4 - digits.size() : 0, '0');
        auto name = path.stem();
        name += " " + digits;
        name += path.extension();
        return path.parent_path() / name;
    }

    void Exports::film(const std::shared_ptr<Filming>& it)
    {
        const auto end = [this, it](const std::string& reason) {
            it->isOver = true;
            it->window->close();
            it->window.reset();
            if (reason.empty())
                return;
            std::error_code ignored;
            for (const auto& one : it->written)
                std::filesystem::remove(one, ignored);
            fail("\"" + utf8(it->path.filename()) + "\" cannot be exported.", reason);
        };
        const film::Frame frame = it->frames[it->done];
        const auto& scenes = it->before.scenes;
        if (it->scene != frame.scene)
        {
            // What a scene keeps comes at once, the camera on its way; as when it is played.
            it->scene = frame.scene;
            it->from = it->to;
            if (scenes[frame.scene].keepsCamera)
                it->to = scenes[frame.scene].camera;
            commands::show(editor_.document, scenes[frame.scene]);
            editor_.changed();
        }
        it->shot.camera = Editor::onTheWay(it->from, it->to, frame.part, {static_cast<double>(it->shot.width), static_cast<double>(it->shot.height)});
        it->says->setText("Picture " + std::to_string(it->done + 1) + " of " + std::to_string(it->frames.size()));
        it->bar->setProgress(static_cast<double>(it->done) / static_cast<double>(it->frames.size()));
        viewport_.take(it->shot, [this, it, end](const sketch::Image& image, const std::string& reason) {
            if (it->isOver)
            {
                it->window.reset();
                std::error_code ignored;
                for (const auto& one : it->written)
                    std::filesystem::remove(one, ignored);
                tell("The animation was not exported.");
                return;
            }
            try
            {
                if (!reason.empty())
                    throw std::runtime_error(reason);
                if (it->avi)
                    it->avi->add(encodeJpeg(image, FILM_QUALITY));
                else
                {
                    const auto path = pictureOf(it->path, it->done + 1);
                    file::writeBytes(path, encodePng(image));
                    it->written.push_back(path);
                }
                if (++it->done < it->frames.size())
                {
                    film(it);
                    return;
                }
                if (it->avi)
                    it->avi->finish();
                end({});
                tell("Exported \"" + utf8(it->path.filename()) + "\", " + std::to_string(it->frames.size()) + " pictures.");
            }
            catch (const std::exception& error)
            {
                end(error.what());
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

    void Exports::report(const std::filesystem::path& model)
    {
        editor_.tool().cancel();
        const bool only = !editor_.document.selection().empty();
        write(only ? "Generate Report of What Is Selected" : "Generate Report", "Table", {".csv"}, model, [&](const std::filesystem::path& path) {
            std::vector<std::pair<std::string, Bytes>> all;
            for (auto& one : exports::toReport(content(only), utf8(path.stem())))
                all.emplace_back(std::move(one.name), std::move(one.data));
            return all;
        });
    }

    void Exports::dxf(const std::filesystem::path& model)
    {
        const auto& units = dialogs::units();
        std::vector<std::string> names;
        for (const auto& one : units)
            names.push_back(one.first);
        auto unit = dialogs::choice(names, dxfUnit_);
        const bool any = !editor_.document.selection().empty();
        auto only = option("Only what is selected", false), faces = option("Faces", dxf_.faces), edges = option("Edges", dxf_.edges);
        only->setDisable(!any);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(line("Units", unit), only, faces, edges);
        if (!dialogs::ask(stage_, "Export DXF", box))
            return;
        dxfUnit_ = dialogs::chosenIn(*unit);
        dxf_ = {units[static_cast<std::size_t>(dxfUnit_)].second, faces->isSelected(), edges->isSelected()};
        editor_.tool().cancel();
        write("Export DXF", "DXF", {".dxf"}, model, [&](const std::filesystem::path& path) {
            std::vector<std::pair<std::string, Bytes>> all;
            for (auto& one : exports::toDxf(content(any && only->isSelected()), utf8(path.stem()), dxf_))
                all.emplace_back(std::move(one.name), std::move(one.data));
            return all;
        });
    }

    void Exports::collada(const std::filesystem::path& model)
    {
        const bool any = !editor_.document.selection().empty();
        auto only = option("Only what is selected", false), triangles = option("Divide all faces into triangles", collada_.triangles), sides = option("Both sides of faces that have two materials", collada_.bothSides), edges = option("Edges", collada_.edges);
        only->setDisable(!any);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(only, triangles, sides, edges);
        if (!dialogs::ask(stage_, "Export COLLADA", box))
            return;
        collada_ = {edges->isSelected(), sides->isSelected(), triangles->isSelected()};
        editor_.tool().cancel();
        write("Export COLLADA", "COLLADA", {".dae"}, model, [&](const std::filesystem::path& path) {
            std::vector<std::pair<std::string, Bytes>> all;
            for (auto& one : exports::toCollada(content(any && only->isSelected()), utf8(path.stem()), collada_))
                all.emplace_back(std::move(one.name), std::move(one.data));
            return all;
        });
    }
}
