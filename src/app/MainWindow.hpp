// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <thread>

#include "CNAUI/animation/AnimationTimer.hpp"
#include "CNAUI/scene/control/ComboBox.hpp"
#include "app/Shortcuts.hpp"
#include "app/Exports.hpp"
#include "app/Icons.hpp"
#include "app/Panel.hpp"
#include "app/Viewport.hpp"
#include "core/Solids.hpp"

namespace sketch::app
{
    /// Everything in the window: menus, tools, the view, and the line at the bottom with the measurements.
    class MainWindow
    {
    public:
        explicit MainWindow(stage::Stage& stage);
        ~MainWindow();
        [[nodiscard]] std::shared_ptr<Parent> root() const { return root_; }
        /// To be called with the scene in which the root is.
        void installKeys(scene::Scene& scene);
        void open(const std::filesystem::path& path);
        /// Asks what to do with changes that are not saved. False if the user wants to stay.
        /// Shows the windows beside the model that were open the last time, where they were; and remembers them for the next time.
        void restorePanels();
        void rememberPanels();
        [[nodiscard]] bool mayClose();
        /// What a program has left that has not ended properly. @return whether the user has taken it
        bool offerRecovered();

    private:
        class Clock;
        struct Entry
        {
            std::shared_ptr<MenuItem> item;
            std::function<bool()> enabled;
            std::function<bool()> checked;
            bool ofView = false; ///< depends on where the model is seen from
        };
        [[nodiscard]] std::shared_ptr<MenuBar> buildMenu();
        /// The buttons of the tools say which keys do the same.
        void showShortcuts();
        /// @name Toolbars
        /// @{
        void buildBars();
        [[nodiscard]] std::shared_ptr<Node> buildLargeSet();
        [[nodiscard]] std::shared_ptr<Node> componentButton();
        [[nodiscard]] std::shared_ptr<Node> textButton();
        [[nodiscard]] std::shared_ptr<Node> extentsButton();
        [[nodiscard]] std::shared_ptr<Menu> barsMenu();
        enum class Dock { Top, Left, Right };
        struct Bar
        {
            std::string name;
            std::vector<std::shared_ptr<Node>> items; ///< an empty one is a line between two groups
            std::shared_ptr<Pane> box;
            Dock dock = Dock::Top;
            double rank = 0; ///< orders the bars of one dock
            bool isColumn = false; ///< stands at the left or right only
            bool isShown = false;
        };
        /// Puts every bar where it belongs.
        void arrangeBars();
        [[nodiscard]] std::shared_ptr<Pane> dockOf(Dock dock) const { return dock == Dock::Top ? topDock_ : dock == Dock::Left ? leftDock_ : rightDock_; }
        /// What is dragged at the handle of a bar.
        [[nodiscard]] std::shared_ptr<Node> handleOf(std::size_t bar, bool upright);
        void dragBar(std::size_t bar, double sceneX, double sceneY);
        void dropBar(std::size_t bar);
        void keepBars() const;
        void showLayers();
        /// @}
        [[nodiscard]] std::shared_ptr<Node> buildStatus();
        std::shared_ptr<MenuItem> panelItem(PanelKind kind, const std::string& text, const char* keys = "");
        Panel& panel(PanelKind kind);
        std::shared_ptr<MenuItem> item(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> enabled = {});
        std::shared_ptr<MenuItem> check(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> checked, std::function<bool()> enabled = {});
        std::shared_ptr<MenuItem> toolItem(ToolKind kind, const char* keys);
        std::shared_ptr<ToggleButton> toolButton(ToolKind kind, const char* keys);
        std::shared_ptr<Button> button(Icon icon, const std::string& tip, std::function<void()> action, std::function<bool()> enabled = {});
        /// What can be done with the selection. @param pointed whether it is for what is under the mouse, which is selected then
        [[nodiscard]] std::shared_ptr<ContextMenu> buildContextMenu(bool pointed);
        void explainMenus();
        void fillSelectionMenu();

        void keyPressed(KeyEvent& event);
        void releaseKeys();
        void keyReleased(KeyEvent& event);
        void keyTyped(KeyEvent& event);
        void enterTyped();

        void update();
        /// The marks of the menus, and what can be chosen there. @param onlyOfView those that depend on the camera, after every movement
        void updateEntries(bool onlyOfView);
        void updateTitle();
        void updateMeasure();
        void showStatus(const std::string& message);
        void showAbout();
        void showError(const std::string& header, const std::string& text);
        /// Changes the way the model is shown as one step that can be undone.
        void changeStyle(const std::string& name, const std::function<void(Style&)>& change);

        void makeComponent();
        /// Every one of its kind gets what is in a file.
        void reloadComponent(Id definition);
        void exportPicture(Id material);
        void reloadPicture(Id material);
        void saveComponent(Id definition);
        void makeComponent(commands::NewComponent wanted);
        void hide();
        void unhideLast();
        void unlockAll();
        void groundFromContours();
        /// Asks for a text and puts its letters into the hand of the user.
        void placeText();
        void askPreferences();
        /// Does what the settings say.
        void applyPreferences();
        [[nodiscard]] static std::vector<std::string> unitNames();
        /// With what new drawings can begin, and which of it is chosen.
        [[nodiscard]] static std::pair<std::vector<std::string>, int> beginnings();
        static void keepBeginning(const std::vector<std::string>& starts, int chosen);
        void resetWorkspace();
        void resetBars();
        /// Keeps a copy of what is not saved, if it is time for it.
        void keepSafe();
        /// It is saved, or not wanted.
        void dropSafe();
        /// Brings a file of another program, or another model, into this one.
        void import();
        [[nodiscard]] bool canIntersect() const;
        void intersectFaces(commands::With with);
        void askFieldOfView();
        void showArea(const std::string& of, double area);
        void reset();

        /// @name Scenes
        /// @{
        void showTabs();
        void goToScene(std::size_t scene);
        void addScene();
        /// Asks for a photograph and matches a new scene to it.
        void addPhoto();
        void addPhoto(const std::string& name, const Bytes& photo);
        /// Takes over what is seen now; of several scenes the user says what.
        void updateScenes(const std::set<std::size_t>& scenes);
        void removeScenes(const std::set<std::size_t>& scenes);
        void moveScene(std::size_t scene, bool later);
        /// What can be done with the scene of a tab.
        [[nodiscard]] std::shared_ptr<ContextMenu> sceneMenu(std::size_t scene);
        /// Takes a small picture of the view for the list of scenes.
        void pictureScenes(const std::set<std::size_t>& scenes);
        void play(bool on);
        /// Goes to the next scene when it is time. @return whether the animation goes on
        bool animate(double seconds);
        /// @}

        /// A drawing as the user wants it to begin.
        void begin();
        void newModel();
        void openModel();
        bool save();
        bool saveAs();
        void saveCopy();
        void saveTemplate();
        /// False where the user has chosen none, or it cannot be read.
        bool beginWithTemplate();
        void revert();
        bool saveTo(const std::filesystem::path& path);
        void takeRecent(const std::filesystem::path& path);
        void fillRecent();
        void fillPhotos();

        stage::Stage& stage_;
        Editor editor_;
        std::shared_ptr<BorderPane> root_;
        std::shared_ptr<Viewport> viewport_;
        std::unique_ptr<Exports> exports_;
        std::shared_ptr<VBox> top_;
        std::vector<Bar> bars_; ///< in the order of the menu
        std::shared_ptr<Pane> topDock_, leftDock_, rightDock_;
        std::shared_ptr<Region> mark_; ///< where the bar will be that is dragged
        std::optional<std::pair<Dock, double>> target_;
        std::shared_ptr<ComboBox<std::string>> layerBox_;
        std::vector<std::string> layerNames_;
        std::vector<Id> layerIds_;
        std::shared_ptr<Menu> selectionMenu_, photosMenu_;
        std::vector<std::pair<std::size_t, std::string>> photos_; ///< in the menu
        std::pair<std::uint64_t, std::uint64_t> selectionShown_{};
        std::pair<Id, Selection> hiddenLast_{NONE, {}}; ///< in which definition
        std::shared_ptr<Label> status_, measureLabel_, measure_;
        std::shared_ptr<Menu> recent_;
        std::vector<Entry> entries_;
        bool ofView_ = false; ///< of the entries that are being made
        std::vector<Shortcut> shortcuts_;
        std::vector<std::pair<std::shared_ptr<Button>, std::function<bool()>>> buttons_;
        std::map<ToolKind, std::vector<std::shared_ptr<ToggleButton>>> toolButtons_;
        std::vector<std::function<void()>> icons_; ///< draw those of the buttons again, in their present size
        double iconSize_ = 24;
        std::shared_ptr<MenuItem> undoItem_, redoItem_;
        std::vector<util::ScopedSubscription> keys_;
        std::shared_ptr<ContextMenu> context_;
        std::shared_ptr<ToolBar> tabs_;
        std::string tabsState_;
        std::vector<std::shared_ptr<ToggleButton>> tabButtons_;
        std::size_t scene_ = NO_SCENE;
        static constexpr std::size_t NO_SCENE = static_cast<std::size_t>(-1);
        bool playing_ = false;
        double waited_ = 0;
        bool unseen_ = false; ///< the scene that is shown has no picture yet
        Context panelContext_;
        std::map<PanelKind, std::unique_ptr<Panel>> panels_;
        std::shared_ptr<Clock> clock_;
        std::shared_ptr<Clock> menuWatch_; ///< runs while a menu is open
        util::ScopedSubscription menusOpened_;
        std::shared_ptr<MenuBar> menuBar_;
        std::filesystem::path path_;
        std::vector<std::filesystem::path> recentPaths_;
        std::string typed_;       ///< for the measurement box, not yet entered
        std::string explained_;   ///< what the entry of a menu under the mouse does; stands there before anything else
        std::string message_;     ///< stands in the status line until the tool has something new to say
        std::string lastStatus_;
        ToolKind lastTool_ = ToolKind::Select;
        bool matching_ = false; ///< whether a scene was being matched to a photograph
        bool shift_ = false, ctrl_ = false, alt_ = false, updating_ = false;
        std::uint64_t keptRevision_ = 0;
        std::chrono::steady_clock::time_point keptAt_ = std::chrono::steady_clock::now();
        std::jthread keeping_;   ///< writes the copy
        std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
        std::jthread reminding_; ///< asks for it from time to time; the last one, so that it ends first
    };
}
