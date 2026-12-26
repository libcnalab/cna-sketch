// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <map>

#include "CNAUI/animation/AnimationTimer.hpp"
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
        [[nodiscard]] bool mayClose();

    private:
        class Clock;
        struct Entry
        {
            std::shared_ptr<MenuItem> item;
            std::function<bool()> enabled;
            std::function<bool()> checked;
        };
        [[nodiscard]] std::shared_ptr<MenuBar> buildMenu();
        [[nodiscard]] std::shared_ptr<Node> buildTools();
        [[nodiscard]] std::shared_ptr<Node> buildTopBar();
        [[nodiscard]] std::shared_ptr<Node> buildStatus();
        std::shared_ptr<MenuItem> panelItem(PanelKind kind, const std::string& text, const char* keys = "");
        Panel& panel(PanelKind kind);
        std::shared_ptr<MenuItem> item(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> enabled = {});
        std::shared_ptr<MenuItem> check(const std::string& text, const char* keys, std::function<void()> action, std::function<bool()> checked, std::function<bool()> enabled = {});
        std::shared_ptr<MenuItem> toolItem(ToolKind kind, const char* keys);
        std::shared_ptr<ToggleButton> toolButton(ToolKind kind, const char* keys);
        std::shared_ptr<Button> button(Icon icon, const std::string& tip, std::function<void()> action, std::function<bool()> enabled = {});
        [[nodiscard]] std::shared_ptr<ContextMenu> buildContextMenu();

        void keyPressed(KeyEvent& event);
        void releaseKeys();
        void keyReleased(KeyEvent& event);
        void keyTyped(KeyEvent& event);
        void enterTyped();

        void update();
        void updateTitle();
        void updateMeasure();
        void showStatus(const std::string& message);
        void showAbout();
        void showError(const std::string& header, const std::string& text);
        /// Changes the way the model is shown as one step that can be undone.
        void changeStyle(const std::string& name, const std::function<void(Style&)>& change);

        void makeComponent();
        [[nodiscard]] bool canIntersect() const;
        void intersectFaces(commands::With with);
        void askFieldOfView();
        void reset();

        /// @name Scenes
        /// @{
        void showTabs();
        void goToScene(std::size_t scene);
        void addScene();
        void updateScene(std::size_t scene);
        void play(bool on);
        /// Goes to the next scene when it is time. @return whether the animation goes on
        bool animate(double seconds);
        /// @}

        void newModel();
        void openModel();
        bool save();
        bool saveAs();
        bool saveTo(const std::filesystem::path& path);
        void takeRecent(const std::filesystem::path& path);
        void fillRecent();

        stage::Stage& stage_;
        Editor editor_;
        std::shared_ptr<BorderPane> root_;
        std::shared_ptr<Viewport> viewport_;
        std::unique_ptr<Exports> exports_;
        std::shared_ptr<Label> status_, measureLabel_, measure_;
        std::shared_ptr<Menu> recent_;
        std::vector<Entry> entries_;
        std::vector<std::pair<std::shared_ptr<Button>, std::function<bool()>>> buttons_;
        std::map<ToolKind, std::vector<std::shared_ptr<ToggleButton>>> toolButtons_;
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
        Context panelContext_;
        std::map<PanelKind, std::unique_ptr<Panel>> panels_;
        std::shared_ptr<Clock> clock_;
        std::filesystem::path path_;
        std::vector<std::filesystem::path> recentPaths_;
        std::string typed_;       ///< for the measurement box, not yet entered
        std::string message_;     ///< stands in the status line until the tool has something new to say
        std::string lastStatus_;
        ToolKind lastTool_ = ToolKind::Select;
        bool shift_ = false, ctrl_ = false, alt_ = false, updating_ = false;
    };
}
