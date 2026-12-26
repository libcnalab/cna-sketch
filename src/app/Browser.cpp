// SPDX-License-Identifier: MIT
#include "app/Browser.hpp"

#include <algorithm>
#include <sstream>

#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/layout/FlowPane.hpp"
#include "CNAUI/scene/shape/Polygon.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"
#include "CNAUI/stage/DirectoryChooser.hpp"
#include "CNAUI/stage/FileChooser.hpp"
#include "app/ColorEditor.hpp"
#include "app/Configuration.hpp"
#include "core/Collections.hpp"

namespace sketch::app
{
    std::shared_ptr<VBox> column()
    {
        auto box = std::make_shared<VBox>(6);
        box->setPadding(Insets(8));
        return box;
    }
    std::shared_ptr<HBox> line(std::vector<std::shared_ptr<Node>> parts)
    {
        auto box = std::make_shared<HBox>(6);
        box->setAlignment(Pos::CENTER_LEFT);
        box->getChildren().addAll(std::move(parts));
        return box;
    }
    std::shared_ptr<Label> note(const std::string& text)
    {
        auto label = std::make_shared<Label>(text);
        label->setWrapText(true);
        return label;
    }

    std::optional<std::pair<std::string, Bytes>> choosePicture(Context& context, stage::Window* owner)
    {
        stage::FileChooser chooser;
        chooser.setTitle("Choose a Picture");
        chooser.getExtensionFilters().add(stage::FileChooser::ExtensionFilter("Pictures", "*.png", "*.jpg", "*.jpeg", "*.bmp", "*.gif", "*.tga"));
        const auto path = chooser.showOpenDialog(owner);
        if (!path)
            return std::nullopt;
        try
        {
            Bytes bytes = file::readBytes(*path);
            if (!decodeImage(bytes))
                throw std::runtime_error("It is no picture that can be read.");
            return std::pair{utf8(path->filename()), std::move(bytes)};
        }
        catch (const std::exception& error)
        {
            context.showError("\"" + utf8(path->filename()) + "\" cannot be used.", error.what());
            return std::nullopt;
        }
    }

    Browser::Browser(Context& context, const std::string& title, double width, double height, std::string directory, std::string extension, std::vector<std::string> pages, bool wide)
        : Panel(context, title, width, height), directory_(std::move(directory)), extension_(std::move(extension)), pages_(std::move(pages)), wide_(wide)
    {
        shelves_[0].visited = {{Collection::Kind::InModel, "In Model"}};
        shelves_[1] = shelves_[0];
    }

    std::filesystem::path Browser::home() const { return configurationFile(directory_); }
    std::filesystem::path Browser::listFile() const { return configurationFile("Collections of " + directory_); }

    std::vector<Browser::Collection> Browser::collections() const
    {
        std::vector<Collection> all{{Collection::Kind::InModel, "In Model"}};
        for (const auto& group : groups())
            all.push_back({Collection::Kind::Library, group});
        for (const auto& own : collections::directoriesOf(home()))
            all.push_back({Collection::Kind::Directory, collections::nameOf(own / "."), own});
        for (auto& one : all)
            if (one.kind == Collection::Kind::Directory)
                one.name = utf8(one.path.filename());
        for (const auto& other : collections::readList(listFile()))
            all.push_back({Collection::Kind::Directory, utf8(other.filename()), other});
        return all;
    }

    std::string Browser::state() const
    {
        std::ostringstream text;
        text << page_ << ' ' << size_ << ' ' << refreshed_ << ' ' << list_ << second_;
        for (const Shelf& one : shelves_)
            text << '|' << static_cast<int>(one.now().kind) << one.now().name << utf8(one.now().path);
        return text.str() + '\n' + content();
    }

    void Browser::showPage(int number)
    {
        run([&] { page_ = number; });
    }

    void Browser::go(const Collection& collection, std::size_t shelf)
    {
        run([&] {
            Shelf& one = shelves_[shelf];
            if (one.now() == collection)
                return;
            one.visited.resize(one.at + 1);
            one.visited.push_back(collection);
            ++one.at;
        });
    }

    // ---- parts -------------------------------------------------------------------------------------

    void Browser::add(ContextMenu& menu, const std::string& text, std::function<void()> action, bool enabled)
    {
        auto entry = std::make_shared<MenuItem>(text);
        // Later: what is done may build the panel anew, and the menu belongs to it.
        entry->setOnAction([action = std::move(action)] { application::Platform::runLater(action); });
        entry->setDisable(!enabled);
        menu.getItems().add(entry);
    }

    std::shared_ptr<Button> Browser::tool(Icon icon, const std::string& tip, std::function<void()> action, bool enabled)
    {
        auto result = button("", std::move(action));
        result->setGraphic(iconFor(icon, 18));
        result->setPadding(Insets(3));
        result->setTooltip(std::make_shared<Tooltip>(tip));
        result->setDisable(!enabled);
        return result;
    }

    PicturePtr Browser::kept(const std::string& key, const std::function<sketch::Image()>& make)
    {
        if (pictures_.size() > 3000)
            pictures_.clear();
        PicturePtr& picture = pictures_[key];
        if (!picture)
            picture = toUi(make());
        return picture;
    }

    std::shared_ptr<Node> Browser::framed(const PicturePtr& picture, double size)
    {
        auto view = std::make_shared<image::ImageView>(picture);
        view->setFitWidth(size);
        view->setFitHeight(size);
        auto frame = std::make_shared<StackPane>();
        frame->getChildren().add(view);
        frame->setStyle("-fx-border-color: #9aa2aa; -fx-background-color: white;");
        frame->setMinSize(size + 2, size + 2);
        frame->setMaxSize(size + 2, size + 2);
        return frame;
    }

    void Browser::trying(const std::string& what, const std::function<void()>& action)
    {
        try
        {
            action();
        }
        catch (const std::exception& error)
        {
            context_.showError(what, error.what());
        }
    }

    void Browser::addSaving(ContextMenu& menu, const std::string& name, std::function<void(const std::filesystem::path&)> write)
    {
        add(menu, "Save As...", [this, name, write] {
            stage::FileChooser chooser;
            chooser.setTitle("Save As");
            chooser.getExtensionFilters().add(stage::FileChooser::ExtensionFilter("CNA Sketch " + directory_, "*" + extension_));
            chooser.setInitialFileName(utf8(collections::freePath({}, name, extension_)));
            auto path = chooser.showSaveDialog(window());
            if (!path)
                return;
            if (path->extension() != extension_)
                *path += extension_;
            trying("\"" + utf8(path->filename()) + "\" cannot be saved.", [&] { write(*path); });
            run([&] { ++refreshed_; });
        });
        auto into = std::make_shared<Menu>("Add to Collection");
        for (const Collection& one : collections())
            if (one.kind == Collection::Kind::Directory)
            {
                auto entry = std::make_shared<MenuItem>(one.name);
                entry->setMnemonicParsing(false);
                entry->setOnAction([this, name, write, path = one.path] {
                    trying("It cannot be added.", [&] { write(collections::freePath(path, name, extension_)); });
                    application::Platform::runLater([this] { run([&] { ++refreshed_; }); });
                });
                into->getItems().add(entry);
            }
        into->setDisable(into->getItems().isEmpty());
        menu.getItems().add(into);
    }

    void Browser::addDeleting(ContextMenu& menu, const std::filesystem::path& file)
    {
        add(menu, "Delete File", [this, file] {
            context_.editor.confirm("Delete the file \"" + utf8(file) + "\"? This cannot be undone.", [this, file] {
                trying("\"" + utf8(file.filename()) + "\" cannot be deleted.", [&] { std::filesystem::remove(file); });
                run([&] { ++refreshed_; });
            });
        });
    }

    // ---- a collection ------------------------------------------------------------------------------

    void Browser::fillDetails(ContextMenu& menu, std::size_t shelf)
    {
        const Collection now = shelves_[shelf].now();
        add(menu, "Open Collection...", [this, shelf] {
            stage::DirectoryChooser chooser;
            chooser.setTitle("Open Collection");
            const auto path = chooser.showDialog(window());
            if (!path)
                return;
            trying("The collection cannot be kept.", [&] {
                auto list = collections::readList(listFile());
                const auto all = collections();
                if (std::ranges::none_of(all, [&](const Collection& c) { return c.path == *path; }))
                {
                    list.push_back(*path);
                    collections::writeList(listFile(), list);
                }
            });
            go({Collection::Kind::Directory, utf8(path->filename()), *path}, shelf);
        });
        const auto create = [this, shelf, now](bool copies) {
            context_.editor.askText("Name of the new collection", copies ? now.name : "My " + directory_, [this, shelf, now, copies](const std::string& name) {
                if (name.empty())
                    return;
                trying("The collection cannot be made.", [&] {
                    const auto path = collections::freePath(home(), name, "");
                    std::filesystem::create_directories(path);
                    if (copies)
                        writeAll(now, path);
                    go({Collection::Kind::Directory, utf8(path.filename()), path}, shelf);
                });
            });
        };
        add(menu, "New Collection...", [create] { create(false); });
        add(menu, "Save as New Collection...", [create] { create(true); });
        const auto list = collections::readList(listFile());
        const bool listed = now.kind == Collection::Kind::Directory && std::ranges::find(list, now.path) != list.end();
        add(
            menu, "Close Collection",
            [this, shelf, now] {
                trying("The collection cannot be closed.", [&] {
                    auto kept = collections::readList(listFile());
                    std::erase(kept, now.path);
                    collections::writeList(listFile(), kept);
                });
                go({Collection::Kind::InModel, "In Model"}, shelf);
            },
            listed);
        menu.getItems().add(std::make_shared<SeparatorMenuItem>());
        moreDetails(menu);
        menu.getItems().add(std::make_shared<SeparatorMenuItem>());
        static constexpr const char* sizes[] = {"Small Thumbnails", "Medium Thumbnails", "Large Thumbnails", "Extra Large Thumbnails", "List View"};
        for (int i = 0; i < 5; ++i)
        {
            auto entry = std::make_shared<CheckMenuItem>(sizes[i]);
            entry->setSelected(i == 4 ? list_ : !list_ && size_ == i);
            entry->setOnAction([this, i] {
                application::Platform::runLater([this, i] {
                    run([&] {
                        list_ = i == 4;
                        if (i < 4)
                            size_ = i;
                    });
                });
            });
            menu.getItems().add(entry);
        }
        menu.getItems().add(std::make_shared<SeparatorMenuItem>());
        add(menu, "Refresh", [this] { run([&] { ++refreshed_; }); });
    }

    std::shared_ptr<Node> Browser::navigation(std::size_t number)
    {
        const Shelf& shelf = shelves_[number];
        auto back = tool(Icon::Backward, "Back", [this, number] { run([&] { --shelves_[number].at; }); }, shelf.at > 0);
        auto forward = tool(Icon::Forward, "Forward", [this, number] { run([&] { ++shelves_[number].at; }); }, shelf.at + 1 < shelf.visited.size());
        auto home = tool(Icon::Home, "In Model", [this, number] { go({Collection::Kind::InModel, "In Model"}, number); });
        const auto all = collections();
        std::vector<std::string> names;
        int chosen = -1;
        for (const Collection& one : all)
        {
            if (one == shelf.now())
                chosen = static_cast<int>(names.size());
            names.push_back(one.name);
        }
        if (chosen < 0)
        {
            chosen = static_cast<int>(names.size());
            names.push_back(shelf.now().name);
        }
        auto box = choice(names, chosen, [this, number, all](int i) {
            if (i < static_cast<int>(all.size()))
                go(all[static_cast<std::size_t>(i)], number);
        });
        HBox::setHgrow(box, Priority::ALWAYS);
        static_cast<Region&>(*box).setMaxWidth(100000);
        static_cast<Region&>(*box).setMinWidth(60);
        auto details = tool(Icon::Details, "Details", {});
        details->setOnAction([this, number, details = details.get()] {
            menu_ = std::make_shared<ContextMenu>();
            fillDetails(*menu_, number);
            menu_->show(*details, geometry::Side::BOTTOM, 0, 0);
        });
        auto row = line({back, forward, home, box, details});
        row->setSpacing(3);
        return row;
    }

    std::shared_ptr<Node> Browser::tile(const Item& item, std::size_t shelf)
    {
        static constexpr int plain[] = {32, 46, 64, 96}, large[] = {48, 76, 112, 160};
        const int size = list_ ? 28 : (wide_ ? large : plain)[size_];
        auto view = std::make_shared<image::ImageView>(item.picture(size));
        view->setFitWidth(size);
        view->setFitHeight(size);
        auto pane = std::make_shared<Pane>();
        pane->setMinSize(size, size);
        pane->setMaxSize(size, size);
        pane->setPrefSize(size, size);
        pane->getChildren().add(view);
        if (item.marked)
        {
            const double s = size, k = std::min(12.0, size / 3.5);
            auto corner = std::make_shared<shape::Polygon>(s, s - k, s, s, s - k, s);
            corner->setFill(paint::Color::WHITE);
            corner->setStroke(paint::Color::rgb(90, 90, 90));
            corner->setStrokeWidth(0.6);
            corner->setManaged(false);
            pane->getChildren().add(corner);
        }
        std::shared_ptr<Region> whole;
        if (list_ || wide_)
        {
            auto name = std::make_shared<Label>(item.name);
            name->setMnemonicParsing(false);
            if (list_)
            {
                name->setMinWidth(40);
                whole = line({pane, name});
            }
            else
            {
                name->setMaxWidth(size + 8);
                name->setStyle("-fx-font-size: 11px;");
                auto both = std::make_shared<VBox>(1);
                both->setAlignment(Pos::CENTER);
                both->getChildren().addAll(pane, name);
                whole = both;
            }
        }
        else
        {
            auto alone = std::make_shared<StackPane>();
            alone->getChildren().add(pane);
            whole = alone;
        }
        whole->setStyle(item.chosen ? "-fx-border-color: #2f6fd0; -fx-border-width: 2; -fx-background-color: #dce8fa;" : "-fx-border-color: #b8bec4; -fx-border-insets: 0.5; -fx-border-width: 1; -fx-background-color: white; -fx-padding: 0.5;");
        whole->setPickOnBounds(true);
        Tooltip::install(*whole, std::make_shared<Tooltip>(item.description.empty() ? item.name : item.name + "\n" + item.description));
        whole->setOnMouseClicked([this, click = item.click, fill = item.menu, whole = whole.get()](MouseEvent& event) {
            if (event.getButton() == MouseButton::PRIMARY && click)
                application::Platform::runLater(click);
            else if (event.getButton() == MouseButton::SECONDARY && fill)
            {
                menu_ = std::make_shared<ContextMenu>();
                fill(*menu_);
                menu_->show(*whole, event.getScreenX(), event.getScreenY());
            }
            event.consume();
        });
        (void)shelf;
        return whole;
    }

    std::shared_ptr<Node> Browser::shelf(std::size_t number)
    {
        const Collection& now = shelves_[number].now();
        std::vector<Item> items;
        std::string problem;
        try
        {
            items = itemsOf(now);
        }
        catch (const std::exception& error)
        {
            problem = error.what();
        }
        std::shared_ptr<Pane> tiles;
        if (list_)
            tiles = std::make_shared<VBox>(2);
        else
            tiles = std::make_shared<FlowPane>(3, 3);
        tiles->setPadding(Insets(4));
        for (const Item& item : items)
            tiles->getChildren().add(tile(item, number));
        if (items.empty())
            tiles->getChildren().add(note(!problem.empty() ? problem : now.kind == Collection::Kind::InModel ? "There is nothing in the model yet." : "This collection is empty."));
        auto pane = std::make_shared<BorderPane>();
        auto top = navigation(number);
        BorderPane::setMargin(top, Insets(0, 0, 4, 0));
        pane->setTop(top);
        pane->setCenter(scrolled(std::to_string(number) + "/" + now.name + "/" + utf8(now.path), tiles));
        return pane;
    }

    // ---- the panel ---------------------------------------------------------------------------------

    std::shared_ptr<Node> Browser::build()
    {
        auto top = std::make_shared<VBox>(6);
        top->getChildren().add(header());
        auto tabs = std::make_shared<HBox>(2);
        auto group = std::make_shared<ToggleGroup>();
        for (std::size_t i = 0; i < pages_.size(); ++i)
        {
            auto tab = std::make_shared<ToggleButton>(pages_[i]);
            tab->setToggleGroup(group);
            tab->setSelected(static_cast<int>(i) == page_);
            tab->setOnAction([this, i] {
                showPage(static_cast<int>(i));
                rebuildLater(); // the button that is shown cannot be let go
            });
            HBox::setHgrow(tab, Priority::ALWAYS);
            tab->setMaxWidth(100000);
            tabs->getChildren().add(tab);
        }
        auto second = std::make_shared<ToggleButton>();
        second->setGraphic(iconFor(Icon::SecondPane, 18));
        second->setPadding(Insets(3));
        second->setTooltip(std::make_shared<Tooltip>("Show a second selection pane"));
        second->setSelected(second_);
        second->setOnAction([this] { run([&] { second_ = !second_; }); });
        tabs->getChildren().add(second);
        top->getChildren().add(tabs);
        BorderPane::setMargin(top, Insets(0, 0, 6, 0));

        auto whole = std::make_shared<BorderPane>();
        whole->setPadding(Insets(8));
        whole->setTop(top);
        whole->setCenter(page_ == 0 ? shelf(0) : page(page_));
        if (second_)
        {
            auto below = shelf(1);
            static_cast<Region&>(*below).setPrefHeight(190);
            BorderPane::setMargin(below, Insets(6, 0, 0, 0));
            whole->setBottom(below);
        }
        return whole;
    }
}
