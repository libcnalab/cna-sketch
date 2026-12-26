// SPDX-License-Identifier: MIT
#include <algorithm>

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
        bar->setPadding(Insets(4));
        bar->setStyle("-fx-background-color: derive(-fx-base, 20%); -fx-border-color: transparent derive(-fx-base, -15%) transparent transparent;");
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
        auto flow = std::make_shared<FlowPane>();
        flow->setStyle("-fx-background-color: derive(-fx-base, 20%);");
        // Between two groups of a bar stands nothing.
        const std::shared_ptr<Node> gap;
        const auto add = [&](const char* name, const std::vector<std::shared_ptr<Node>>& items) {
            auto bar = std::make_shared<HBox>(2);
            bar->setAlignment(Pos::CENTER_LEFT);
            bar->setPadding(Insets(2, 6, 2, 6));
            bar->setStyle(BAR_STYLE);
            for (const auto& one : items)
                bar->getChildren().add(one ? one : std::make_shared<Separator>(Orientation::VERTICAL));
            flow->getChildren().add(bar);
            bars_.emplace_back(name, bar);
        };

        add(STARTING, {tool(ToolKind::Select, "Space"), gap, tool(ToolKind::Line, "L"), tool(ToolKind::Rectangle, "R"), tool(ToolKind::Circle, "C"), tool(ToolKind::Arc, "A"), gap, componentButton(), tool(ToolKind::Eraser, "E"), tool(ToolKind::TapeMeasure, "T"),
                       tool(ToolKind::PaintBucket, "B"), gap, tool(ToolKind::PushPull, "P"), tool(ToolKind::Move, "M"), tool(ToolKind::Rotate, "Q"), tool(ToolKind::Offset, "F"), gap, tool(ToolKind::Orbit, "O"), tool(ToolKind::Pan, "H"), tool(ToolKind::Zoom, "Z"), extentsButton()});
        auto large = buildLargeSet();
        bars_.emplace_back(LARGE, large);
        root_->setLeft(large);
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
        top_->getChildren().add(flow);

        // Which ones the user wants; at first only the one to start with.
        const std::string wanted = settings::get("toolbars", STARTING);
        for (const auto& [name, bar] : bars_)
            showBar(bar, ("," + wanted + ",").find("," + name + ",") != std::string::npos);
    }

    void MainWindow::showBar(const std::shared_ptr<Node>& bar, bool shown)
    {
        bar->setVisible(shown);
        bar->setManaged(shown);
    }

    std::shared_ptr<Menu> MainWindow::barsMenu()
    {
        auto menu = std::make_shared<Menu>("Toolbars");
        for (std::size_t i = 0; i < bars_.size(); ++i)
        {
            if (i == 2)
                menu->getItems().add(std::make_shared<SeparatorMenuItem>());
            const auto& [name, bar] = bars_[i];
            menu->getItems().add(check(name, "", [this, bar] {
                showBar(bar, !bar->isVisible());
                std::string shown;
                for (const auto& [one, node] : bars_)
                    if (node->isVisible())
                        shown += (shown.empty() ? "" : ",") + one;
                settings::set("toolbars", shown);
            }, [bar] { return bar->isVisible(); }));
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
