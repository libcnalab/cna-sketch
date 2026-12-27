// SPDX-License-Identifier: MIT
#include <algorithm>
#include <sstream>

#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/layout/FlowPane.hpp"
#include "app/Configuration.hpp"
#include "app/MainWindow.hpp"
#include "core/Commands.hpp"

/// The toolbars of the window, each of which can be shown or not.
namespace sketch::app
{
    namespace
    {
        constexpr const char *STARTING = "Getting Started", *LARGE = "Large Tool Set";
        constexpr const char* BAR_STYLE = "-fx-background-color: derive(-fx-base, 20%); -fx-border-color: transparent derive(-fx-base, -15%) derive(-fx-base, -15%) transparent;";
    }

    std::shared_ptr<Node> MainWindow::buildLargeSet()
    {
        auto bar = std::make_shared<VBox>(2);
        const auto tool = [this](ToolKind kind, const char* keys = "") { return toolButton(kind, keys); };
        const std::vector<std::vector<std::shared_ptr<Node>>> groups{
            {tool(ToolKind::Select, "Space"), componentButton(), tool(ToolKind::PaintBucket, "B"), tool(ToolKind::Eraser, "E")},
            {tool(ToolKind::Rectangle, "R"), tool(ToolKind::Line, "L"), tool(ToolKind::Circle, "C"), tool(ToolKind::Arc, "A"), tool(ToolKind::Polygon), tool(ToolKind::Freehand)},
            {tool(ToolKind::Move, "M"), tool(ToolKind::PushPull, "P"), tool(ToolKind::Rotate, "Q"), tool(ToolKind::FollowMe), tool(ToolKind::Scale, "S"), tool(ToolKind::Offset, "F")},
            {tool(ToolKind::TapeMeasure, "T"), tool(ToolKind::Dimension), tool(ToolKind::Protractor), tool(ToolKind::Text), tool(ToolKind::Axes), textButton()},
            {tool(ToolKind::Orbit, "O"), tool(ToolKind::Pan, "H"), tool(ToolKind::Zoom, "Z"), tool(ToolKind::ZoomWindow, "Ctrl+Shift+W"), extentsButton(), button(Icon::Previous, "Previous view", [this] { editor_.previousView(); }, [this] { return editor_.hasPreviousView(); })},
            {tool(ToolKind::PositionCamera), tool(ToolKind::LookAround), tool(ToolKind::Walk), tool(ToolKind::SectionPlane)},
        };
        for (std::size_t g = 0; g < groups.size(); ++g)
        {
            if (g != 0)
                bar->getChildren().add(std::make_shared<Separator>());
            for (std::size_t i = 0; i < groups[g].size(); i += 2)
            {
                auto row = std::make_shared<HBox>(2);
                for (std::size_t k = i; k < std::min(i + 2, groups[g].size()); ++k)
                    row->getChildren().add(groups[g][k]);
                bar->getChildren().add(row);
            }
        }
        return bar;
    }

    std::shared_ptr<Node> MainWindow::componentButton()
    {
        return button(Icon::Component, "Make Component (G)", [this] { application::Platform::runLater([this] { makeComponent(); }); }, [this] { return !editor_.document.selection().empty(); });
    }
    std::shared_ptr<Node> MainWindow::textButton()
    {
        return button(Icon::Text3D, "3D Text", [this] { application::Platform::runLater([this] { placeText(); }); });
    }
    std::shared_ptr<Node> MainWindow::extentsButton()
    {
        return button(Icon::ZoomExtents, "Zoom Extents (Ctrl+Shift+E)", [this] { editor_.zoomExtents(); });
    }

    void MainWindow::buildBars()
    {
        const auto later = [](std::function<void()> action) { return [action = std::move(action)] { application::Platform::runLater(action); }; };
        const auto face = [this](Icon icon, const std::string& name, const std::function<void(Style&)>& change) { return button(icon, name, [this, name, change] { changeStyle(name, change); }); };
        const auto view = [this](Icon icon, const std::string& name, StandardView which) { return button(icon, name, [this, which] { editor_.look(which); }); };
        const auto tool = [this](ToolKind kind, const char* keys = "") { return toolButton(kind, keys); };
        const auto selected = [this] { return !editor_.document.selection().empty(); };
        topDock_ = std::make_shared<FlowPane>();
        leftDock_ = std::make_shared<VBox>();
        rightDock_ = std::make_shared<VBox>();
        for (const auto& dock : {topDock_, leftDock_, rightDock_})
            dock->setStyle("-fx-background-color: derive(-fx-base, 20%);");
        mark_ = std::make_shared<Region>();
        mark_->setStyle("-fx-background-color: -fx-accent;");
        // Between two groups of a bar stands nothing.
        const std::shared_ptr<Node> gap;
        const auto add = [&](const char* name, const std::vector<std::shared_ptr<Node>>& items) {
            bars_.push_back({name, items, nullptr, Dock::Top, static_cast<double>(bars_.size())});
        };

        add(STARTING, {tool(ToolKind::Select, "Space"), gap, tool(ToolKind::Line, "L"), tool(ToolKind::Rectangle, "R"), tool(ToolKind::Circle, "C"), tool(ToolKind::Arc, "A"), gap, componentButton(), tool(ToolKind::Eraser, "E"), tool(ToolKind::TapeMeasure, "T"),
                       tool(ToolKind::PaintBucket, "B"), gap, tool(ToolKind::PushPull, "P"), tool(ToolKind::Move, "M"), tool(ToolKind::Rotate, "Q"), tool(ToolKind::Offset, "F"), gap, tool(ToolKind::Orbit, "O"), tool(ToolKind::Pan, "H"), tool(ToolKind::Zoom, "Z"), extentsButton()});
        bars_.push_back({LARGE, {buildLargeSet()}, nullptr, Dock::Left, static_cast<double>(bars_.size()), true});
        add("Standard", {button(Icon::New, "New (Ctrl+N)", later([this] { newModel(); })), button(Icon::Open, "Open (Ctrl+O)", later([this] { openModel(); })), button(Icon::Save, "Save (Ctrl+S)", later([this] { (void)save(); })), gap,
                         button(Icon::Cut, "Cut (Ctrl+X)", [this] { editor_.cutSelection(); }, selected), button(Icon::Copy, "Copy (Ctrl+C)", [this] { editor_.copySelection(); update(); }, selected),
                         button(Icon::Paste, "Paste (Ctrl+V)", [this] { editor_.paste(); }, [this] { return editor_.canPaste(); }), button(Icon::Delete, "Delete (Del)", [this] { editor_.deleteSelection(); }, selected), gap,
                         button(Icon::Undo, "Undo (Ctrl+Z)", [this] { editor_.undo(); }, [this] { return editor_.document.canUndo() || editor_.tool().isBusy(); }), button(Icon::Redo, "Redo (Ctrl+Y)", [this] { editor_.redo(); }, [this] { return editor_.document.canRedo(); }), gap,
                         button(Icon::Details, "Model Info", [this] { panel(PanelKind::ModelInfo).show(); })});
        add("Principal", {tool(ToolKind::Select, "Space"), componentButton(), tool(ToolKind::PaintBucket, "B"), tool(ToolKind::Eraser, "E")});
        add("Drawing", {tool(ToolKind::Rectangle, "R"), tool(ToolKind::Line, "L"), tool(ToolKind::Circle, "C"), tool(ToolKind::Arc, "A"), tool(ToolKind::Polygon), tool(ToolKind::Freehand)});
        add("Modification", {tool(ToolKind::Move, "M"), tool(ToolKind::PushPull, "P"), tool(ToolKind::Rotate, "Q"), tool(ToolKind::FollowMe), tool(ToolKind::Scale, "S"), tool(ToolKind::Offset, "F")});
        add("Construction", {tool(ToolKind::TapeMeasure, "T"), tool(ToolKind::Dimension), tool(ToolKind::Protractor), tool(ToolKind::Text), tool(ToolKind::Axes), textButton()});
        add("Camera", {tool(ToolKind::Orbit, "O"), tool(ToolKind::Pan, "H"), tool(ToolKind::Zoom, "Z"), tool(ToolKind::ZoomWindow, "Ctrl+Shift+W"), button(Icon::Previous, "Previous view", [this] { editor_.previousView(); }, [this] { return editor_.hasPreviousView(); }),
                       button(Icon::Next, "Next view", [this] { editor_.nextView(); }, [this] { return editor_.hasNextView(); }), extentsButton()});
        add("Walkthrough", {tool(ToolKind::PositionCamera), tool(ToolKind::LookAround), tool(ToolKind::Walk)});
        add("Views", {view(Icon::Iso, "Iso", StandardView::Iso), view(Icon::Top, "Top", StandardView::Top), view(Icon::Front, "Front", StandardView::Front), view(Icon::Right, "Right", StandardView::Right), view(Icon::Back, "Back", StandardView::Back), view(Icon::Left, "Left", StandardView::Left)});
        add("Styles", {face(Icon::XRay, "X-ray", [](Style& s) { s.xray = !s.xray; }), face(Icon::BackEdges, "Back Edges (K)", [](Style& s) { s.backEdges = !s.backEdges; }), gap, face(Icon::Wireframe, "Wireframe", [](Style& s) { s.faces = Style::Faces::Wireframe; }),
                       face(Icon::HiddenLine, "Hidden Line", [](Style& s) { s.faces = Style::Faces::HiddenLine; }), face(Icon::Shaded, "Shaded", [](Style& s) { s.faces = Style::Faces::Shaded; }), face(Icon::Textured, "Shaded With Textures", [](Style& s) { s.faces = Style::Faces::Textured; }),
                       face(Icon::Monochrome, "Monochrome", [](Style& s) { s.faces = Style::Faces::Monochrome; })});
        layerBox_ = std::make_shared<ComboBox<std::string>>();
        layerBox_->setPrefWidth(150);
        layerBox_->setFocusTraversable(false);
        layerBox_->setTooltip(std::make_shared<Tooltip>("The layer on which is drawn"));
        layerBox_->setOnAction([this] {
            const int at = layerBox_->getSelectionModel()->getSelectedIndex();
            if (updating_ || at < 0 || at >= static_cast<int>(layerIds_.size()))
                return;
            commands::activateLayer(editor_.document, layerIds_[static_cast<std::size_t>(at)]);
            viewport_->requestFocus();
        });
        add("Layers", {std::make_shared<Label>("Layer"), layerBox_, button(Icon::Details, "Layers", [this] { panel(PanelKind::Layers).show(); })});
        add("Shadows", {button(Icon::Shadows, "Shadows", [this] { editor_.document.adjust([](Model& m) { m.shadows.shown = !m.shadows.shown; }, true); }), button(Icon::Details, "Shadow Settings", [this] { panel(PanelKind::Shadows).show(); })});
        add("Sections", {tool(ToolKind::SectionPlane), face(Icon::SectionPlanes, "Section Planes", [](Style& s) { s.showSections = !s.showSections; }), face(Icon::SectionCuts, "Section Cuts", [](Style& s) { s.sectionCuts = !s.sectionCuts; })});
        add("Solid Tools", {tool(ToolKind::OuterShell), gap, tool(ToolKind::Intersect), tool(ToolKind::Union), tool(ToolKind::Subtract), tool(ToolKind::Trim), tool(ToolKind::Split)});
        add("Sandbox", {button(Icon::Contours, "From Contours", [this] { groundFromContours(); }, selected), tool(ToolKind::FromScratch), gap, tool(ToolKind::Smoove), tool(ToolKind::Stamp), tool(ToolKind::Drape), tool(ToolKind::AddDetail), tool(ToolKind::FlipEdge)});
        top_->getChildren().add(topDock_);
        root_->setLeft(leftDock_);
        root_->setRight(rightDock_);

        // Which ones the user wants, at first only the one to start with; and where.
        const std::string wanted = settings::get("toolbars", STARTING);
        for (Bar& bar : bars_)
            bar.isShown = ("," + wanted + ",").find("," + bar.name + ",") != std::string::npos;
        std::istringstream places(settings::get("toolbar places", ""));
        double rank = -1000;
        for (std::string one; std::getline(places, one, ',');)
        {
            const auto colon = one.find(':');
            const auto bar = std::ranges::find(bars_, one.substr(0, colon), &Bar::name);
            if (bar == bars_.end() || colon == std::string::npos)
                continue;
            const std::string dock = one.substr(colon + 1);
            bar->dock = dock == "left" ? Dock::Left : dock == "right" ? Dock::Right : bar->isColumn ? Dock::Left : Dock::Top;
            bar->rank = rank++;
        }
        arrangeBars();
    }

    std::shared_ptr<Node> MainWindow::handleOf(std::size_t bar, bool upright)
    {
        auto handle = std::make_shared<Region>();
        const auto fix = [&](double width, double height) {
            handle->setMinSize(width, height);
            handle->setPrefSize(width, height);
            handle->setMaxSize(width, height);
        };
        if (upright)
            fix(24, 7);
        else
            fix(7, 24);
        // Two lines, as wide as the space between them.
        handle->setStyle(upright ? "-fx-background-color: derive(-fx-base, -20%), derive(-fx-base, 20%), derive(-fx-base, -20%); -fx-background-insets: 1 0 5 0, 2 0 2 0, 5 0 1 0;"
                                 : "-fx-background-color: derive(-fx-base, -20%), derive(-fx-base, 20%), derive(-fx-base, -20%); -fx-background-insets: 0 5 0 1, 0 2 0 2, 0 1 0 5;");
        handle->setCursor(scene::Cursor::MOVE);
        handle->addEventHandler(MouseEvent::MOUSE_DRAGGED, [this, bar](MouseEvent& event) {
            event.consume();
            dragBar(bar, event.getSceneX(), event.getSceneY());
        });
        handle->addEventHandler(MouseEvent::MOUSE_RELEASED, [this, bar](MouseEvent& event) {
            event.consume();
            application::Platform::runLater([this, bar] { dropBar(bar); });
        });
        return handle;
    }

    void MainWindow::arrangeBars()
    {
        for (const auto& dock : {topDock_, leftDock_, rightDock_})
            dock->getChildren().clear();
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < bars_.size(); ++i)
            order.push_back(i);
        std::ranges::stable_sort(order, {}, [this](std::size_t i) { return bars_[i].rank; });
        for (const std::size_t i : order)
        {
            Bar& bar = bars_[i];
            const bool upright = bar.dock != Dock::Top;
            if (bar.box)
                bar.box->getChildren().clear();
            if (upright)
            {
                auto box = std::make_shared<VBox>(2);
                box->setAlignment(Pos::TOP_CENTER);
                bar.box = box;
            }
            else
            {
                auto box = std::make_shared<HBox>(2);
                box->setAlignment(Pos::CENTER_LEFT);
                bar.box = box;
            }
            bar.box->setPadding(upright ? Insets(3, 4, 4, 4) : Insets(2, 5, 2, 3));
            bar.box->setStyle(BAR_STYLE);
            bar.box->getChildren().add(handleOf(i, upright));
            for (const auto& one : bar.items)
                bar.box->getChildren().add(one ? one : std::make_shared<Separator>(upright ? Orientation::HORIZONTAL : Orientation::VERTICAL));
            bar.box->setVisible(bar.isShown);
            bar.box->setManaged(bar.isShown);
            dockOf(bar.dock)->getChildren().add(bar.box);
        }
    }

    void MainWindow::dragBar(std::size_t which, double x, double y)
    {
        const auto boundsOf = [](const Node& node) { return node.localToScene(node.getLayoutBounds()); };
        for (const auto& dock : {topDock_, leftDock_, rightDock_})
            if (dock->getChildren().contains(mark_))
                dock->getChildren().remove(mark_);
        target_.reset();
        const double border = boundsOf(*topDock_).getMaxY(), left = leftDock_->getWidth() + 40, right = root_->getWidth() - rightDock_->getWidth() - 40;
        const Bar& moved = bars_[which];
        const bool mayStand = moved.name != "Layers"; // its field is wide
        std::optional<Dock> dock;
        if (y <= border + 20 && !moved.isColumn)
            dock = Dock::Top;
        else if (x <= left && mayStand)
            dock = Dock::Left;
        else if (x >= right && mayStand)
            dock = Dock::Right;
        if (!dock)
        {
            showStatus("Let the bar go at the top, at the left or at the right of the window.");
            return;
        }
        // Before the first one that is farther than the mouse.
        std::vector<const Bar*> others;
        for (const Bar& bar : bars_)
            if (&bar != &moved && bar.dock == *dock && bar.isShown)
                others.push_back(&bar);
        std::ranges::sort(others, {}, [](const Bar* bar) { return bar->rank; });
        std::size_t at = 0;
        for (; at < others.size(); ++at)
        {
            const Bounds box = boundsOf(*others[at]->box);
            const bool isBefore = *dock == Dock::Top ? y < box.getMinY() || (y <= box.getMaxY() && x < (box.getMinX() + box.getMaxX()) / 2) : y < (box.getMinY() + box.getMaxY()) / 2;
            if (isBefore)
                break;
        }
        const double rank = others.empty() ? 0 : at == 0 ? others.front()->rank - 1 : at == others.size() ? others.back()->rank + 1 : (others[at - 1]->rank + others[at]->rank) / 2;
        target_ = {*dock, rank};
        const bool upright = *dock != Dock::Top;
        mark_->setMinSize(upright ? 30 : 3, upright ? 3 : 30);
        const auto pane = dockOf(*dock);
        int child = pane->getChildren().size();
        if (at < others.size())
            child = pane->getChildren().indexOf(others[at]->box);
        pane->getChildren().add(child, mark_);
    }

    void MainWindow::dropBar(std::size_t which)
    {
        for (const auto& dock : {topDock_, leftDock_, rightDock_})
            if (dock->getChildren().contains(mark_))
                dock->getChildren().remove(mark_);
        message_.clear(); // where it may go
        update();
        const auto target = std::exchange(target_, {});
        if (!target)
            return;
        std::tie(bars_[which].dock, bars_[which].rank) = *target;
        arrangeBars();
        keepBars();
    }

    void MainWindow::keepBars() const
    {
        std::string shown, places;
        for (const Bar& bar : bars_)
            if (bar.isShown)
                shown += (shown.empty() ? "" : ",") + bar.name;
        std::vector<const Bar*> order;
        for (const Bar& bar : bars_)
            order.push_back(&bar);
        std::ranges::stable_sort(order, {}, [](const Bar* bar) { return bar->rank; });
        for (const Bar* bar : order)
            places += (places.empty() ? "" : ",") + bar->name + (bar->dock == Dock::Top ? ":top" : bar->dock == Dock::Left ? ":left" : ":right");
        settings::set("toolbars", shown);
        settings::set("toolbar places", places);
    }

    void MainWindow::resetBars()
    {
        for (std::size_t i = 0; i < bars_.size(); ++i)
        {
            bars_[i].isShown = bars_[i].name == STARTING;
            bars_[i].dock = bars_[i].isColumn ? Dock::Left : Dock::Top;
            bars_[i].rank = static_cast<double>(i);
        }
        arrangeBars();
        keepBars();
    }

    std::shared_ptr<Menu> MainWindow::barsMenu()
    {
        auto menu = std::make_shared<Menu>("Toolbars");
        for (std::size_t i = 0; i < bars_.size(); ++i)
        {
            if (i == 2)
                menu->getItems().add(std::make_shared<SeparatorMenuItem>());
            menu->getItems().add(check(bars_[i].name, "", [this, i] {
                bars_[i].isShown = !bars_[i].isShown;
                bars_[i].box->setVisible(bars_[i].isShown);
                bars_[i].box->setManaged(bars_[i].isShown);
                keepBars();
            }, [this, i] { return bars_[i].isShown; }));
        }
        return menu;
    }

    void MainWindow::showLayers()
    {
        const Model& model = editor_.document.model();
        std::vector<std::string> names;
        std::vector<Id> ids;
        for (const Id l : model.layers.ids())
        {
            ids.push_back(l);
            names.push_back(model.layers[l].name);
        }
        if (names != layerNames_ || ids != layerIds_)
        {
            layerNames_ = names;
            layerIds_ = ids;
            layerBox_->getItems().clear();
            for (const auto& name : names)
                layerBox_->getItems().add(name);
        }
        const int at = static_cast<int>(std::ranges::find(layerIds_, model.activeLayer) - layerIds_.begin());
        if (layerBox_->getSelectionModel()->getSelectedIndex() != at)
            layerBox_->getSelectionModel()->select(at);
    }
}
