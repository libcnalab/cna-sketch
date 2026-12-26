// SPDX-License-Identifier: MIT
#include "app/Configuration.hpp"
#include "app/Files.hpp"
#include "app/MainWindow.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>

#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/control/DialogPane.hpp"
#include "CNAUI/scene/control/TextInputControl.hpp"
#include "CNAUI/scene/control/TextInputDialog.hpp"
#include "core/Commands.hpp"
#include "core/Edit.hpp"
#include "core/File.hpp"
#include "core/Units.hpp"
#include "tools/SolidTools.hpp"
#include "tools/TextureTool.hpp"

namespace sketch::app
{
    namespace
    {
        std::shared_ptr<SeparatorMenuItem> line() { return std::make_shared<SeparatorMenuItem>(); }

        std::shared_ptr<Menu> menuOf(const std::string& name, std::vector<std::shared_ptr<MenuItem>> items)
        {
            auto menu = std::make_shared<Menu>(name);
            menu->getItems().addAll(std::move(items));
            return menu;
        }
    }

    /// Asks for a frame as long as something moves by itself.
    class MainWindow::Clock final : public animation::AnimationTimer
    {
    public:
        explicit Clock(std::function<bool(double seconds)> step) : step_(std::move(step)) {}
        void handle(long long now) override
        {
            const double seconds = last_ == 0 ? 0 : std::min(0.1, static_cast<double>(now - last_) / 1e9);
            last_ = now;
            if (!step_(seconds))
                stop();
        }
        void begin()
        {
            if (running_)
                return;
            running_ = true;
            last_ = 0;
            start();
        }
        void stop() override
        {
            running_ = false;
            AnimationTimer::stop();
        }

    private:
        std::function<bool(double)> step_;
        long long last_ = 0;
        bool running_ = false;
    };

    MainWindow::MainWindow(stage::Stage& stage)
        : stage_(stage), root_(std::make_shared<BorderPane>()),
          panelContext_{stage_, editor_, [this](const std::string& header, const std::string& text) { showError(header, text); }, [this](std::size_t scene) { goToScene(scene); }, [this] { addScene(); },
                        [this](std::size_t scene) { updateScene(scene); }, [this](Vec2 pixel, std::function<void(sketch::Color)> done) { viewport_->askColor(pixel, std::move(done)); }, [this] { return viewport_->thumbnail(); }}
    {
        std::ifstream recent(configurationFile("recent"));
        for (std::string name; std::getline(recent, name);)
            if (!name.empty())
                recentPaths_.emplace_back(std::u8string(name.begin(), name.end()));

        viewport_ = std::make_shared<Viewport>(editor_);
        viewport_->onFailure = [this](const std::string& text) { showError("The 3D view cannot be shown.", text); };
        viewport_->onContextMenu = [this](double x, double y) {
            context_ = buildContextMenu();
            if (!context_->getItems().isEmpty())
                context_->show(*viewport_, x, y);
        };
        auto top = std::make_shared<VBox>();
        top->getChildren().addAll(buildMenu(), buildTopBar());
        root_->setTop(top);
        root_->setLeft(buildTools());
        tabs_ = std::make_shared<ToolBar>();
        tabs_->setVisible(false);
        tabs_->setManaged(false);
        auto middle = std::make_shared<BorderPane>();
        middle->setTop(tabs_);
        middle->setCenter(viewport_);
        root_->setCenter(middle);
        root_->setBottom(buildStatus());

        // A key that is let go in a dialog is never reported here.
        stage_.focusedProperty().addListener([this](const auto&, const bool&, const bool& focused) {
            if (!focused)
                releaseKeys();
        });

        editor_.document.onChange = [this] { update(); };
        editor_.onToolChange = [this] {
            typed_.clear();
            message_.clear();
            // The bucket is of no use without a material. The window comes with it once, so that it can be closed.
            if (const ToolKind now = editor_.baseToolKind(); std::exchange(lastTool_, now) != now && now == ToolKind::PaintBucket)
                panel(PanelKind::Materials).show();
            update();
        };
        editor_.onViewChange = [this] {
            viewport_->refresh();
            updateMeasure();
            for (const auto& [button, enabled] : buttons_)
                button->setDisable(!enabled());
        };
        editor_.onMessage = [this](const std::string& message) { showStatus(message); };
        editor_.askText = [this](const std::string& title, const std::string& present, std::function<void(std::string)> done) {
            application::Platform::runLater([this, title, present, done = std::move(done)] {
                TextInputDialog dialog(present);
                dialog.initOwner(&stage_);
                dialog.setTitle(APP_NAME);
                dialog.setHeaderText(title);
                if (const auto answer = dialog.showAndWait())
                    done(*answer);
                viewport_->requestFocus();
            });
        };
        editor_.confirm = [this](const std::string& question, std::function<void()> yes) {
            application::Platform::runLater([this, question, yes = std::move(yes)] {
                Alert alert(Alert::AlertType::CONFIRMATION, question, ButtonType::YES, ButtonType::NO);
                alert.initOwner(&stage_);
                alert.setTitle(APP_NAME);
                alert.setHeaderText("");
                if (alert.showAndWait() == ButtonType::YES)
                    yes();
                viewport_->requestFocus();
            });
        };
        exports_ = std::make_unique<Exports>(stage_, *viewport_, editor_);
        exports_->tell = [this](const std::string& message) { showStatus(message); };
        exports_->fail = [this](const std::string& header, const std::string& text) { showError(header, text); };
        clock_ = std::make_shared<Clock>([this](double seconds) {
            const bool moving = editor_.advance(seconds);
            return animate(seconds) || moving;
        });
        editor_.onMotion = [this] { clock_->begin(); };
        update();
    }

    MainWindow::~MainWindow() { clock_->stop(); }

    // ---- building ----------------------------------------------------------------------------------

    std::shared_ptr<MenuItem> MainWindow::item(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> enabled)
    {
        auto result = std::make_shared<MenuItem>(text);
        if (*keys != 0)
            result->setAccelerator(KeyCombination::valueOf(keys));
        result->setOnAction([action = std::move(action)] { action(); });
        if (enabled)
            entries_.push_back({result, std::move(enabled), {}});
        return result;
    }

    std::shared_ptr<MenuItem> MainWindow::check(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> checked, std::function<bool()> enabled)
    {
        auto result = std::make_shared<CheckMenuItem>(text);
        if (*keys != 0)
            result->setAccelerator(KeyCombination::valueOf(keys));
        result->setOnAction([this, action = std::move(action)] {
            action();
            update(); // the mark shows what is, even if the action did nothing
        });
        entries_.push_back({result, std::move(enabled), std::move(checked)});
        return result;
    }

    std::shared_ptr<MenuItem> MainWindow::toolItem(ToolKind kind, const char* keys)
    {
        return check(nameOf(kind), keys, [this, kind] { editor_.use(kind); }, [this, kind] { return editor_.toolKind() == kind; });
    }

    std::shared_ptr<ToggleButton> MainWindow::toolButton(ToolKind kind, const char* keys)
    {
        auto result = std::make_shared<ToggleButton>();
        result->setGraphic(iconFor(kind));
        result->setFocusTraversable(false);
        result->setPadding(Insets(3));
        result->setTooltip(std::make_shared<Tooltip>(std::string(nameOf(kind)) + (*keys != 0 ? std::string(" (") + keys + ")" : "")));
        result->setOnAction([this, kind] {
            editor_.use(kind);
            viewport_->requestFocus();
            update(); // a second click on the tool in hand must not let its button up
        });
        toolButtons_[kind].push_back(result);
        return result;
    }

    std::shared_ptr<Button> MainWindow::button(Icon icon, const std::string& tip, std::function<void()> action, std::function<bool()> enabled)
    {
        auto result = std::make_shared<Button>();
        result->setGraphic(iconFor(icon, 20));
        result->setFocusTraversable(false);
        result->setPadding(Insets(3));
        result->setTooltip(std::make_shared<Tooltip>(tip));
        result->setOnAction([this, action = std::move(action)] {
            action();
            viewport_->requestFocus();
        });
        if (enabled)
            buttons_.emplace_back(result, std::move(enabled));
        return result;
    }

    std::shared_ptr<MenuBar> MainWindow::buildMenu()
    {
        const auto later = [](std::function<void()> action) { return [action = std::move(action)] { application::Platform::runLater(action); }; };
        const auto selected = [this] { return !editor_.document.selection().empty(); };
        const auto instances = [this] { return !editor_.document.selected(Entity::Kind::Instance).empty(); };
        const auto touching = [this] { return canIntersect(); };
        // A command comes instead of what the tool is in the middle of.
        const auto command = [this](std::function<void(Document&)> what) {
            return [this, what = std::move(what)] {
                editor_.tool().cancel();
                what(editor_.document);
            };
        };
        const auto surroundings = [this](const std::string& text, bool Surroundings::*member) {
            return check(text, "", [this, member] { editor_.surroundings.*member = !(editor_.surroundings.*member); }, [this, member] { return editor_.surroundings.*member; });
        };
        const auto styleItem = [this](const std::string& text, const char* keys, bool Style::*member) {
            return check(text, keys, [this, text, member] { changeStyle(text, [member](Style& style) { style.*member = !(style.*member); }); }, [this, member] { return editor_.document.model().style.*member; });
        };
        const auto faces = [this](const std::string& text, Style::Faces how) {
            return check(text, "", [this, text, how] { changeStyle(text, [how](Style& style) { style.faces = how; }); }, [this, how] { return editor_.document.model().style.faces == how; });
        };
        const auto viewItem = [this](const std::string& text, StandardView view, const char* keys = "") { return item(text, keys, [this, view] { editor_.look(view); }); };

        recent_ = std::make_shared<Menu>("Open Recent");
        fillRecent();
        auto file = menuOf("_File", {item("New", "Shortcut+N", later([this] { newModel(); })), item("Open...", "Shortcut+O", later([this] { openModel(); })), recent_, line(),
                                     item("Save", "Shortcut+S", later([this] { (void)save(); })), item("Save As...", "Shortcut+Shift+S", later([this] { (void)saveAs(); })), line(),
                                     menuOf("Export", {item("Picture (PNG)...", "", later([this] { exports_->picture(path_); })), line(), item("Wavefront OBJ...", "", later([this] { exports_->obj(path_); })), item("glTF...", "", later([this] { exports_->gltf(path_); }))}), line(),
                                     item("Exit", "Shortcut+Q", later([this] {
                                              if (mayClose())
                                                  application::Platform::exit();
                                          }))});

        undoItem_ = item("Undo", "Shortcut+Z", [this] { editor_.undo(); }, [this] { return editor_.document.canUndo() || editor_.tool().isBusy(); });
        redoItem_ = item("Redo", "Shortcut+Y", [this] { editor_.redo(); }, [this] { return editor_.document.canRedo(); });
        auto edit = menuOf("_Edit", {undoItem_, redoItem_, line(), item("Cut", "Shortcut+X", [this] { editor_.cutSelection(); }, selected), item("Copy", "Shortcut+C", [this] { editor_.copySelection(); update(); }, selected),
                                     item("Paste", "Shortcut+V", [this] { editor_.paste(); }, [this] { return editor_.canPaste(); }), item("Paste In Place", "", [this] { editor_.pasteInPlace(); }, [this] { return editor_.canPaste(); }),
                                     item("Delete", "", [this] { editor_.deleteSelection(); }, selected), item("Delete Guides", "", command(commands::deleteGuides), [this] { return !editor_.document.activeContent().guides.empty(); }), line(),
                                     item("Select All", "Shortcut+A", [this] { editor_.selectAll(); }), item("Select None", "Shortcut+T", [this] { editor_.selectNone(); }, selected), line(),
                                     item("Hide", "", command([](Document& d) { commands::setHidden(d, true); }), selected), item("Unhide Selected", "", command([](Document& d) { commands::setHidden(d, false); }), selected),
                                     item("Unhide All", "", command(commands::showAll)), item("Lock", "", command([](Document& d) { commands::setLocked(d, true); }), instances),
                                     item("Unlock", "", command([](Document& d) { commands::setLocked(d, false); }), instances), line(), item("Make Component...", "G", later([this] { makeComponent(); }), selected),
                                     item("Make Group", "", command([](Document& d) { (void)commands::makeInstance(d, Definition::Kind::Group); }), selected), item("Explode", "", command(commands::explode), [this] { return commands::canExplode(editor_.document); }),
                                     menuOf("Intersect Faces", {item("With Model", "", [this] { intersectFaces(commands::With::Model); }, touching), item("With Selection", "", [this] { intersectFaces(commands::With::Selection); }, touching),
                                                                item("With Context", "", [this] { intersectFaces(commands::With::Context); }, touching)}),
                                     item("Close Group/Component", "", command([](Document& d) { d.close(); }), [this] { return !editor_.document.path().empty(); })});

        auto view = menuOf("_View", {menuOf("Edge Style", {styleItem("Edges", "", &Style::edges), styleItem("Back Edges", "K", &Style::backEdges), styleItem("Profiles", "", &Style::profiles), styleItem("Depth Cue", "", &Style::depthCue), styleItem("Extension", "", &Style::extension)}),
                                     menuOf("Face Style", {styleItem("X-ray", "", &Style::xray), line(), faces("Wireframe", Style::Faces::Wireframe), faces("Hidden Line", Style::Faces::HiddenLine), faces("Shaded", Style::Faces::Shaded),
                                                           faces("Shaded With Textures", Style::Faces::Textured), faces("Monochrome", Style::Faces::Monochrome)}),
                                     line(), styleItem("Axes", "", &Style::showAxes), styleItem("Guides", "", &Style::showGuides), styleItem("Hidden Geometry", "", &Style::showHidden), styleItem("Section Planes", "", &Style::showSections),
                                     styleItem("Section Cuts", "", &Style::sectionCuts), line(),
                                     check("Shadows", "", [this] { editor_.document.adjust([](Model& m) { m.shadows.shown = !m.shadows.shown; }, true); }, [this] { return editor_.document.model().shadows.shown; }),
                                     check("Fog", "", [this] { editor_.document.adjust([](Model& m) { m.fog.shown = !m.fog.shown; }, true); }, [this] { return editor_.document.model().fog.shown; }), line(),
                                     menuOf("Component Edit", {surroundings("Hide Rest Of Model", &Surroundings::hideRest), surroundings("Hide Similar Components", &Surroundings::hideSimilar)}),
                                     menuOf("Animation", {item("Add Scene", "", [this] { addScene(); }), item("Update Scene", "", [this] { updateScene(scene_); }, [this] { return scene_ < editor_.document.model().scenes.size(); }),
                                                          item("Previous Scene", "Page_Up", [this] { goToScene((scene_ == NO_SCENE || scene_ == 0 ? editor_.document.model().scenes.size() : scene_) - 1); }, [this] { return !editor_.document.model().scenes.empty(); }),
                                                          item("Next Scene", "Page_Down", [this] { goToScene(scene_ == NO_SCENE || scene_ + 1 >= editor_.document.model().scenes.size() ? 0 : scene_ + 1); }, [this] { return !editor_.document.model().scenes.empty(); }), line(),
                                                          check("Play", "", [this] { play(!playing_); }, [this] { return playing_; }, [this] { return playing_ || editor_.document.model().scenes.size() > 1; })})});

        auto camera = menuOf("_Camera", {item("Previous", "", [this] { editor_.previousView(); }, [this] { return editor_.hasPreviousView(); }), item("Next", "", [this] { editor_.nextView(); }, [this] { return editor_.hasNextView(); }), line(),
                                         menuOf("Standard Views", {viewItem("Top", StandardView::Top, "F2"), viewItem("Bottom", StandardView::Bottom), viewItem("Front", StandardView::Front, "F3"), viewItem("Back", StandardView::Back), viewItem("Left", StandardView::Left),
                                                                   viewItem("Right", StandardView::Right, "F4"), viewItem("Iso", StandardView::Iso, "F5")}),
                                         check("Parallel Projection", "", [this] { editor_.setPerspective(false); }, [this] { return !editor_.camera().perspective; }), check("Perspective", "", [this] { editor_.setPerspective(true); }, [this] { return editor_.camera().perspective; }),
                                         item("Field of View...", "", [this] { askFieldOfView(); }, [this] { return editor_.camera().perspective; }), line(),
                                         toolItem(ToolKind::Orbit, "O"), toolItem(ToolKind::Pan, "H"), toolItem(ToolKind::Zoom, "Z"), toolItem(ToolKind::ZoomWindow, "Shortcut+Shift+W"), item("Zoom Extents", "Shift+Z", [this] { editor_.zoomExtents(); }), line(),
                                         toolItem(ToolKind::PositionCamera, ""), toolItem(ToolKind::Walk, ""), toolItem(ToolKind::LookAround, "")});

        auto draw = menuOf("_Draw", {toolItem(ToolKind::Line, "L"), toolItem(ToolKind::Arc, "A"), toolItem(ToolKind::Freehand, ""), line(), toolItem(ToolKind::Rectangle, "R"), toolItem(ToolKind::Circle, "C"), toolItem(ToolKind::Polygon, "")});
        auto tools = menuOf("_Tools", {toolItem(ToolKind::Select, "Space"), toolItem(ToolKind::Eraser, "E"), toolItem(ToolKind::PaintBucket, "B"), line(), toolItem(ToolKind::Move, "M"), toolItem(ToolKind::Rotate, "Q"), toolItem(ToolKind::Scale, "S"), line(), toolItem(ToolKind::PushPull, "P"), toolItem(ToolKind::FollowMe, ""), toolItem(ToolKind::Offset, "F"), line(),
                                       toolItem(ToolKind::TapeMeasure, "T"), toolItem(ToolKind::Protractor, ""), toolItem(ToolKind::Axes, ""), line(), toolItem(ToolKind::Dimension, ""), toolItem(ToolKind::Text, ""), line(), toolItem(ToolKind::SectionPlane, ""), line(), toolItem(ToolKind::OuterShell, ""),
                                       menuOf("Solid Tools", {toolItem(ToolKind::Intersect, ""), toolItem(ToolKind::Union, ""), toolItem(ToolKind::Subtract, ""), toolItem(ToolKind::Trim, ""), toolItem(ToolKind::Split, "")})});
        auto window = menuOf("_Window", {panelItem(PanelKind::ModelInfo, "Model Info"), panelItem(PanelKind::EntityInfo, "Entity Info", "Shortcut+I"), line(), panelItem(PanelKind::Materials, "Materials"), panelItem(PanelKind::Components, "Components"),
                                         panelItem(PanelKind::Styles, "Styles"), panelItem(PanelKind::Layers, "Layers"), panelItem(PanelKind::Outliner, "Outliner"), panelItem(PanelKind::Scenes, "Scenes"), panelItem(PanelKind::Shadows, "Shadows"), panelItem(PanelKind::Fog, "Fog"),
                                         panelItem(PanelKind::SoftenEdges, "Soften Edges"), line(), item("Hide Dialogs", "", [this] {
                                             for (const auto& [kind, one] : panels_)
                                                 one->hide();
                                             update();
                                         })});
        auto help = menuOf("_Help", {item("About CNA Sketch", "", later([this] { showAbout(); }))});
        auto bar = std::make_shared<MenuBar>();
        bar->getMenus().addAll(std::vector<std::shared_ptr<Menu>>{file, edit, view, camera, draw, tools, window, help});
        return bar;
    }

    std::shared_ptr<Node> MainWindow::buildTools()
    {
        auto bar = std::make_shared<VBox>(2);
        bar->setPadding(Insets(4));
        bar->setStyle("-fx-background-color: derive(-fx-base, 20%); -fx-border-color: transparent derive(-fx-base, -15%) transparent transparent;");
        const std::vector<std::vector<std::pair<ToolKind, const char*>>> groups{
            {{ToolKind::Select, "Space"}, {ToolKind::Eraser, "E"}, {ToolKind::PaintBucket, "B"}},
            {{ToolKind::Line, "L"}, {ToolKind::Freehand, ""}, {ToolKind::Rectangle, "R"}, {ToolKind::Polygon, ""}, {ToolKind::Circle, "C"}, {ToolKind::Arc, "A"}},
            {{ToolKind::Move, "M"}, {ToolKind::PushPull, "P"}, {ToolKind::Rotate, "Q"}, {ToolKind::FollowMe, ""}, {ToolKind::Scale, "S"}, {ToolKind::Offset, "F"}},
            {{ToolKind::TapeMeasure, "T"}, {ToolKind::Dimension, ""}, {ToolKind::Protractor, ""}, {ToolKind::Text, ""}, {ToolKind::Axes, ""}, {ToolKind::SectionPlane, ""}},
            {{ToolKind::Orbit, "O"}, {ToolKind::Pan, "H"}, {ToolKind::Zoom, "Z"}, {ToolKind::ZoomWindow, "Ctrl+Shift+W"}, {ToolKind::PositionCamera, ""}, {ToolKind::LookAround, ""}, {ToolKind::Walk, ""}},
        };
        for (std::size_t g = 0; g < groups.size(); ++g)
        {
            if (g != 0)
                bar->getChildren().add(std::make_shared<Separator>());
            for (std::size_t i = 0; i < groups[g].size(); i += 2)
            {
                auto row = std::make_shared<HBox>(2);
                for (std::size_t k = i; k < std::min(i + 2, groups[g].size()); ++k)
                    row->getChildren().add(toolButton(groups[g][k].first, groups[g][k].second));
                bar->getChildren().add(row);
            }
        }
        return bar;
    }

    std::shared_ptr<Node> MainWindow::buildTopBar()
    {
        const auto later = [](std::function<void()> action) { return [action = std::move(action)] { application::Platform::runLater(action); }; };
        auto bar = std::make_shared<ToolBar>();
        const auto separator = [] { return std::make_shared<Separator>(Orientation::VERTICAL); };
        const auto face = [this](Icon icon, const std::string& name, const std::function<void(Style&)>& change) { return button(icon, name, [this, name, change] { changeStyle(name, change); }); };
        bar->getItems().addAll(std::vector<std::shared_ptr<Node>>{
            button(Icon::New, "New (Ctrl+N)", later([this] { newModel(); })), button(Icon::Open, "Open (Ctrl+O)", later([this] { openModel(); })), button(Icon::Save, "Save (Ctrl+S)", later([this] { (void)save(); })), separator(),
            button(Icon::Undo, "Undo (Ctrl+Z)", [this] { editor_.undo(); }, [this] { return editor_.document.canUndo() || editor_.tool().isBusy(); }), button(Icon::Redo, "Redo (Ctrl+Y)", [this] { editor_.redo(); }, [this] { return editor_.document.canRedo(); }),
            button(Icon::Cut, "Cut (Ctrl+X)", [this] { editor_.cutSelection(); }, [this] { return !editor_.document.selection().empty(); }), button(Icon::Copy, "Copy (Ctrl+C)", [this] { editor_.copySelection(); update(); }, [this] { return !editor_.document.selection().empty(); }),
            button(Icon::Paste, "Paste (Ctrl+V)", [this] { editor_.paste(); }, [this] { return editor_.canPaste(); }), button(Icon::Delete, "Delete (Del)", [this] { editor_.deleteSelection(); }, [this] { return !editor_.document.selection().empty(); }), separator(),
            button(Icon::Previous, "Previous view", [this] { editor_.previousView(); }, [this] { return editor_.hasPreviousView(); }), button(Icon::Next, "Next view", [this] { editor_.nextView(); }, [this] { return editor_.hasNextView(); }),
            button(Icon::ZoomExtents, "Zoom Extents (Shift+Z)", [this] { editor_.zoomExtents(); }), separator(), button(Icon::Iso, "Iso", [this] { editor_.look(StandardView::Iso); }), button(Icon::Top, "Top", [this] { editor_.look(StandardView::Top); }),
            button(Icon::Front, "Front", [this] { editor_.look(StandardView::Front); }), button(Icon::Right, "Right", [this] { editor_.look(StandardView::Right); }), button(Icon::Back, "Back", [this] { editor_.look(StandardView::Back); }),
            button(Icon::Left, "Left", [this] { editor_.look(StandardView::Left); }), separator(),
            button(Icon::Component, "Make Component (G)", later([this] { makeComponent(); }), [this] { return !editor_.document.selection().empty(); }), separator(), face(Icon::XRay, "X-ray", [](Style& s) { s.xray = !s.xray; }),
            face(Icon::Wireframe, "Wireframe", [](Style& s) { s.faces = Style::Faces::Wireframe; }), face(Icon::HiddenLine, "Hidden Line", [](Style& s) { s.faces = Style::Faces::HiddenLine; }), face(Icon::Shaded, "Shaded", [](Style& s) { s.faces = Style::Faces::Shaded; }),
            face(Icon::Textured, "Shaded With Textures", [](Style& s) { s.faces = Style::Faces::Textured; }), face(Icon::Monochrome, "Monochrome", [](Style& s) { s.faces = Style::Faces::Monochrome; }), separator(),
            button(Icon::Shadows, "Shadows", [this] { editor_.document.adjust([](Model& m) { m.shadows.shown = !m.shadows.shown; }, true); }), separator(),
            toolButton(ToolKind::OuterShell, ""), toolButton(ToolKind::Intersect, ""), toolButton(ToolKind::Union, ""), toolButton(ToolKind::Subtract, ""), toolButton(ToolKind::Trim, ""), toolButton(ToolKind::Split, "")});
        return bar;
    }

    std::shared_ptr<Node> MainWindow::buildStatus()
    {
        status_ = std::make_shared<Label>();
        status_->setMaxWidth(Region::USE_COMPUTED_SIZE);
        auto space = std::make_shared<Region>();
        HBox::setHgrow(space, Priority::ALWAYS);
        measureLabel_ = std::make_shared<Label>("Measurements");
        measureLabel_->setMinWidth(Region::USE_PREF_SIZE);
        measure_ = std::make_shared<Label>();
        measure_->setMinWidth(170);
        measure_->setPrefWidth(170);
        measure_->setPadding(Insets(2, 6, 2, 6));
        measure_->setStyle("-fx-background-color: white; -fx-border-color: derive(-fx-base, -30%);");
        auto bar = std::make_shared<HBox>(8);
        bar->setAlignment(Pos::CENTER_LEFT);
        bar->setPadding(Insets(3, 6, 3, 8));
        bar->getChildren().addAll(status_, space, measureLabel_, measure_);
        return bar;
    }

    std::shared_ptr<ContextMenu> MainWindow::buildContextMenu()
    {
        auto menu = std::make_shared<ContextMenu>();
        // What is clicked is meant, unless it belongs to what is selected already.
        const auto hit = editor_.view().pick(editor_.mouse());
        if (hit && !editor_.document.isSelected(*hit))
            editor_.document.select({*hit});
        const auto add = [&](const std::string& text, std::function<void()> action) {
            auto entry = std::make_shared<MenuItem>(text);
            entry->setOnAction([action = std::move(action)] { action(); });
            menu->getItems().add(entry);
        };
        const auto separate = [&] {
            if (!menu->getItems().isEmpty())
                menu->getItems().add(line());
        };
        const auto command = [this](std::function<void(Document&)> what) {
            return [this, what = std::move(what)] {
                editor_.tool().cancel();
                what(editor_.document);
            };
        };
        Document& document = editor_.document;
        const auto textureMenu = [&](commands::Side side, const auto& put) {
            const auto entry = [&](const std::string& text, std::function<void(Document&)> what) {
                auto one = std::make_shared<MenuItem>(text);
                one->setOnAction([this, what = std::move(what)] {
                    if (editor_.tool().isBusy())
                        editor_.tool().cancel();
                    what(editor_.document);
                });
                put(one);
            };
            entry("Rotate 90°", [side](Document& d) { commands::turnTexture(d, side, 90); });
            entry("Rotate 180°", [side](Document& d) { commands::turnTexture(d, side, 180); });
            entry("Rotate 270°", [side](Document& d) { commands::turnTexture(d, side, 270); });
            entry("Flip Left/Right", [side](Document& d) { commands::flipTexture(d, side, false); });
            entry("Flip Up/Down", [side](Document& d) { commands::flipTexture(d, side, true); });
            entry("Fit to Face", [side](Document& d) { commands::fitTexture(d, side); });
            entry("Reset Position", [side](Document& d) { commands::resetTexture(d, side); });
        };
        if (const auto* texture = dynamic_cast<const TextureTool*>(&editor_.tool()))
        {
            add("Done", [this] { editor_.use(ToolKind::Select); });
            separate();
            textureMenu(texture->side(), [&](const std::shared_ptr<MenuItem>& one) { menu->getItems().add(one); });
            return menu;
        }
        const Definition& content = document.activeContent();
        const Selection& selection = document.selection();
        const auto edges = document.selected(Entity::Kind::Edge), faces = document.selected(Entity::Kind::Face), instances = document.selected(Entity::Kind::Instance), sections = document.selected(Entity::Kind::Section);
        if (!selection.empty())
        {
            add("Entity Info", [this] { panel(PanelKind::EntityInfo).show(); });
            add("Erase", [this] { editor_.deleteSelection(); });
            add("Hide", command([](Document& d) { commands::setHidden(d, true); }));
        }
        if (!instances.empty())
        {
            separate();
            const Id first = *instances.begin();
            const bool locked = content.instances[first].locked, group = document.model().definition(content.instances[first].definition).kind == Definition::Kind::Group;
            add(locked ? "Unlock" : "Lock", command([locked](Document& d) { commands::setLocked(d, !locked); }));
            if (instances.size() == 1 && !locked)
                add(group ? "Edit Group" : "Edit Component", command([first](Document& d) { d.open(first); }));
            if (commands::canExplode(document))
                add("Explode", command(commands::explode));
            if (instances.size() == 1 && !locked)
                add("Change Axes", [this, first] { editor_.use(std::make_unique<AxesTool>(editor_, first), ToolKind::Axes); });
            if (!group)
                add("Make Unique", command(commands::makeUnique));
            if (commands::canUnglue(document))
                add("Unglue", command([](Document& d) { commands::setGlued(d, false); }));
            else if (commands::canGlue(document))
                add("Glue to Face", command([](Document& d) { commands::setGlued(d, true); }));
        }
        if (!selection.empty())
        {
            separate();
            add("Make Component...", [this] { application::Platform::runLater([this] { makeComponent(); }); });
            add("Make Group", command([](Document& d) { (void)commands::makeInstance(d, Definition::Kind::Group); }));
            auto flip = std::make_shared<Menu>("Flip Along");
            for (int axis = 0; axis < 3; ++axis)
            {
                static constexpr const char* names[] = {"Red Axis", "Green Axis", "Blue Axis"};
                auto entry = std::make_shared<MenuItem>(names[axis]);
                entry->setOnAction([this, axis] {
                    editor_.tool().cancel();
                    commands::flip(editor_.document, axis, editor_.axes());
                });
                flip->getItems().add(entry);
            }
            menu->getItems().add(flip);
        }
        if (!faces.empty())
        {
            separate();
            add("Reverse Faces", command(commands::reverseFaces));
            if (faces.size() == 1)
                add("Orient Faces", command(commands::orientFaces));
            const auto side = editor_.sideAt(editor_.mouse());
            if (faces.size() == 1 && side && side->face == *faces.begin())
            {
                const FaceLook& look = content.mesh.faces[side->face].look;
                const Id material = side->back ? look.back : look.front;
                if (commands::texturedMaterial(document, *side) != NONE)
                {
                    auto texture = std::make_shared<Menu>("Texture");
                    auto position = std::make_shared<MenuItem>("Position");
                    position->setOnAction([this, side = *side] { editor_.positionTexture(side); });
                    texture->getItems().addAll(position, line());
                    textureMenu(*side, [&](const std::shared_ptr<MenuItem>& one) { texture->getItems().add(one); });
                    menu->getItems().add(texture);
                    add("Make Unique Texture", [this, side = *side] {
                        editor_.tool().cancel();
                        if (commands::makeUniqueTexture(editor_.document, side) == NONE)
                            editor_.tell("The picture of this texture cannot be read.");
                    });
                }
                if (material != NONE)
                    add("Select All With This Material", [this, material] { editor_.document.select(commands::havingMaterial(editor_.document, material)); });
            }
        }
        if (canIntersect())
        {
            separate();
            auto meet = std::make_shared<Menu>("Intersect Faces");
            for (const auto& [text, with] : {std::pair{"With Model", commands::With::Model}, {"With Selection", commands::With::Selection}, {"With Context", commands::With::Context}})
            {
                auto entry = std::make_shared<MenuItem>(text);
                entry->setOnAction([this, with] { intersectFaces(with); });
                meet->getItems().add(entry);
            }
            menu->getItems().add(meet);
        }
        if (selection.empty() && editor_.isOnAxes(editor_.mouse()))
        {
            separate();
            add("Place Axes", [this] { editor_.use(ToolKind::Axes); });
            if (document.path().empty() && !document.model().axes.isIdentity())
                add("Reset Axes", command([](Document& d) { commands::setAxes(d, {}); }));
            add("Align View", [this] { editor_.look(StandardView::Top); });
            add("Hide Axes", [this] { changeStyle("Axes", [](Style& style) { style.showAxes = false; }); });
        }
        if (!edges.empty() || !faces.empty())
            add("Soften Edges...", [this] { panel(PanelKind::SoftenEdges).show(); });
        if (!sections.empty())
        {
            separate();
            const Id first = *sections.begin();
            const bool active = content.sections[first].active;
            add(active ? "Do Not Cut" : "Active Cut", command([first, active](Document& d) { commands::activateSection(d, active ? NONE : first); }));
            add("Reverse", command(commands::reverseSections));
        }
        separate();
        if (!document.path().empty())
            add("Close Group/Component", command([](Document& d) { d.close(); }));
        if (!selection.empty())
            add("Zoom Selection", [this] {
                Box box;
                for (const Vec3 corner : boundsOf(editor_.document, editor_.document.selection()).corners())
                    box.add(editor_.toWorld(corner));
                editor_.zoomTo(box);
            });
        add("Zoom Extents", [this] { editor_.zoomExtents(); });
        return menu;
    }

    bool MainWindow::canIntersect() const { return !editor_.document.selected(Entity::Kind::Face).empty() || !editor_.document.selected(Entity::Kind::Instance).empty(); }

    void MainWindow::intersectFaces(commands::With with)
    {
        editor_.tool().cancel();
        const std::size_t lines = commands::intersectFaces(editor_.document, with);
        editor_.changed();
        showStatus(lines == 0 ? "The selected faces meet no others." : "Drawn: " + std::to_string(lines) + (lines == 1 ? " line." : " lines."));
    }

    std::shared_ptr<MenuItem> MainWindow::panelItem(PanelKind kind, const std::string& text, const char* keys)
    {
        return check(text, keys, [this, kind] { panel(kind).isShown() ? panel(kind).hide() : panel(kind).show(); },
                     [this, kind] {
                         const auto at = panels_.find(kind);
                         return at != panels_.end() && at->second->isShown();
                     });
    }

    Panel& MainWindow::panel(PanelKind kind)
    {
        auto& one = panels_[kind];
        if (!one)
            one = makePanel(kind, panelContext_);
        return *one;
    }

    void MainWindow::makeComponent()
    {
        editor_.tool().cancel();
        if (editor_.document.selection().empty())
            return;
        auto name = std::make_shared<TextField>("Component"), description = std::make_shared<TextField>();
        name->setPrefColumnCount(24);
        auto faces = std::make_shared<CheckBox>("Always face the camera");
        faces->setMinWidth(Region::USE_PREF_SIZE);
        auto glue = std::make_shared<ComboBox<std::string>>();
        for (const auto& one : GLUE_NAMES)
            glue->getItems().add(one);
        glue->getSelectionModel()->select(0);
        auto cuts = std::make_shared<CheckBox>("Cut an opening into the face");
        cuts->setMinWidth(Region::USE_PREF_SIZE);
        cuts->setDisable(true);
        glue->setOnAction([faces, cuts, all = glue.get()] {
            const bool glues = all->getSelectionModel()->getSelectedIndex() > 0;
            cuts->setDisable(!glues);
            faces->setDisable(glues);
        });
        auto box = std::make_shared<VBox>(6);
        box->getChildren().addAll(std::make_shared<Label>("Name"), name, std::make_shared<Label>("Description"), description, std::make_shared<Label>("Glue to"), glue, cuts, faces);
        Alert alert(Alert::AlertType::NONE, "", ButtonType::OK, ButtonType::CANCEL);
        alert.initOwner(&stage_);
        alert.setTitle("Make Component");
        alert.setHeaderText("");
        alert.setGraphic(nullptr);
        alert.getDialogPane()->setContent(box);
        application::Platform::runLater([name] { name->requestFocus(); });
        if (alert.showAndWait() == ButtonType::OK)
        {
            const auto to = static_cast<Definition::Glue>(std::max(0, glue->getSelectionModel()->getSelectedIndex()));
            (void)commands::makeInstance(editor_.document, Definition::Kind::Component, name->getText(), description->getText(), to == Definition::Glue::None && faces->isSelected(), to, cuts->isSelected());
        }
        viewport_->requestFocus();
    }

    void MainWindow::askFieldOfView()
    {
        editor_.askText("Field of view, in degrees", formatNumber(editor_.camera().fieldOfView, 1), [this](const std::string& text) {
            if (const auto degrees = parseNumber(text); degrees && *degrees >= 1 && *degrees <= 120)
                editor_.setFieldOfView(*degrees);
            else
                showStatus("The field of view is a number from 1 to 120.");
        });
    }

    // ---- scenes ------------------------------------------------------------------------------------

    void MainWindow::showTabs()
    {
        const auto& scenes = editor_.document.model().scenes;
        if (scene_ != NO_SCENE && scene_ >= scenes.size())
            scene_ = NO_SCENE;
        std::string state;
        for (const Scene& scene : scenes)
            state += scene.name + '\n' + scene.description + '\n';
        if (state != tabsState_)
        {
            tabsState_ = state;
            tabButtons_.clear();
            tabs_->getItems().clear();
            for (std::size_t i = 0; i < scenes.size(); ++i)
            {
                auto tab = std::make_shared<ToggleButton>(scenes[i].name);
                tab->setMnemonicParsing(false);
                tab->setFocusTraversable(false);
                if (!scenes[i].description.empty())
                    tab->setTooltip(std::make_shared<Tooltip>(scenes[i].description));
                tab->setOnAction([this, i] {
                    goToScene(i);
                    viewport_->requestFocus();
                });
                tabButtons_.push_back(tab);
                tabs_->getItems().add(tab);
            }
            tabs_->setVisible(!scenes.empty());
            tabs_->setManaged(!scenes.empty());
        }
        for (std::size_t i = 0; i < tabButtons_.size(); ++i)
            tabButtons_[i]->setSelected(i == scene_);
    }

    void MainWindow::goToScene(std::size_t scene)
    {
        const auto& scenes = editor_.document.model().scenes;
        if (scene >= scenes.size())
            return;
        editor_.tool().cancel();
        const Scene to = scenes[scene];
        scene_ = scene;
        waited_ = 0;
        commands::show(editor_.document, to);
        if (to.keepsCamera)
            editor_.flyTo(to.camera, editor_.document.model().sceneSeconds);
        update();
    }

    void MainWindow::addScene()
    {
        editor_.tool().cancel();
        const auto& scenes = editor_.document.model().scenes;
        std::string name;
        for (std::size_t n = scenes.size() + 1; name.empty() || std::ranges::find(scenes, name, &Scene::name) != scenes.end(); ++n)
            name = "Scene " + std::to_string(n);
        Scene scene = commands::sceneOf(editor_.document, editor_.camera(), name);
        scene_ = scenes.size();
        commands::change(editor_.document, "Add Scene", [&](Model& m) { m.scenes.push_back(std::move(scene)); });
        update();
    }

    void MainWindow::updateScene(std::size_t scene)
    {
        const auto& scenes = editor_.document.model().scenes;
        if (scene >= scenes.size())
            return;
        editor_.tool().cancel();
        const Scene before = scenes[scene];
        Scene now = commands::sceneOf(editor_.document, editor_.camera(), before.name);
        now.description = before.description;
        now.keepsCamera = before.keepsCamera;
        now.keepsStyle = before.keepsStyle;
        now.keepsShadows = before.keepsShadows;
        now.keepsLayers = before.keepsLayers;
        now.keepsSections = before.keepsSections;
        now.keepsAxes = before.keepsAxes;
        now.inAnimation = before.inAnimation;
        commands::change(editor_.document, "Update Scene", [&](Model& m) { m.scenes[scene] = std::move(now); });
        showStatus("\"" + before.name + "\" now shows this view.");
    }

    void MainWindow::play(bool on)
    {
        playing_ = on;
        waited_ = editor_.document.model().sceneDelay; // the first step comes at once
        if (on)
            clock_->begin();
        update();
    }

    bool MainWindow::animate(double seconds)
    {
        if (!playing_)
            return false;
        if (editor_.isFlying())
            return true;
        const auto& model = editor_.document.model();
        waited_ += seconds;
        if (waited_ < model.sceneDelay)
            return true;
        for (std::size_t n = 1; n <= model.scenes.size(); ++n)
        {
            const std::size_t next = (scene_ == NO_SCENE ? n - 1 : scene_ + n) % model.scenes.size();
            if (model.scenes[next].inAnimation && next != scene_)
            {
                goToScene(next);
                return true;
            }
        }
        play(false); // nowhere to go
        return false;
    }

    // ---- keys --------------------------------------------------------------------------------------

    void MainWindow::installKeys(scene::Scene& scene)
    {
        // Filters: the focus may be on a button or in a list, and the tools listen all the same. Only where a text is
        // written, the letters belong to that text.
        const auto writing = [&scene] { return dynamic_cast<TextInputControl*>(scene.getFocusOwner()) != nullptr; };
        keys_.push_back(scene.addEventFilter(KeyEvent::KEY_PRESSED, [this, writing](KeyEvent& event) {
            if (!writing())
                keyPressed(event);
            else if (!event.isShortcutDown() && !event.isAltDown() && (event.getCode().isLetterKey() || event.getCode() == KeyCode::SPACE))
                event.consume(); // not a shortcut of the menu; the letter itself comes as KEY_TYPED
        }));
        keys_.push_back(scene.addEventFilter(KeyEvent::KEY_RELEASED, [this](KeyEvent& event) { keyReleased(event); }));
        keys_.push_back(scene.addEventFilter(KeyEvent::KEY_TYPED, [this, writing](KeyEvent& event) {
            if (!writing())
                keyTyped(event);
        }));
        viewport_->requestFocus();
    }

    void MainWindow::keyPressed(KeyEvent& event)
    {
        const KeyCode code = event.getCode();
        const Modifiers modifiers{event.isShiftDown(), event.isShortcutDown(), event.isAltDown()};
        if (code == KeyCode::SHIFT || code == KeyCode::CONTROL || code == KeyCode::ALT)
        {
            // Held keys repeat; the tools hear of them once.
            bool& down = code == KeyCode::SHIFT ? shift_ : code == KeyCode::CONTROL ? ctrl_ : alt_;
            if (!std::exchange(down, true))
                (void)editor_.key(code == KeyCode::SHIFT ? Key::Shift : code == KeyCode::CONTROL ? Key::Ctrl : Key::Alt, true, modifiers);
            return;
        }
        if (event.isShortcutDown() || event.isAltDown())
        {
            editor_.shortcut();
            return;
        }
        if (code == KeyCode::BACK_SPACE && !typed_.empty())
        {
            typed_.pop_back(); // only ASCII gets in
            updateMeasure();
            event.consume();
        }
        else if (code == KeyCode::ENTER)
        {
            event.consume();
            if (typed_.empty())
                (void)editor_.key(Key::Enter, true, modifiers);
            else
                enterTyped();
        }
        else if (code == KeyCode::ESCAPE)
        {
            event.consume();
            if (!typed_.empty())
            {
                typed_.clear();
                updateMeasure();
            }
            else if (playing_)
                play(false);
            else if (editor_.toolKind() != editor_.baseToolKind())
                editor_.finishTemporary();
            else
                (void)editor_.key(Key::Escape, true, modifiers);
        }
        else if (code == KeyCode::DELETE)
        {
            event.consume();
            editor_.deleteSelection();
        }
        else if (code == KeyCode::LEFT || code == KeyCode::RIGHT || code == KeyCode::UP || code == KeyCode::DOWN)
        {
            // Never to the buttons, which would take the focus.
            event.consume();
            (void)editor_.key(code == KeyCode::LEFT ? Key::Left : code == KeyCode::RIGHT ? Key::Right : code == KeyCode::UP ? Key::Up : Key::Down, true, modifiers);
        }
        else if (!typed_.empty() && (code.isLetterKey() || code == KeyCode::SPACE))
            event.consume(); // a unit is being typed, not the shortcut of a tool
    }

    void MainWindow::releaseKeys()
    {
        if (std::exchange(shift_, false))
            (void)editor_.key(Key::Shift, false, {});
        if (std::exchange(ctrl_, false))
            (void)editor_.key(Key::Ctrl, false, {});
        if (std::exchange(alt_, false))
            (void)editor_.key(Key::Alt, false, {});
    }

    void MainWindow::keyReleased(KeyEvent& event)
    {
        const KeyCode code = event.getCode();
        const Modifiers modifiers{event.isShiftDown(), event.isShortcutDown(), event.isAltDown()};
        if (code == KeyCode::SHIFT && std::exchange(shift_, false))
            (void)editor_.key(Key::Shift, false, modifiers);
        else if (code == KeyCode::CONTROL && std::exchange(ctrl_, false))
            (void)editor_.key(Key::Ctrl, false, modifiers);
        else if (code == KeyCode::ALT && std::exchange(alt_, false))
            (void)editor_.key(Key::Alt, false, modifiers);
        else if (code == KeyCode::LEFT || code == KeyCode::RIGHT || code == KeyCode::UP || code == KeyCode::DOWN)
            (void)editor_.key(code == KeyCode::LEFT ? Key::Left : code == KeyCode::RIGHT ? Key::Right : code == KeyCode::UP ? Key::Up : Key::Down, false, modifiers);
    }

    void MainWindow::keyTyped(KeyEvent& event)
    {
        if (event.isShortcutDown() || event.isAltDown())
            return;
        const std::string& text = event.getCharacter();
        if (text.size() != 1)
            return;
        const char c = text[0];
        const bool digit = c >= '0' && c <= '9', letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool starts = digit || std::string_view("-.,*/x[<'\"").find(c) != std::string_view::npos;
        const bool goesOn = starts || letter || std::string_view(" ;:]>+").find(c) != std::string_view::npos;
        if (typed_.empty() ? !starts : !goesOn)
            return;
        event.consume();
        message_.clear();
        typed_ += c;
        updateMeasure();
    }

    void MainWindow::enterTyped()
    {
        const std::string text = std::exchange(typed_, {});
        message_.clear();
        if (!editor_.enter(text) && message_.empty())
            showStatus("\"" + text + "\" does not fit here.");
        update();
    }

    // ---- what is shown -----------------------------------------------------------------------------

    void MainWindow::update()
    {
        if (updating_ || !viewport_)
            return;
        updating_ = true;
        for (const auto& [item, enabled, checked] : entries_)
        {
            if (enabled)
                item->setDisable(!enabled());
            if (checked)
                static_cast<CheckMenuItem&>(*item).setSelected(checked());
        }
        for (const auto& [button, enabled] : buttons_)
            button->setDisable(!enabled());
        for (const auto& [kind, buttons] : toolButtons_)
            for (const auto& button : buttons)
                button->setSelected(kind == editor_.toolKind());
        const std::string undo = editor_.document.undoName(), redo = editor_.document.redoName();
        undoItem_->setText(undo.empty() ? "Undo" : "Undo " + undo);
        redoItem_->setText(redo.empty() ? "Redo" : "Redo " + redo);
        viewport_->refresh();
        updateMeasure();
        updateTitle();
        showTabs();
        for (const auto& [kind, one] : panels_)
            one->refresh();
        updating_ = false;
    }

    void MainWindow::updateTitle()
    {
        stage_.setTitle((path_.empty() ? std::string("Untitled") : utf8(path_.stem())) + (editor_.document.isModified() ? "*" : "") + " - " + APP_NAME);
    }

    void MainWindow::updateMeasure()
    {
        const Tool& tool = editor_.tool();
        const std::string status = tool.status();
        if (status != lastStatus_)
        {
            lastStatus_ = status;
            message_.clear();
        }
        status_->setText(message_.empty() ? status : message_);
        measureLabel_->setText(tool.measureLabel());
        measure_->setText(typed_.empty() ? tool.measure() : typed_ + "|");
    }

    void MainWindow::showStatus(const std::string& message)
    {
        message_ = message;
        lastStatus_ = editor_.tool().status();
        status_->setText(message.empty() ? lastStatus_ : message);
    }

    void MainWindow::showError(const std::string& header, const std::string& text)
    {
        Alert alert(Alert::AlertType::ERROR, text);
        alert.initOwner(&stage_);
        alert.setTitle(APP_NAME);
        alert.setHeaderText(header);
        (void)alert.showAndWait();
    }

    void MainWindow::showAbout()
    {
        Alert alert(Alert::AlertType::INFORMATION, "A program for drawing in three dimensions, made with CNA and CNAUI.\n\nCopyright (c) 2026 Robert Vokac. MIT license.\n"
                                                   "It contains other works; their licenses are in THIRD_PARTY_NOTICES.md.");
        alert.initOwner(&stage_);
        alert.setTitle(std::string("About ") + APP_NAME);
        alert.setHeaderText(std::string(APP_NAME) + " " + SKETCH_VERSION);
        alert.setGraphic(iconFor(Icon::Iso, 48));
        (void)alert.showAndWait();
    }

    void MainWindow::changeStyle(const std::string& name, const std::function<void(Style&)>& change)
    {
        editor_.tool().cancel();
        editor_.document.begin(name);
        change(editor_.document.change().style);
        editor_.document.commit();
    }

    // ---- files -------------------------------------------------------------------------------------

    bool MainWindow::mayClose()
    {
        editor_.tool().cancel();
        if (!editor_.document.isModified())
            return true;
        const ButtonType yes("Save", ButtonBar::ButtonData::YES), no("Don't Save", ButtonBar::ButtonData::NO);
        Alert alert(Alert::AlertType::CONFIRMATION, "Otherwise they are lost.", yes, no, ButtonType::CANCEL);
        alert.initOwner(&stage_);
        alert.setTitle(APP_NAME);
        alert.setHeaderText("Save the changes to \"" + (path_.empty() ? std::string("Untitled") : utf8(path_.filename())) + "\"?");
        const auto answer = alert.showAndWait();
        if (answer == yes)
            return save();
        return answer == no;
    }

    /// Nothing of the last model may go on in the next one.
    void MainWindow::reset()
    {
        playing_ = false;
        scene_ = NO_SCENE;
        editor_.paint = NONE;
        editor_.surroundings = {};
        editor_.use(ToolKind::Select);
    }

    void MainWindow::newModel()
    {
        if (!mayClose())
            return;
        path_.clear();
        reset();
        editor_.document.replace(Model());
        editor_.setCamera(Camera());
        update();
    }

    void MainWindow::openModel()
    {
        if (!mayClose())
            return;
        if (const auto path = files::askOpen(stage_, "Open", files::models(), path_.parent_path()))
            open(*path);
    }

    void MainWindow::open(const std::filesystem::path& path)
    {
        try
        {
            file::Contents contents = file::load(path);
            reset();
            editor_.document.replace(std::move(contents.model));
            editor_.setCamera(contents.camera);
            path_ = std::filesystem::absolute(path);
            takeRecent(path_);
            update();
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path.filename()) + "\" cannot be opened.", error.what());
        }
    }

    bool MainWindow::save() { return path_.empty() ? saveAs() : saveTo(path_); }

    bool MainWindow::saveAs()
    {
        const auto path = files::askSave(stage_, "Save As", files::models(), path_.empty() ? "Untitled.csk" : utf8(path_.filename()), path_.parent_path());
        if (!path)
            return false;
        return saveTo(*path);
    }

    bool MainWindow::saveTo(const std::filesystem::path& path)
    {
        try
        {
            editor_.tool().cancel();
            const file::Contents contents{editor_.document.model(), editor_.camera(), viewport_->thumbnail()};
            file::save(path, contents);
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path.filename()) + "\" cannot be saved.", error.what());
            return false;
        }
        path_ = std::filesystem::absolute(path);
        editor_.document.markSaved();
        takeRecent(path_);
        update();
        showStatus("Saved.");
        return true;
    }

    void MainWindow::takeRecent(const std::filesystem::path& path)
    {
        std::erase(recentPaths_, path);
        recentPaths_.insert(recentPaths_.begin(), path);
        if (recentPaths_.size() > 10)
            recentPaths_.resize(10);
        fillRecent();
        const auto file = configurationFile("recent");
        std::error_code ignored;
        std::filesystem::create_directories(file.parent_path(), ignored);
        std::ofstream out(file); // if it cannot be written, the list ends with the program
        for (const auto& one : recentPaths_)
            out << utf8(one) << '\n';
    }

    void MainWindow::fillRecent()
    {
        recent_->getItems().clear();
        for (const auto& path : recentPaths_)
        {
            auto entry = std::make_shared<MenuItem>(utf8(path.filename()));
            entry->setMnemonicParsing(false);
            entry->setOnAction([this, path] {
                application::Platform::runLater([this, path] {
                    if (mayClose())
                        open(path);
                });
            });
            recent_->getItems().add(entry);
        }
        recent_->setDisable(recentPaths_.empty());
    }
}
