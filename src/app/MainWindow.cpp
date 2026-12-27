// SPDX-License-Identifier: MIT
#include "app/Browser.hpp"
#include "app/Configuration.hpp"
#include "app/Dialogs.hpp"
#include "app/Files.hpp"
#include "app/MainWindow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <cstdlib>
#include <fstream>

#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/control/DialogPane.hpp"
#include "CNAUI/scene/control/TextInputControl.hpp"
#include "CNAUI/scene/control/TextInputDialog.hpp"
#include "core/Commands.hpp"
#include "core/Edit.hpp"
#include "core/File.hpp"
#include "core/Library.hpp"
#include "core/Units.hpp"
#include "tools/PhotoTool.hpp"
#include "tools/SelectTools.hpp"
#include "tools/Sentences.hpp"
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
                        [this](const std::set<std::size_t>& scenes) { updateScenes(scenes); }, [this](const std::set<std::size_t>& scenes) { pictureScenes(scenes); }, [this](Vec2 pixel, std::function<void(sketch::Color)> done) { viewport_->askColor(pixel, std::move(done)); }, [this] { return viewport_->thumbnail(); }, [this] { return path_; },
                        [this](Node& at, double x, double y) {
                            // Of what is selected; where the mouse was in the view does not matter here.
                            context_ = buildContextMenu(false);
                            Document& document = editor_.document;
                            if (const auto some = document.selected(Entity::Kind::Instance); some.size() == 1 && document.selection().size() == 1)
                            {
                                auto rename = std::make_shared<MenuItem>("Rename...");
                                rename->setOnAction([this, id = *some.begin()] {
                                    application::Platform::runLater([this, id] {
                                        const auto& all = editor_.document.activeContent().instances;
                                        if (!all.has(id))
                                            return;
                                        editor_.askText("Name", all[id].name, [this, id](const std::string& name) { commands::renameInstance(editor_.document, id, name); });
                                    });
                                });
                                context_->getItems().addAll(line(), rename);
                            }
                            if (!context_->getItems().isEmpty())
                                context_->show(at, x, y);
                        },
                        [this] { addPhoto(); },
                        [this] {
                            std::vector<Context::Taken> places;
                            for (const auto& [kind, one] : panels_)
                                if (one && one->isShown())
                                    if (const auto at = one->place())
                                        places.push_back({*at, one->size()});
                            return places;
                        },
                        [this](const std::set<std::size_t>& scenes) { removeScenes(scenes); }, [this](std::size_t scene, bool later) { moveScene(scene, later); }, [this] { return scene_; }}
    {
        std::ifstream recent(configurationFile("recent"));
        for (std::string name; std::getline(recent, name);)
            if (!name.empty())
                recentPaths_.emplace_back(std::u8string(name.begin(), name.end()));

        viewport_ = std::make_shared<Viewport>(editor_);
        viewport_->onFailure = [this](const std::string& text) { showError("The 3D view cannot be shown.", text); };
        viewport_->onContextMenu = [this](double x, double y) {
            context_ = buildContextMenu(true);
            if (!context_->getItems().isEmpty())
                context_->show(*viewport_, x, y);
        };
        top_ = std::make_shared<VBox>();
        buildBars();
        top_->getChildren().add(0, buildMenu());
        root_->setTop(top_);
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
            if (const bool matching = editor_.isMatchingPhoto(); std::exchange(matching_, matching) && !matching && scene_ < editor_.document.model().scenes.size())
                application::Platform::runLater([this] { if (scene_ < editor_.document.model().scenes.size()) pictureScenes({scene_}); });
            // The bucket is of no use without a material. The window comes with it once, so that it can be closed.
            if (const ToolKind now = editor_.baseToolKind(); std::exchange(lastTool_, now) != now && now == ToolKind::PaintBucket)
                panel(PanelKind::Materials).show();
            update();
        };
        editor_.onViewChange = [this] {
            viewport_->refresh();
            updateMeasure();
            // Whether a photograph is seen depends on the view alone.
            if (const auto photo = panels_.find(PanelKind::MatchPhoto); photo != panels_.end())
                photo->second->refresh();
            for (const auto& [button, enabled] : buttons_)
                button->setDisable(!enabled());
            updateEntries(true);
        };
        editor_.onMessage = [this](const std::string& message) { showStatus(message); };
        const auto part = [](const char* key, double usual) { return std::clamp(parseNumber(settings::get(key, "")).value_or(usual * 100) / 100, 0.0, 0.95); };
        editor_.surroundings.fadeRest = part("fade rest", editor_.surroundings.fadeRest);
        editor_.surroundings.fadeSimilar = part("fade similar", editor_.surroundings.fadeSimilar);
        editor_.surroundings.componentAxes = settings::get("component axes") == "on";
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
        editor_.writeText = [this](Vec2 pixel, const std::string& present, bool lines, std::function<void(std::optional<std::string>)> done) { viewport_->write(pixel, present, lines, std::move(done)); };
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
            if (!editor_.isFlying() && std::exchange(unseen_, false))
                application::Platform::runLater([this] {
                    const auto& scenes = editor_.document.model().scenes;
                    if (scene_ < scenes.size() && !scenes[scene_].picture)
                        pictureScenes({scene_});
                });
            return animate(seconds) || moving;
        });
        editor_.onMotion = [this] { clock_->begin(); };
        explainMenus();
        applyPreferences();
        begin();
        update();
        reminding_ = std::jthread([this, alive = std::weak_ptr(alive_)](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any sleeping;
            while (!stop.stop_requested())
            {
                std::unique_lock lock(mutex);
                sleeping.wait_for(lock, stop, std::chrono::seconds(15), [] { return false; });
                if (!stop.stop_requested())
                    application::Platform::runLater([this, alive] {
                        if (!alive.expired())
                            keepSafe();
                    });
            }
        });
    }

    MainWindow::~MainWindow()
    {
        clock_->stop();
        menuWatch_->stop();
        reminding_ = {};
    }

    // ---- building ----------------------------------------------------------------------------------

    std::shared_ptr<MenuItem> MainWindow::item(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> enabled)
    {
        auto result = std::make_shared<MenuItem>(text);
        if (*keys != 0)
            result->setAccelerator(KeyCombination::valueOf(keys));
        result->setOnAction([action = std::move(action)] { action(); });
        if (enabled)
            entries_.push_back({result, std::move(enabled), {}, ofView_});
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
        entries_.push_back({result, std::move(enabled), std::move(checked), ofView_});
        return result;
    }

    std::shared_ptr<MenuItem> MainWindow::toolItem(ToolKind kind, const char* keys)
    {
        return check(nameOf(kind), keys, [this, kind] { editor_.use(kind); }, [this, kind] { return editor_.toolKind() == kind; });
    }

    namespace
    {
        /// A button of a toolbar has a frame only under the mouse, or while its tool is in hand.
        void flat(ButtonBase& button)
        {
            const auto dress = [&button] {
                const auto* toggle = dynamic_cast<const ToggleButton*>(&button);
                const bool on = toggle != nullptr && toggle->isSelected(), under = button.isHover() && !button.isDisabled();
                button.setStyle(on ? "-fx-background-color: derive(-fx-accent, 75%); -fx-border-color: -fx-accent; -fx-border-width: 1; -fx-background-radius: 2; -fx-border-radius: 2;"
                                : under ? "-fx-background-color: derive(-fx-accent, 85%); -fx-border-color: derive(-fx-accent, 40%); -fx-border-width: 1; -fx-background-radius: 2; -fx-border-radius: 2;"
                                        : "-fx-background-color: transparent; -fx-border-color: transparent; -fx-border-width: 1;");
            };
            button.hoverProperty().addListener([dress](const auto&, const bool&, const bool&) { dress(); });
            if (auto* toggle = dynamic_cast<ToggleButton*>(&button))
                toggle->selectedProperty().addListener([dress](const auto&, const bool&, const bool&) { dress(); });
            dress();
        }
    }

    std::shared_ptr<ToggleButton> MainWindow::toolButton(ToolKind kind, const char* keys)
    {
        auto result = std::make_shared<ToggleButton>();
        icons_.push_back([this, kind, button = result.get()] { button->setGraphic(iconFor(kind, iconSize_)); });
        icons_.back()();
        result->setFocusTraversable(false);
        result->setPadding(Insets(4));
        flat(*result);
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
        icons_.push_back([this, icon, button = result.get()] { button->setGraphic(iconFor(icon, iconSize_)); });
        icons_.back()();
        result->setFocusTraversable(false);
        result->setPadding(Insets(4));
        flat(*result);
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
        const auto unlocked = [this] { return !editor_.document.selection().empty() && !commands::isLocked(editor_.document); };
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
                                     item("Save", "Shortcut+S", later([this] { (void)save(); })), item("Save As...", "Shortcut+Shift+S", later([this] { (void)saveAs(); })), item("Save A Copy As...", "", later([this] { saveCopy(); })), item("Save As Template...", "", [this] { saveTemplate(); }),
                                     item("Revert", "", later([this] { revert(); }), [this] { return !path_.empty() && editor_.document.isModified(); }), line(), item("Import...", "", later([this] { import(); })),
                                     menuOf("Export", {item("Picture (PNG)...", "", later([this] { exports_->picture(path_); })), item("PDF...", "", later([this] { exports_->pdf(path_); })),
                                                      item("Animation...", "", later([this] {
                                                               play(false);
                                                               exports_->animation(path_);
                                                           }), [this] { return std::ranges::count_if(editor_.document.model().scenes, &Scene::inAnimation) > 1; }), line(), item("COLLADA...", "", later([this] { exports_->collada(path_); })), item("Wavefront OBJ...", "", later([this] { exports_->obj(path_); })), item("glTF...", "", later([this] { exports_->gltf(path_); })), item("DXF...", "", later([this] { exports_->dxf(path_); }))}), line(), item("Generate Report...", "", later([this] { exports_->report(path_); })), item("Print...", "Shortcut+P", later([this] { exports_->print(path_); })), line(),
                                     item("Exit", "Shortcut+Q", later([this] {
                                              if (!mayClose())
                                                  return;
                                              rememberPanels();
                                              application::Platform::exit();
                                          }))});

        undoItem_ = item("Undo", "Shortcut+Z", [this] { editor_.undo(); }, [this] { return editor_.document.canUndo() || editor_.tool().isBusy(); });
        redoItem_ = item("Redo", "Shortcut+Y", [this] { editor_.redo(); }, [this] { return editor_.document.canRedo(); });
        selectionMenu_ = std::make_shared<Menu>("No Selection");
        photosMenu_ = std::make_shared<Menu>("Edit Matched Photo");
        photosMenu_->setDisable(true);
        selectionMenu_->setDisable(true);
        auto edit = menuOf("_Edit", {undoItem_, redoItem_, line(), item("Cut", "Shortcut+X", [this] { editor_.cutSelection(); }, selected), item("Copy", "Shortcut+C", [this] { editor_.copySelection(); update(); }, selected),
                                     item("Paste", "Shortcut+V", [this] { editor_.paste(); }, [this] { return editor_.canPaste(); }), item("Paste In Place", "", [this] { editor_.pasteInPlace(); }, [this] { return editor_.canPaste(); }),
                                     item("Delete", "", [this] { editor_.deleteSelection(); }, selected), item("Delete Guides", "", command(commands::deleteGuides), [this] { return !editor_.document.activeContent().guides.empty(); }), line(),
                                     item("Select All", "Shortcut+A", [this] { editor_.selectAll(); }), item("Select None", "Shortcut+T", [this] { editor_.selectNone(); }, selected), line(),
                                     item("Hide", "", [this] { hide(); }, unlocked),
                                     menuOf("Unhide", {item("Selected", "", command([](Document& d) { commands::setHidden(d, false); }), selected), item("Last", "", [this] { unhideLast(); }, [this] { return !hiddenLast_.second.empty(); }), item("All", "", command(commands::showAll))}),
                                     item("Lock", "", command([](Document& d) { commands::setLocked(d, true); }), instances),
                                     menuOf("Unlock", {item("Selected", "", command([](Document& d) { commands::setLocked(d, false); }), instances), item("All", "", [this] { unlockAll(); })}), line(), item("Make Component...", "G", later([this] { makeComponent(); }), unlocked),
                                     item("Make Group", "", command([](Document& d) { (void)commands::makeInstance(d, Definition::Kind::Group); }), unlocked),
                                     item("Close Group/Component", "", command([](Document& d) { d.close(); }), [this] { return !editor_.document.path().empty(); }), line(), menuOf("Intersect Faces", {item("With Model", "", [this] { intersectFaces(commands::With::Model); }, touching), item("With Selection", "", [this] { intersectFaces(commands::With::Selection); }, touching),
                                                                item("With Context", "", [this] { intersectFaces(commands::With::Context); }, touching)}), line(), selectionMenu_});

        auto view = menuOf("_View", {barsMenu(), check("Scene Tabs", "", [] { settings::set("scene tabs", settings::get("scene tabs") == "off" ? "" : "off"); }, [] { return settings::get("scene tabs") != "off"; }, [this] { return !editor_.document.model().scenes.empty(); }), line(),
                                     styleItem("Hidden Geometry", "", &Style::showHidden), styleItem("Section Planes", "", &Style::showSections), styleItem("Section Cuts", "", &Style::sectionCuts), styleItem("Axes", "", &Style::showAxes), styleItem("Guides", "", &Style::showGuides), line(),
                                     check("Shadows", "", [this] { editor_.document.adjust([](Model& m) { m.shadows.shown = !m.shadows.shown; }, true); }, [this] { return editor_.document.model().shadows.shown; }),
                                     check("Fog", "", [this] { editor_.document.adjust([](Model& m) { m.fog.shown = !m.fog.shown; }, true); }, [this] { return editor_.document.model().fog.shown; }), line(),
                                     menuOf("Edge Style", {styleItem("Edges", "", &Style::edges), styleItem("Back Edges", "K", &Style::backEdges), styleItem("Profiles", "", &Style::profiles), styleItem("Depth Cue", "", &Style::depthCue), styleItem("Extension", "", &Style::extension)}),
                                     menuOf("Face Style", {styleItem("X-ray", "", &Style::xray), line(), faces("Wireframe", Style::Faces::Wireframe), faces("Hidden Line", Style::Faces::HiddenLine), faces("Shaded", Style::Faces::Shaded),
                                                           faces("Shaded With Textures", Style::Faces::Textured), faces("Monochrome", Style::Faces::Monochrome)}),
                                     menuOf("Component Edit", {surroundings("Hide Rest Of Model", &Surroundings::hideRest), surroundings("Hide Similar Components", &Surroundings::hideSimilar)}), line(),
                                     menuOf("Animation", {item("Add Scene", "", [this] { addScene(); }), item("Update Scene", "", [this] { updateScenes({scene_}); }, [this] { return scene_ < editor_.document.model().scenes.size(); }), item("Delete Scene", "", [this] { removeScenes({scene_}); }, [this] { return scene_ < editor_.document.model().scenes.size(); }), line(),
                                                          item("Previous Scene", "Page_Up", [this] { goToScene((scene_ == NO_SCENE || scene_ == 0 ? editor_.document.model().scenes.size() : scene_) - 1); }, [this] { return !editor_.document.model().scenes.empty(); }),
                                                          item("Next Scene", "Page_Down", [this] { goToScene(scene_ == NO_SCENE || scene_ + 1 >= editor_.document.model().scenes.size() ? 0 : scene_ + 1); }, [this] { return !editor_.document.model().scenes.empty(); }), line(),
                                                          check("Play", "", [this] { play(!playing_); }, [this] { return playing_; }, [this] { return playing_ || editor_.document.model().scenes.size() > 1; }),
                                                          item("Settings...", "", [this] {
                                                                   panel(PanelKind::ModelInfo).show();
                                                                   panel(PanelKind::ModelInfo).showAnimation();
                                                               })})});

        ofView_ = true;
        auto camera = menuOf("_Camera", {item("Previous", "", [this] { editor_.previousView(); }, [this] { return editor_.hasPreviousView(); }), item("Next", "", [this] { editor_.nextView(); }, [this] { return editor_.hasNextView(); }), line(),
                                         menuOf("Standard Views", {viewItem("Top", StandardView::Top, "F2"), viewItem("Bottom", StandardView::Bottom), viewItem("Front", StandardView::Front, "F3"), viewItem("Back", StandardView::Back), viewItem("Left", StandardView::Left),
                                                                   viewItem("Right", StandardView::Right, "F4"), viewItem("Iso", StandardView::Iso, "F5")}), line(),
                                         check("Parallel Projection", "", [this] { editor_.setPerspective(false); }, [this] { return !editor_.camera().perspective; }), check("Perspective", "", [this] { editor_.setPerspective(true); }, [this] { return editor_.camera().perspective && !editor_.camera().twoPoint; }),
                                         check("Two-Point Perspective", "", [this] { editor_.setTwoPoint(); }, [this] { return editor_.camera().perspective && editor_.camera().twoPoint; }), line(),
                                         item("Match New Photo...", "", later([this] { addPhoto(); })), photosMenu_, line(),
                                         toolItem(ToolKind::Orbit, "O"), toolItem(ToolKind::Pan, "H"), toolItem(ToolKind::Zoom, "Z"),
                                         item("Field of View...", "", [this] { askFieldOfView(); }, [this] { return editor_.camera().perspective; }), toolItem(ToolKind::ZoomWindow, "Shortcut+Shift+W"), item("Zoom Extents", "Shortcut+Shift+E", [this] { editor_.zoomExtents(); }),
                                         item("Zoom to Photo", "", [this] { editor_.setCamera(editor_.document.model().scenes[scene_].camera, true); }, [this] { return scene_ < editor_.document.model().scenes.size() && editor_.document.model().scenes[scene_].photo; }), line(),
                                         toolItem(ToolKind::PositionCamera, ""), toolItem(ToolKind::Walk, ""), toolItem(ToolKind::LookAround, "")});

        ofView_ = false;
        auto draw = menuOf("_Draw", {toolItem(ToolKind::Line, "L"), toolItem(ToolKind::Arc, "A"), toolItem(ToolKind::Freehand, ""), line(), toolItem(ToolKind::Rectangle, "R"), toolItem(ToolKind::Circle, "C"), toolItem(ToolKind::Polygon, ""), line(),
                                     menuOf("Sandbox", {item("From Contours", "", [this] { groundFromContours(); }, selected), toolItem(ToolKind::FromScratch, "")})});
        auto tools = menuOf("_Tools", {toolItem(ToolKind::Select, "Space"), toolItem(ToolKind::Eraser, "E"), toolItem(ToolKind::PaintBucket, "B"), line(), toolItem(ToolKind::Move, "M"), toolItem(ToolKind::Rotate, "Q"), toolItem(ToolKind::Scale, "S"), line(), toolItem(ToolKind::PushPull, "P"), toolItem(ToolKind::FollowMe, ""), toolItem(ToolKind::Offset, "F"), line(), toolItem(ToolKind::OuterShell, ""),
                                       menuOf("Solid Tools", {toolItem(ToolKind::Intersect, ""), toolItem(ToolKind::Union, ""), toolItem(ToolKind::Subtract, ""), toolItem(ToolKind::Trim, ""), toolItem(ToolKind::Split, "")}), line(),
                                       toolItem(ToolKind::TapeMeasure, "T"), toolItem(ToolKind::Protractor, ""), toolItem(ToolKind::Axes, ""), line(), toolItem(ToolKind::Dimension, ""), toolItem(ToolKind::Text, ""), item("3D Text...", "", later([this] { placeText(); })), line(), toolItem(ToolKind::SectionPlane, ""), line(),
                                       menuOf("Sandbox", {toolItem(ToolKind::Smoove, ""), toolItem(ToolKind::Stamp, ""), toolItem(ToolKind::Drape, ""), toolItem(ToolKind::AddDetail, ""), toolItem(ToolKind::FlipEdge, "")})});
        auto window = menuOf("_Window", {panelItem(PanelKind::ModelInfo, "Model Info"), panelItem(PanelKind::EntityInfo, "Entity Info", "Shortcut+I"), line(), panelItem(PanelKind::Materials, "Materials"), panelItem(PanelKind::Components, "Components"),
                                         panelItem(PanelKind::Styles, "Styles"), line(), panelItem(PanelKind::Layers, "Layers"), panelItem(PanelKind::Outliner, "Outliner"), panelItem(PanelKind::Scenes, "Scenes"), line(), panelItem(PanelKind::Shadows, "Shadows"), panelItem(PanelKind::Fog, "Fog"), panelItem(PanelKind::MatchPhoto, "Match Photo"),
                                         panelItem(PanelKind::SoftenEdges, "Soften Edges"), panelItem(PanelKind::Instructor, "Instructor"), line(), item("Preferences...", "", later([this] { askPreferences(); })), item("Hide Dialogs", "", [this] {
                                             for (const auto& [kind, one] : panels_)
                                                 one->hide();
                                             update();
                                         })});
        auto help = menuOf("_Help", {item("About CNA Sketch", "", later([this] { showAbout(); }))});
        auto bar = menuBar_ = std::make_shared<MenuBar>();
        bar->getMenus().addAll(std::vector<std::shared_ptr<Menu>>{file, edit, view, camera, draw, tools, window, help});
        shortcuts_ = shortcuts::of(*bar, {recent_, selectionMenu_, photosMenu_});
        shortcuts::load(shortcuts_);
        showShortcuts();
        return bar;
    }

    void MainWindow::showShortcuts()
    {
        for (const auto& [kind, all] : toolButtons_)
        {
            const std::string name = nameOf(kind);
            const auto same = std::ranges::find_if(shortcuts_, [&](const Shortcut& one) { return one.path.ends_with("/" + name); });
            const std::string keys = same == shortcuts_.end() || same->now.isNull() ? "" : " (" + same->now.getDisplayText() + ")";
            for (const auto& one : all)
                one->getTooltip()->setText(name + keys);
        }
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
        measure_->setMinWidth(210);
        measure_->setPrefWidth(210);
        measure_->setPadding(Insets(2, 6, 2, 6));
        measure_->setStyle("-fx-background-color: white; -fx-border-color: derive(-fx-base, -30%);");
        auto bar = std::make_shared<HBox>(8);
        bar->setAlignment(Pos::CENTER_LEFT);
        bar->setPadding(Insets(3, 6, 3, 8));
        bar->getChildren().addAll(status_, space, measureLabel_, measure_);
        return bar;
    }

    namespace
    {
        /// The names of the entries that are highlighted, one in each open menu, from the outermost inwards. Nothing if no menu is open.
        std::optional<std::vector<std::string>> highlighted()
        {
            const css::PseudoClass focused = css::PseudoClass::getPseudoClass("focused");
            std::optional<std::vector<std::string>> names;
            for (const stage::Window* window : stage::Window::getWindows())
            {
                const auto* menu = dynamic_cast<const ContextMenu*>(window);
                if (menu == nullptr || !menu->getScene())
                    continue;
                if (!names)
                    names.emplace();
                for (const auto& row : menu->getScene()->getRoot()->lookupAll(".menu-item"))
                    if (const auto* parts = dynamic_cast<const Parent*>(row.get()); parts != nullptr && std::ranges::contains(row->getPseudoClassStates(), focused))
                        for (const auto& part : parts->getChildrenUnmodifiable())
                            if (const auto* label = dynamic_cast<const Label*>(part.get()))
                            {
                                names->push_back(label->getText());
                                break; // what follows are the keys
                            }
            }
            return names;
        }
    }

    /// While a menu is open, the status line tells what the entry under the mouse does.
    void MainWindow::explainMenus()
    {
        menuWatch_ = std::make_shared<Clock>([this](double) {
            const auto names = highlighted();
            std::string now;
            if (names && !names->empty())
            {
                std::string menu = "Context";
                for (const auto& one : menuBar_->getMenus())
                    if (one->isShowing())
                        menu = one->getText().substr(one->getText().starts_with('_') ? 1 : 0);
                now = sentenceFor(names->size() > 1 ? (*names)[names->size() - 2] : menu, names->back());
            }
            if (now != explained_)
            {
                explained_ = now;
                updateMeasure();
            }
            return names.has_value();
        });
        menusOpened_ = stage::Window::getWindows().subscribe([this] {
            for (const stage::Window* window : stage::Window::getWindows())
                if (dynamic_cast<const ContextMenu*>(window) != nullptr)
                    menuWatch_->begin();
        });
    }

    std::shared_ptr<ContextMenu> MainWindow::buildContextMenu(bool pointed)
    {
        auto menu = std::make_shared<ContextMenu>();
        // What is clicked is meant, unless it belongs to what is selected already.
        const auto hit = pointed ? editor_.view().pick(editor_.mouse()) : std::nullopt;
        if (hit && !editor_.document.isSelected(*hit))
            editor_.document.select(hit->kind == Entity::Kind::Edge && !editor_.document.model().style.showHidden ? wholeOf(editor_.document.activeContent().mesh, *hit) : Selection{*hit});
        if (pointed && !hit && !editor_.document.isRunning())
            editor_.document.clearSelection(); // beside everything nothing is meant, as with a click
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
            auto projected = std::make_shared<CheckMenuItem>("Projected");
            projected->setSelected(commands::isProjected(editor_.document, side));
            projected->setOnAction([this, side] {
                if (editor_.tool().isBusy())
                    editor_.tool().cancel();
                const bool on = !commands::isProjected(editor_.document, side);
                commands::setProjected(editor_.document, side, on);
                if (on)
                    editor_.tell("Take the material from this face with the eyedropper: it is thrown onto what is painted with it then.");
            });
            put(projected);
        };
        if (const auto* photo = dynamic_cast<const PhotoTool*>(&editor_.tool()))
        {
            add("Done", [this] { editor_.use(ToolKind::Line); });
            add("Start Over", [this] {
                if (auto* tool = dynamic_cast<PhotoTool*>(&editor_.tool()))
                    tool->startOver();
            });
            const auto tool = [this](void (*what)(PhotoTool&)) {
                return [this, what] {
                    if (auto* one = dynamic_cast<PhotoTool*>(&editor_.tool()))
                        what(*one);
                };
            };
            add("Cancel Match", tool([](PhotoTool& t) { t.giveUp(); }));
            separate();
            add("Zoom to Photo", [this, n = photo->scene()] { editor_.setCamera(editor_.document.model().scenes[n].camera); });
            add("Zoom to Vanishing Points", tool([](PhotoTool& t) { t.zoomVanishing(); }));
            separate();
            add("Rotate Axes 90° Right", tool([](PhotoTool& t) { t.turn(true); }));
            add("Rotate Axes 90° Left", tool([](PhotoTool& t) { t.turn(false); }));
            separate();
            add("Undo", [this] { editor_.undo(); });
            menu->getItems().get(menu->getItems().size() - 1)->setDisable(!document.canUndo());
            add("Redo", [this] { editor_.redo(); });
            menu->getItems().get(menu->getItems().size() - 1)->setDisable(!document.canRedo());
            return menu;
        }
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
        const auto submenu = [&](const std::string& name, const std::vector<std::pair<std::string, std::function<void()>>>& items) {
            auto sub = std::make_shared<Menu>(name);
            for (const auto& [text, action] : items)
            {
                auto entry = std::make_shared<MenuItem>(text);
                entry->setOnAction(action);
                sub->getItems().add(entry);
            }
            menu->getItems().add(sub);
        };
        const auto ask = [this](std::function<void()> what) { return [what = std::move(what)] { application::Platform::runLater(what); }; };
        if (!selection.empty())
        {
            add("Entity Info", [this] { panel(PanelKind::EntityInfo).show(); });
            if (!commands::isLocked(document))
            {
                add("Erase", [this] { editor_.deleteSelection(); });
                add("Hide", [this] { hide(); });
            }
        }
        const auto makeThem = [&] {
            add("Make Component...", [this] { application::Platform::runLater([this] { makeComponent(); }); });
            add("Make Group", command([](Document& d) { (void)commands::makeInstance(d, Definition::Kind::Group); }));
        };
        if (!instances.empty())
        {
            const Id first = *instances.begin();
            // A picture is one thing: what is in it is not worked on.
            const Id picture = instances.size() == 1 ? commands::pictureIn(document.model(), content.instances[first].definition) : NONE;
            const bool locked = content.instances[first].locked, group = document.model().definition(content.instances[first].definition).kind == Definition::Kind::Group;
            add(locked ? "Unlock" : "Lock", command([locked](Document& d) { commands::setLocked(d, !locked); }));
            if (instances.size() == 1 && !locked && picture == NONE)
                add(group ? "Edit Group" : "Edit Component", command([first](Document& d) { d.open(first); }));
            if (commands::canExplode(document))
                add("Explode", command(commands::explode));
            if (edges.empty() && faces.empty() && !commands::isLocked(document))
                makeThem();
            separate();
            if (instances.size() == 1 && !locked && picture == NONE)
                add("Change Axes", [this, first] { editor_.use(std::make_unique<AxesTool>(editor_, first), ToolKind::Axes); });
            if (!group && commands::canMakeUnique(document))
                add("Make Unique", command(commands::makeUnique));
            if (commands::canUnglue(document))
                add("Unglue", command([](Document& d) { commands::setGlued(d, false); }));
            else if (commands::canGlue(document))
                add("Glue to Face", command([](Document& d) { commands::setGlued(d, true); }));
            if (picture == NONE && commands::canResetScale(document))
                add("Reset Scale", command(commands::resetScale));
            if (commands::canResetSkew(document))
                add("Reset Skew", command(commands::resetSkew));
            if (picture == NONE && commands::canScaleDefinition(document))
                add("Scale Definition", command(commands::scaleDefinition));
            if (picture != NONE)
            {
                add("Export Picture...", ask([this, picture] { exportPicture(picture); }));
                add("Reload Picture...", ask([this, picture] { reloadPicture(picture); }));
            }
            if (instances.size() == 1 && !group)
            {
                const Id kind = content.instances[first].definition;
                add("Reload...", ask([this, kind] { reloadComponent(kind); }));
                add("Save As...", ask([this, kind] { saveComponent(kind); }));
            }
        }
        if (!edges.empty() || !faces.empty())
        {
            separate();
            const auto reach = [this](commands::Reach how) { return [this, how] { editor_.document.select(commands::extended(editor_.document, how)); }; };
            std::vector<std::pair<std::string, std::function<void()>>> more;
            if (!faces.empty())
                more.emplace_back("Bounding Edges", reach(commands::Reach::BoundingEdges));
            more.insert(more.end(), {{"Connected Faces", reach(commands::Reach::ConnectedFaces)}, {"All Connected", reach(commands::Reach::AllConnected)}, {"All on Same Layer", reach(commands::Reach::SameLayer)}, {"All With Same Material", reach(commands::Reach::SameMaterial)}});
            submenu("Select", more);
        }
        if (!faces.empty())
        {
            const Id first = *faces.begin();
            const FaceLook look = content.mesh.faces[first].look;
            submenu("Area", {{"Selection", ask([this] { showArea("The selected faces", commands::areaOfSelection(editor_.document)); })},
                             {"Layer", ask([this, layer = look.layer] { showArea("All faces on layer \"" + editor_.document.model().layers[layer].name + "\"", commands::areaOnLayer(editor_.document, layer)); })},
                             {"Material", ask([this, material = look.front] {
                                  showArea(material == NONE ? "All sides of faces without a material" : "All sides of faces with \"" + editor_.document.model().materials[material].name + "\"", commands::areaOf(editor_.document.model(), material));
                              })}});
        }
        if (!edges.empty() && faces.empty())
        {
            const std::set<Id> curves = [&] {
                std::set<Id> some;
                for (const Id e : edges)
                    if (content.mesh.edges[e].curve != NONE)
                        some.insert(content.mesh.edges[e].curve);
                return some;
            }();
            const bool soft = std::ranges::all_of(edges, [&](Id e) { return content.mesh.edges[e].soft; });
            add(soft ? "Unsoften" : "Soften", command([soft](Document& d) { commands::setSoft(d, !soft); }));
            if (commands::divisionOf(editor_.document, 2))
                add("Divide", [this] { editor_.use(ToolKind::Divide); });
            else if (curves.empty())
                add("Divide...", [this] {
                    editor_.askText("How many pieces of each edge?", "2", [this](const std::string& text) {
                        if (const auto parts = parseNumber(text); parts && *parts >= 2 && *parts <= 1000)
                            commands::divide(editor_.document, static_cast<int>(*parts));
                        else
                            showStatus("The number of pieces is from 2 to 1000.");
                    });
                });
            if (!curves.empty())
            {
                const auto kinds = [&](auto... kind) { return std::ranges::any_of(curves, [&](Id curve) { return ((content.mesh.curves[curve].kind == kind) || ...); }); };
                if (kinds(Curve::Kind::Arc, Curve::Kind::Circle, Curve::Kind::Polygon))
                    add("Point at Center", command([](Document& d) { (void)commands::markCenters(d); }));
                add("Explode Curve", command(commands::explodeCurves));
                if (kinds(Curve::Kind::Arc, Curve::Kind::Circle))
                    add("Convert to Polygon", command(commands::convertToPolygons));
            }
        }
        if (edges.size() + faces.size() > (instances.empty() ? 1U : 0U) && !commands::isLocked(document))
            makeThem();
        if (faces.size() == 1 && instances.empty())
        {
            const Plane plane = editor_.document.activeTransform().plane(content.mesh.faces[*faces.begin()].plane);
            add("Align View", [this, plane] { editor_.lookAt(plane); });
            add("Align Axes", [this, plane] {
                editor_.tool().cancel();
                commands::setAxes(editor_.document, frameOn(plane.project(editor_.document.model().axes.t), plane.normal));
            });
        }
        if (!faces.empty())
        {
            add("Reverse Faces", command(commands::reverseFaces));
            if (faces.size() == 1)
                add("Orient Faces", command(commands::orientFaces));
        }
        if (!instances.empty() || selection.size() > 1)
        {
            std::vector<std::pair<std::string, std::function<void()>>> axes;
            for (const auto& [name, axis] : {std::pair{"Red Axis", 0}, {"Green Axis", 1}, {"Blue Axis", 2}})
                axes.emplace_back(name, [this, axis] {
                    editor_.tool().cancel();
                    commands::flip(editor_.document, axis, editor_.axes());
                });
            submenu("Flip Along", axes);
        }
        if (!faces.empty())
        {
            const auto side = pointed ? editor_.sideAt(editor_.mouse()) : std::nullopt;
            if (faces.size() == 1 && side && side->face == *faces.begin())
            {
                const FaceLook& look = content.mesh.faces[side->face].look;
                const Id material = side->back ? look.back : look.front;
                if (material != NONE)
                    separate();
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
                if (commands::isShared(document, material))
                    add("Make Unique Material", [this, material] {
                        editor_.tool().cancel();
                        if (const Id own = commands::makeUniqueMaterial(editor_.document, material); own != NONE)
                        {
                            editor_.choosePaint(own);
                            panel(PanelKind::Materials).show();
                            panel(PanelKind::Materials).showEditing();
                        }
                    });
            }
        }
        if (selection.size() == 1 && (selection.begin()->kind == Entity::Kind::Dimension || selection.begin()->kind == Entity::Kind::Note))
        {
            separate();
            add("Edit Text", [this, one = *selection.begin()] { editor_.writeAgain(one); });
        }
        // Several entries of which one is what is now.
        const auto choices = [&](const std::string& name, const std::vector<std::tuple<std::string, bool, std::function<void()>>>& items) {
            auto sub = std::make_shared<Menu>(name);
            for (const auto& [text, chosen, action] : items)
            {
                auto entry = std::make_shared<CheckMenuItem>(text);
                entry->setSelected(chosen);
                entry->setOnAction(action);
                sub->getItems().add(entry);
            }
            menu->getItems().add(sub);
        };
        if (const auto notes = document.selected(Entity::Kind::Note); !notes.empty() && notes.size() == selection.size() && std::ranges::none_of(notes, [&](Id n) { return content.notes[n].onScreen; }))
        {
            if (notes.size() > 1)
                separate();
            const Note first = content.notes[*notes.begin()];
            const auto ending = [&](const char* text, std::optional<Notation::End> end) {
                return std::tuple(std::string(text), first.end == end, std::function<void()>(command([end](Document& d) { commands::setEnds(d, end); })));
            };
            choices("Arrow", {ending("As in Model Info", std::nullopt), ending("None", Notation::End::None), ending("Slash", Notation::End::Slash), ending("Dot", Notation::End::Dot), ending("Closed Arrow", Notation::End::Arrow), ending("Open Arrow", Notation::End::OpenArrow)});
            const auto leading = [&](const char* text, Note::Leader leader) { return std::tuple(std::string(text), first.leader == leader, std::function<void()>([this, leader] { editor_.setLeader(leader); })); };
            choices("Leader", {leading("Fixed in the Model", Note::Leader::Fixed), leading("Beside, as Seen", Note::Leader::View), leading("Hidden", Note::Leader::None)});
        }
        if (const auto dimensions = document.selected(Entity::Kind::Dimension); !dimensions.empty() && dimensions.size() == selection.size() && std::ranges::all_of(dimensions, [&](Id n) { return content.dimensions[n].kind == Dimension::Kind::Linear; }))
        {
            if (dimensions.size() > 1)
                separate();
            const auto placed = [&](const char* text, Dimension::Where where) {
                return std::tuple(std::string(text), content.dimensions[*dimensions.begin()].where == where, std::function<void()>(command([dimensions, where](Document& d) {
                                      commands::change(d, "Text Position", [&](Model&) {
                                          for (const Id n : dimensions)
                                              d.active().dimensions[n].where = where;
                                      });
                                  })));
            };
            choices("Text Position", {placed("Outside, at the Start", Dimension::Where::Start), placed("In the Middle", Dimension::Where::Middle), placed("Outside, at the End", Dimension::Where::End)});
        }
        if (selection.size() == 1 && selection.begin()->kind == Entity::Kind::Dimension && content.dimensions[selection.begin()->id].kind != Dimension::Kind::Linear)
        {
            const Id id = selection.begin()->id;
            const auto as = [&](Dimension::Kind kind) {
                return command([id, kind](Document& d) {
                    commands::change(d, "Type of Dimension", [&](Model&) {
                        Dimension& one = d.active().dimensions[id];
                        const Vec3 center = one.center();
                        one.kind = kind;
                        one.a = kind == Dimension::Kind::Diameter ? center * 2.0 - one.b : center;
                    });
                });
            };
            submenu("Type", {{"Radius", as(Dimension::Kind::Radius)}, {"Diameter", as(Dimension::Kind::Diameter)}});
        }
        const bool onlyPictures = edges.empty() && faces.empty() && !instances.empty() && std::ranges::all_of(instances, [&](Id i) { return document.model().definition(content.instances[i].definition).isPicture; });
        if (canIntersect() && !onlyPictures)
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
        if (pointed && selection.empty() && editor_.isOnAxes(editor_.mouse()))
        {
            separate();
            add("Place Axes", [this] { editor_.use(ToolKind::Axes); });
            if (document.path().empty() && !document.model().axes.isIdentity())
                add("Reset Axes", command([](Document& d) { commands::setAxes(d, {}); }));
            add("Align View", [this] { editor_.look(StandardView::Top); });
            add("Hide Axes", [this] { changeStyle("Axes", [](Style& style) { style.showAxes = false; }); });
        }
        if (edges.size() + faces.size() > 1 || (!instances.empty() && !onlyPictures))
            add("Soften Edges...", [this] { panel(PanelKind::SoftenEdges).show(); });
        if (!sections.empty())
        {
            separate();
            const Id first = *sections.begin();
            const bool active = content.sections[first].active;
            add("Reverse", command(commands::reverseSections));
            auto cuts = std::make_shared<CheckMenuItem>("Active Cut");
            cuts->setSelected(active);
            cuts->setOnAction([run = command([first, active](Document& d) { commands::activateSection(d, active ? NONE : first); })](auto&) { run(); });
            menu->getItems().add(cuts);
            if (sections.size() == 1)
            {
                add("Align View", [this, plane = document.activeTransform().plane(content.sections[first].plane)] { editor_.lookAt(plane, true); });
                add("Create Group from Slice", [this, first] {
                    editor_.tool().cancel();
                    if (commands::groupFromSlice(editor_.document, first) == NONE)
                        editor_.tell("The section plane cuts nothing.");
                });
            }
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

    void MainWindow::fillSelectionMenu()
    {
        const Document& document = editor_.document;
        const std::pair now{document.revision(), document.selectionRevision()};
        if (now == selectionShown_)
            return;
        selectionShown_ = now;
        const Selection& selection = document.selection();
        std::string name = "No Selection";
        if (selection.size() > 1)
            name = std::to_string(selection.size()) + " Entities";
        else if (selection.size() == 1)
            switch (const Entity one = *selection.begin(); one.kind)
            {
            case Entity::Kind::Edge: name = "Edge"; break;
            case Entity::Kind::Face: name = "Face"; break;
            case Entity::Kind::Instance: name = document.model().definition(document.activeContent().instances[one.id].definition).kind == Definition::Kind::Group ? "Group" : "Component"; break;
            case Entity::Kind::Guide: name = "Guide"; break;
            case Entity::Kind::Note: name = "Text"; break;
            case Entity::Kind::Dimension: name = "Dimension"; break;
            case Entity::Kind::Section: name = "Section Plane"; break;
            }
        selectionMenu_->setText(name);
        selectionMenu_->setDisable(selection.empty());
        selectionMenu_->getItems().clear();
        if (selection.empty() || document.isRunning())
            return;
        const auto menu = buildContextMenu(false);
        std::vector<std::shared_ptr<MenuItem>> items;
        for (const auto& one : menu->getItems())
            items.push_back(one);
        menu->getItems().clear();
        selectionMenu_->getItems().addAll(items);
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

    namespace
    {
        /// Under which names the panels are known among the settings, in the order of PanelKind.
        constexpr std::array PANELS{"Entity Info", "Materials", "Components", "Layers", "Outliner", "Scenes", "Styles", "Shadows", "Fog", "Soften Edges", "Model Info", "Match Photo", "Instructor"};
        static_assert(PANELS.size() == static_cast<std::size_t>(PanelKind::Instructor) + 1);
    }

    void MainWindow::restorePanels()
    {
        // "Layers 900 90 shown;Scenes 20 300 hidden"
        std::istringstream all(settings::get("panels"));
        for (std::string one; std::getline(all, one, ';');)
            for (std::size_t i = 0; i < PANELS.size(); ++i)
                if (const std::string name = std::string(PANELS[i]) + " "; one.starts_with(name))
                {
                    std::istringstream rest(one.substr(name.size()));
                    Vec2 at;
                    std::string how;
                    if (!(rest >> at.x >> at.y >> how))
                        continue;
                    Panel& it = panel(static_cast<PanelKind>(i));
                    it.setPlace(at);
                    if (how == "shown")
                        it.show();
                }
        update();
    }

    void MainWindow::rememberPanels()
    {
        const Surroundings& around = editor_.surroundings;
        settings::set("fade rest", std::to_string(std::lround(around.fadeRest * 100)));
        settings::set("fade similar", std::to_string(std::lround(around.fadeSimilar * 100)));
        settings::set("component axes", around.componentAxes ? "on" : "");
        std::string all;
        for (const auto& [kind, one] : panels_)
            if (const auto at = one->place())
                all += (all.empty() ? "" : ";") + std::string(PANELS[static_cast<std::size_t>(kind)]) + " " + std::to_string(std::lround(at->x)) + " " + std::to_string(std::lround(at->y)) + (one->isShown() ? " shown" : " hidden");
        if (all != settings::get("panels"))
            settings::set("panels", all);
    }

    void MainWindow::makeComponent()
    {
        editor_.tool().cancel();
        if (editor_.document.selection().empty())
            return;
        if (commands::isLocked(editor_.document))
        {
            showStatus("What is locked cannot become a part of something: Edit > Unlock.");
            return;
        }
        makeComponent(commands::suggestComponent(editor_.document));
    }

    void MainWindow::makeComponent(commands::NewComponent wanted)
    {
        const auto check = [](const char* text, bool value) {
            auto box = std::make_shared<CheckBox>(text);
            box->setMinWidth(Region::USE_PREF_SIZE);
            box->setSelected(value);
            return box;
        };
        auto name = std::make_shared<TextField>(wanted.name), description = std::make_shared<TextField>(wanted.description);
        name->setPrefColumnCount(24);
        auto glue = std::make_shared<ComboBox<std::string>>();
        for (const auto& one : GLUE_NAMES)
            glue->getItems().add(one);
        glue->getSelectionModel()->select(static_cast<int>(wanted.glue));
        auto cuts = check("Cut an opening into the face", wanted.cutsOpening), faces = check("Always face the camera", wanted.facesCamera);
        auto shadows = check("Its shadow faces the sun", wanted.facesCamera && wanted.shadowsFaceSun), replaces = check("Put it in the place of what is selected", wanted.replaces);
        const auto read = [=, axes = wanted.axes] {
            commands::NewComponent now;
            now.name = name->getText();
            now.description = description->getText();
            now.glue = static_cast<Definition::Glue>(std::max(0, glue->getSelectionModel()->getSelectedIndex()));
            now.cutsOpening = cuts->isSelected();
            now.facesCamera = now.glue == Definition::Glue::None && faces->isSelected();
            now.shadowsFaceSun = !faces->isSelected() || shadows->isSelected();
            now.replaces = replaces->isSelected();
            now.axes = axes;
            return now;
        };
        const auto show = [this, read, cuts, faces, shadows, glue] {
            const bool glues = glue->getSelectionModel()->getSelectedIndex() > 0;
            cuts->setDisable(!glues);
            faces->setDisable(glues);
            shadows->setDisable(glues || !faces->isSelected());
            editor_.shownAxes = commands::axesOfNew(editor_.document, read());
            editor_.changed();
        };
        show();
        faces->setOnAction([shadows, show, all = faces.get()] {
            shadows->setSelected(all->isSelected());
            show();
        });
        glue->setOnAction([show] { show(); });

        Alert alert(Alert::AlertType::NONE, "", ButtonType::OK, ButtonType::CANCEL);
        bool places = false;
        auto axes = std::make_shared<Button>("Set Axes...");
        axes->setMinWidth(Region::USE_PREF_SIZE);
        axes->setOnAction([&alert, &places] {
            places = true;
            alert.setResult(ButtonType::CANCEL);
            alert.close();
        });
        auto alignment = std::make_shared<HBox>(8);
        alignment->getChildren().addAll(glue, axes);
        auto box = std::make_shared<VBox>(6);
        box->getChildren().addAll(std::make_shared<Label>("Name"), name, std::make_shared<Label>("Description"), description, std::make_shared<Label>("Glue to"), alignment, cuts, faces, shadows, std::make_shared<Separator>(), replaces);
        alert.initOwner(&stage_);
        alert.setTitle("Make Component");
        // Beside the model rather than over it: its axes are shown there.
        alert.setX(stage_.getX() + std::max(0.0, stage_.getWidth() - 390));
        alert.setY(stage_.getY() + 90);
        alert.setHeaderText("");
        alert.setGraphic(nullptr);
        alert.getDialogPane()->setContent(box);
        application::Platform::runLater([name] {
            name->requestFocus();
            name->selectAll();
        });
        const bool agreed = alert.showAndWait() == ButtonType::OK && !places;
        faces->setOnAction({}); // they hold one another
        glue->setOnAction({});
        const Transform shown = editor_.shownAxes.value_or(Transform{});
        editor_.shownAxes.reset();
        viewport_->requestFocus();
        if (places)
            editor_.use(std::make_unique<AxesTool>(editor_, shown, [this, now = read()](const std::optional<Transform>& at) {
                            application::Platform::runLater([this, now, at]() mutable {
                                if (editor_.document.selection().empty())
                                    return;
                                now.axes = at ? at : now.axes;
                                makeComponent(std::move(now));
                            });
                        }),
                        ToolKind::Axes);
        else if (agreed)
        {
            const commands::NewComponent now = read();
            (void)commands::makeComponent(editor_.document, now);
            if (!now.replaces)
                showStatus("The component is in the window Components, under In Model.");
        }
        editor_.changed();
    }

    void MainWindow::showArea(const std::string& of, double area)
    {
        Alert alert(Alert::AlertType::INFORMATION, of + ": " + formatArea(area, editor_.units()));
        alert.initOwner(&stage_);
        alert.setTitle("Area");
        alert.setHeaderText("");
        (void)alert.showAndWait();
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
                tab->setOnContextMenuRequested([this, i, at = tab.get()](ContextMenuEvent& event) {
                    context_ = sceneMenu(i);
                    context_->show(*at, event.getScreenX(), event.getScreenY());
                    event.consume();
                });
                tabButtons_.push_back(tab);
                tabs_->getItems().add(tab);
            }
        }
        const bool shown = !scenes.empty() && settings::get("scene tabs") != "off";
        tabs_->setVisible(shown);
        tabs_->setManaged(shown);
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
        unseen_ = !to.picture;
        commands::show(editor_.document, to);
        if (to.keepsCamera)
            editor_.flyTo(to.camera, editor_.document.model().sceneSeconds);
        if (unseen_)
            clock_->begin();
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
        commands::change(editor_.document, "Add Scene", [&](Model& m) {
            m.scenes.push_back(std::move(scene));
            commands::keepHidden(m, m.scenes.size() - 1);
        });
        pictureScenes({scene_});
        update();
    }

    void MainWindow::addPhoto()
    {
        editor_.tool().cancel();
        if (const auto chosen = choosePicture(panelContext_))
            addPhoto(chosen->first, chosen->second);
    }

    void MainWindow::addPhoto(const std::string& name, const Bytes& photo)
    {
        try
        {
            scene_ = commands::addPhoto(editor_.document, name, photo, commands::sceneOf(editor_.document, editor_.camera(), ""));
        }
        catch (const std::exception& error)
        {
            showError("The photo cannot be used.", error.what());
            return;
        }
        panel(PanelKind::MatchPhoto).show();
        editor_.matchPhoto(scene_, true);
        update();
    }

    void MainWindow::pictureScenes(const std::set<std::size_t>& scenes)
    {
        std::map<std::size_t, std::string> names;
        for (const std::size_t i : scenes)
            names[i] = editor_.document.model().scenes[i].name;
        viewport_->take({128, 96, false, true, std::nullopt}, [this, names](const sketch::Image& image, const std::string& reason) {
            if (!reason.empty() || editor_.document.isRunning())
                return; // they do without
            const auto picture = std::make_shared<const Bytes>(encodePng(image));
            editor_.document.adjust([&](Model& m) {
                for (const auto& [i, name] : names)
                    if (i < m.scenes.size() && m.scenes[i].name == name)
                        m.scenes[i].picture = picture;
            });
            update();
        });
    }

    void MainWindow::removeScenes(const std::set<std::size_t>& scenes)
    {
        if (scenes.empty() || *scenes.rbegin() >= editor_.document.model().scenes.size())
            return;
        editor_.tool().cancel();
        commands::removeScenes(editor_.document, scenes);
        if (scene_ != NO_SCENE)
            scene_ = scenes.contains(scene_) ? NO_SCENE : scene_ - static_cast<std::size_t>(std::ranges::distance(scenes.begin(), scenes.lower_bound(scene_)));
        update();
    }

    void MainWindow::moveScene(std::size_t scene, bool later)
    {
        editor_.tool().cancel();
        const std::size_t to = commands::moveScene(editor_.document, scene, later);
        if (scene_ == scene || scene_ == to)
            scene_ = scene_ == scene ? to : scene;
        update();
    }

    std::shared_ptr<ContextMenu> MainWindow::sceneMenu(std::size_t scene)
    {
        auto menu = std::make_shared<ContextMenu>();
        const auto add = [&](const std::string& text, std::function<void()> action, bool enabled = true) {
            auto entry = item(text, "", std::move(action));
            entry->setDisable(!enabled);
            menu->getItems().add(entry);
        };
        const std::size_t count = editor_.document.model().scenes.size();
        add("Move Left", [this, scene] { moveScene(scene, false); }, scene > 0);
        add("Move Right", [this, scene] { moveScene(scene, true); }, scene + 1 < count);
        menu->getItems().add(line());
        add("Add Scene", [this] { addScene(); });
        add("Update Scene", [this, scene] { updateScenes({scene}); });
        add("Delete Scene", [this, scene] { removeScenes({scene}); });
        menu->getItems().add(line());
        add(playing_ ? "Stop" : "Play", [this] { play(!playing_); }, playing_ || count > 1);
        add("Scenes...", [this] { panel(PanelKind::Scenes).show(); });
        return menu;
    }

    void MainWindow::updateScenes(const std::set<std::size_t>& scenes)
    {
        const auto& all = editor_.document.model().scenes;
        if (scenes.empty() || *scenes.rbegin() >= all.size())
            return;
        editor_.tool().cancel();
        commands::SceneParts parts;
        if (scenes.size() > 1)
        {
            // All of them would become alike if they took over everything, so it is asked for.
            const auto wanted = dialogs::askSceneParts(stage_, scenes.size());
            if (!wanted || *scenes.rbegin() >= all.size())
                return;
            parts = *wanted;
        }
        commands::updateScenes(editor_.document, scenes, editor_.camera(), parts);
        if (parts.camera)
            pictureScenes(scenes);
        showStatus(scenes.size() == 1 ? "\"" + all[*scenes.begin()].name + "\" now shows this view." : std::to_string(scenes.size()) + " scenes were updated.");
        update();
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
        // What many programs on Windows understand, too.
        if (code == KeyCode::BACK_SPACE && event.isAltDown() && !event.isShortcutDown())
        {
            event.consume();
            editor_.undo();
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
            if (event.isShiftDown())
                editor_.cutSelection();
            else
                editor_.deleteSelection();
        }
        else if (code == KeyCode::LEFT || code == KeyCode::RIGHT || code == KeyCode::UP || code == KeyCode::DOWN)
        {
            // Never to the buttons, which would take the focus.
            event.consume();
            (void)editor_.key(code == KeyCode::LEFT ? Key::Left : code == KeyCode::RIGHT ? Key::Right : code == KeyCode::UP ? Key::Up : Key::Down, true, modifiers);
        }
        else if (typed_.empty() && code == KeyCode::Z && event.isShiftDown())
        {
            event.consume();
            editor_.zoomExtents();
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

    void MainWindow::updateEntries(bool onlyOfView)
    {
        for (const auto& [item, enabled, checked, ofView] : entries_)
        {
            if (onlyOfView && !ofView)
                continue;
            if (enabled)
                item->setDisable(!enabled());
            if (checked)
                static_cast<CheckMenuItem&>(*item).setSelected(checked());
        }
    }

    void MainWindow::update()
    {
        if (updating_ || !viewport_)
            return;
        updating_ = true;
        updateEntries(false);
        for (const auto& [button, enabled] : buttons_)
            button->setDisable(!enabled());
        for (const auto& [kind, buttons] : toolButtons_)
            for (const auto& button : buttons)
                button->setSelected(kind == editor_.toolKind());
        const std::string undo = editor_.document.undoName(), redo = editor_.document.redoName();
        fillPhotos();
        undoItem_->setText(undo.empty() ? "Undo" : "Undo " + undo);
        redoItem_->setText(redo.empty() ? "Redo" : "Redo " + redo);
        viewport_->refresh();
        updateMeasure();
        updateTitle();
        showTabs();
        showLayers();
        fillSelectionMenu();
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
        status_->setText(!explained_.empty() ? explained_ : message_.empty() ? status : message_);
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
        {
            dropSafe();
            return true;
        }
        const ButtonType yes("Save", ButtonBar::ButtonData::YES), no("Don't Save", ButtonBar::ButtonData::NO);
        Alert alert(Alert::AlertType::CONFIRMATION, "Otherwise they are lost.", yes, no, ButtonType::CANCEL);
        alert.initOwner(&stage_);
        alert.setTitle(APP_NAME);
        alert.setHeaderText("Save the changes to \"" + (path_.empty() ? std::string("Untitled") : utf8(path_.filename())) + "\"?");
        const auto answer = alert.showAndWait();
        if (answer == yes)
            return save();
        if (answer == no)
            dropSafe();
        return answer == no;
    }

    /// Nothing of the last model may go on in the next one.
    void MainWindow::reset()
    {
        playing_ = false;
        scene_ = NO_SCENE;
        editor_.paint = NONE;
        editor_.surroundings.hideRest = editor_.surroundings.hideSimilar = false;
        hiddenLast_ = {NONE, {}};
        editor_.use(ToolKind::Select);
    }

    void MainWindow::begin()
    {
        if (beginWithTemplate())
            return;
        const bool empty = settings::get("start") == "empty";
        Model model = empty ? Model() : library::startModel();
        const std::string unit = settings::get("units");
        for (const auto length : {Units::Length::Millimeters, Units::Length::Centimeters, Units::Length::Meters, Units::Length::Inches, Units::Length::Feet, Units::Length::FeetAndInches})
            if (unit == nameOf(length))
                model.units = usualUnits(length);
        model.units.lengthStep = precisionOf(model.units);
        Camera camera;
        if (!empty)
        {
            // Low enough to see the horizon.
            camera.eye = {6700, -6100, 2700};
            camera.target = {800, 800, 1000};
        }
        editor_.document.replace(std::move(model));
        editor_.setCamera(camera);
    }

    void MainWindow::newModel()
    {
        if (!mayClose())
            return;
        path_.clear();
        reset();
        begin();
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
            if (contents.damaged > 0)
                showError("\"" + utf8(path.filename()) + "\" is damaged.", "Faces and edges that could not be used and are missing: " + std::to_string(contents.damaged) + ". The file itself is as it was until you save.");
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
            file::save(path, contents, settings::get("backup", "on") == "on");
        }
        catch (const std::exception& error)
        {
            showError("\"" + utf8(path.filename()) + "\" cannot be saved.", error.what());
            return false;
        }
        path_ = std::filesystem::absolute(path);
        editor_.document.markSaved();
        dropSafe();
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

    void MainWindow::fillPhotos()
    {
        std::vector<std::pair<std::size_t, std::string>> photos;
        const auto& scenes = editor_.document.model().scenes;
        for (std::size_t i = 0; i < scenes.size(); ++i)
            if (scenes[i].photo)
                photos.emplace_back(i, scenes[i].name);
        if (photos == photos_)
            return;
        photos_ = photos;
        photosMenu_->getItems().clear();
        for (const auto& [scene, name] : photos_)
        {
            auto entry = std::make_shared<MenuItem>(name);
            entry->setMnemonicParsing(false);
            entry->setOnAction([this, scene] {
                scene_ = scene;
                editor_.matchPhoto(scene);
                update();
            });
            photosMenu_->getItems().add(entry);
        }
        photosMenu_->setDisable(photos_.empty());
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
