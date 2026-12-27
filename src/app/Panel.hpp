// SPDX-License-Identifier: MIT
#pragma once

#include <map>

#include "app/Icons.hpp"
#include "app/Ui.hpp"
#include "tools/Editor.hpp"

namespace sketch::app
{
    /// What the panels and the main window need of each other.
    struct Context
    {
        stage::Stage& stage;
        Editor& editor;
        std::function<void(const std::string& header, const std::string& text)> showError;
        std::function<void(std::size_t scene)> goToScene;
        std::function<void()> addScene;
        std::function<void(const std::set<std::size_t>& scenes)> updateScenes;
        /// Takes the small picture of a scene anew.
        std::function<void(const std::set<std::size_t>& scenes)> pictureScenes;
        /// Finds out which colour the view shows at a pixel.
        std::function<void(Vec2 pixel, std::function<void(Color)>)> colorAt;
        /// The model as a picture, for a component or a thumbnail; may be empty.
        std::function<Bytes()> thumbnail;
        /// The file of the model; empty before it has been saved.
        std::function<std::filesystem::path()> file;
        /// Shows the menu for what is selected, at a place on the screen.
        std::function<void(Node& at, double x, double y)> showMenu;
        /// Asks for a photograph and matches a new scene to it.
        std::function<void()> newPhoto;
        struct Taken
        {
            Vec2 at, size;
        };
        /// Where the panels are that are shown now, see Panel::place().
        std::function<std::vector<Taken>()> placesTaken;
        std::function<void(const std::set<std::size_t>& scenes)> removeScenes;
        std::function<void(std::size_t scene, bool later)> moveScene;
        /// The one that was shown last; beyond the last one if there is none.
        std::function<std::size_t()> currentScene;
    };

    /// A small window beside the model that shows a part of it. It is built anew when that part has changed from elsewhere.
    class Panel
    {
    public:
        Panel(Context& context, std::string title, double width, double height);
        virtual ~Panel();
        Panel(const Panel&) = delete;
        Panel& operator=(const Panel&) = delete;
        [[nodiscard]] const std::string& title() const { return title_; }
        [[nodiscard]] bool isShown() const;
        void show();
        void hide();
        /// Where it is, from the corner of the main window; none if it was never shown.
        [[nodiscard]] std::optional<Vec2> place() const;
        [[nodiscard]] Vec2 size() const { return {width_, height_}; }
        /// Where it is to be shown first.
        void setPlace(Vec2 place) { first_ = place; }
        /// The next time it is shown where it is shown at first.
        void forgetPlace();
        /// The model, the selection or the tool may have changed.
        void refresh();
        /// Turns to where what is chosen is changed, if the panel has such a page.
        virtual void showEditing() {}
        /// Turns to the settings of the animation, if the panel has them.
        virtual void showAnimation() {}

    protected:
        /// Shown at the left of the view at first, away from the others.
        [[nodiscard]] virtual bool isLeft() const { return false; }
        /// Everything that the content depends on; another text means other content.
        [[nodiscard]] virtual std::string state() const = 0;
        [[nodiscard]] virtual std::shared_ptr<Node> build() = 0;
        /// Runs a change that a control of this panel has made. The control shows it already, so nothing is built anew.
        void own(const std::function<void()>& change);
        /// The same for something after which the panel has to look different.
        void run(const std::function<void()>& change);
        /// Changes the model while a control is being dragged: all of it is one step, which ends when the button is let go.
        void live(const std::string& name, const std::function<void(Model&)>& change);
        /// Called after each part of such a change; the panel is not built anew until it has ended.
        virtual void changedLive() {}
        /// The user has closed the panel.
        virtual void hidden() {}
        /// Content that is longer than the panel. It stays where the user has scrolled it to when it is built anew.
        [[nodiscard]] std::shared_ptr<Node> scrolled(const std::string& key, const std::shared_ptr<Node>& content);
        /// Builds the panel anew soon, whatever has changed.
        void rebuildLater();
        [[nodiscard]] stage::Stage* window() const { return stage_.get(); }
        [[nodiscard]] Document& document() const { return context_.editor.document; }
        [[nodiscard]] const Model& model() const { return context_.editor.document.model(); }

        /// @name Parts of panels
        /// @{
        using Row = std::shared_ptr<Node>;
        [[nodiscard]] static Row row(const std::string& label, std::shared_ptr<Node> control, double width = 92);
        /// How a component lies on faces, and whether it turns to the viewer.
        void alignment(VBox& box, Id definition);
        [[nodiscard]] static std::shared_ptr<Label> heading(const std::string& text);
        [[nodiscard]] std::shared_ptr<CheckBox> check(const std::string& text, bool value, std::function<void(bool)> change);
        /// A line of text that takes effect with Enter or when the user goes elsewhere.
        [[nodiscard]] std::shared_ptr<TextField> field(const std::string& value, std::function<void(const std::string&)> change);
        /// The same for a text of several lines, which is taken over when the field is left.
        [[nodiscard]] std::shared_ptr<TextArea> about(const std::string& value, std::function<void(const std::string&)> change);
        [[nodiscard]] std::shared_ptr<Node> slider(double least, double most, double value, std::function<void(double)> change);
        [[nodiscard]] std::shared_ptr<Node> color(Color value, std::function<void(Color)> change);
        [[nodiscard]] std::shared_ptr<Node> choice(const std::vector<std::string>& names, int chosen, std::function<void(int)> change);
        [[nodiscard]] std::shared_ptr<Button> button(const std::string& text, std::function<void()> action);
        /// A button with only a picture.
        [[nodiscard]] std::shared_ptr<Button> tool(Icon icon, const std::string& tip, std::function<void()> action, bool enabled = true);
        static void add(ContextMenu& menu, const std::string& text, std::function<void()> action, bool enabled = true);
        /// One of the entries that are checked.
        static void addCheck(ContextMenu& menu, const std::string& text, bool checked, std::function<void()> action);
        /// A button that opens a menu, which is filled just then.
        [[nodiscard]] std::shared_ptr<Button> menuButton(Icon icon, const std::string& tip, std::function<void(ContextMenu&)> fill);
        /// Shows `menu_` under a control.
        void openMenu(Control& below);
        /// @}
        std::shared_ptr<ContextMenu> menu_; ///< the one that is open or was last

        Context& context_;

    private:
        void rebuild();
        void endLive();
        /// Shortcuts mean the same in a panel as in the main window, as long as no control here has a use for the key.
        void passKeysOn(scene::Scene& scene);
        std::string title_, state_;
        double width_, height_;
        std::optional<Vec2> first_;
        std::shared_ptr<stage::Stage> stage_;
        std::shared_ptr<StackPane> root_;
        std::map<std::string, double> places_;
        std::vector<util::ScopedSubscription> keys_;
        bool waiting_ = false, changing_ = false, dragging_ = false, live_ = false;
        std::shared_ptr<int> alive_ = std::make_shared<int>(0);
    };

    /// The faces to which a component sticks, as Definition::Glue counts them.
    inline const std::vector<std::string> GLUE_NAMES{"None", "Any face", "Horizontal faces", "Vertical faces", "Sloped faces"};

    enum class PanelKind { EntityInfo, Materials, Components, Layers, Outliner, Scenes, Styles, Shadows, Fog, SoftenEdges, ModelInfo, MatchPhoto, Instructor };
    [[nodiscard]] std::unique_ptr<Panel> makePanel(PanelKind kind, Context& context);
    [[nodiscard]] std::unique_ptr<Panel> makeMaterials(Context& context);
    [[nodiscard]] std::unique_ptr<Panel> makeComponents(Context& context);
    [[nodiscard]] std::unique_ptr<Panel> makeStyles(Context& context);
}
