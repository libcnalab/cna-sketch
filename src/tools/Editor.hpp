// SPDX-License-Identifier: MIT
#pragma once

#include "core/Commands.hpp"
#include "tools/Tool.hpp"

namespace sketch
{
    enum class StandardView { Top, Bottom, Front, Back, Left, Right, Iso };

    /// The document with the view of it and the tool in hand: everything of the application that needs no window.
    class Editor
    {
    public:
        Editor();
        ~Editor();
        Editor(const Editor&) = delete;
        Editor& operator=(const Editor&) = delete;

        Document document;
        /// What the tools for terrain were told last; they begin with it when they are used again.
        struct Sandbox
        {
            double step = 1000;   ///< of the grid
            double radius = 5000; ///< of what Smoove raises
            double around = 1000; ///< what Stamp takes besides the footprint
        } sandbox;

        /// @name The view
        /// @{
        [[nodiscard]] const Camera& camera() const { return camera_; }
        void setCamera(const Camera& camera, bool remember = false);
        /// Between two cameras, slowly at both ends. @param part from 0 to 1 @param size of the view
        [[nodiscard]] static Camera onTheWay(const Camera& from, const Camera& to, double part, Vec2 size);
        /// Goes to another view in some time, so that one sees how the two belong together.
        void flyTo(const Camera& camera, double seconds = 0.35);
        [[nodiscard]] bool isFlying() const { return flight_.has_value(); }
        /// Time has passed: goes on with what moves by itself. @return whether something still moves
        bool advance(double seconds);
        void resize(double width, double height);
        [[nodiscard]] Vec2 size() const { return size_; }
        [[nodiscard]] Projection projection() const { return {camera_, size_.x, size_.y}; }
        [[nodiscard]] View view() { return {document, projection(), shapes_, surroundings}; }
        [[nodiscard]] Shapes& shapes() { return shapes_; }
        Surroundings surroundings;
        void orbit(Vec2 from, Vec2 to, bool roll = false);
        /// Moves the view so that @p grabbed, a point of the model, stays under the mouse.
        void pan(Vec2 from, Vec2 to, Vec3 grabbed);
        /// What is under a pixel comes to the middle of the view.
        void centerOn(Vec2 pixel) { pan(pixel, size_ * 0.5, pointAt(pixel)); }
        /// Nearer (factor below 1) or farther, towards what is under a pixel.
        void zoom(double factor, Vec2 pixel);
        void zoomExtents();
        void zoomTo(const Box& box);
        void zoomWindow(Vec2 a, Vec2 b);
        void setFieldOfView(double degrees);
        void setPerspective(bool perspective);
        void setTwoPoint();
        void look(StandardView view);
        /// The photograph that a camera sees behind the model: that of the scene it belongs to.
        [[nodiscard]] const PhotoMatch* photoOf(const Camera& camera) const;
        [[nodiscard]] std::optional<std::size_t> photoScene(const Camera& camera) const;
        /// Lets the user match the camera of a scene to its photograph.
        /// @param fresh the photograph was just added, and goes again if the user gives up
        void matchPhoto(std::size_t scene, bool fresh = false);
        [[nodiscard]] bool isMatchingPhoto() const { return tool_->holdsView(); }
        bool modelWhileMatching = true; ///< whether the model is shown meanwhile
        /// Paints the selected faces of the open group, or all that are seen, with the photograph that is shown.
        void projectPhoto();
        /// Looks straight at a plane, given in the model: at its front, or from the side where the viewer is.
        void lookAt(const Plane& plane, bool atFront = false);
        void previousView();
        void nextView();
        [[nodiscard]] bool hasPreviousView() const { return !viewsBefore_.empty(); }
        [[nodiscard]] bool hasNextView() const { return !viewsAfter_.empty(); }
        /// Keeps the present view for "Previous".
        void rememberView();
        /// What a pixel shows, for turning around it and going to it.
        [[nodiscard]] Vec3 pointAt(Vec2 pixel);
        /// @}

        /// @name The tool
        /// @{
        void use(ToolKind kind);
        /// A tool that is in no menu, as one that puts something down. Finishing it returns to Select.
        void use(std::unique_ptr<Tool> tool, ToolKind lookingLike);
        /// What was in the hand before a tool that does its work once, such as Section Plane.
        void useAgain();
        /// Another tool for a moment; the present one keeps its state. finishTemporary() returns to it.
        void useTemporarily(ToolKind kind);
        void finishTemporary();
        [[nodiscard]] ToolKind toolKind() const { return kind_; }
        [[nodiscard]] ToolKind baseToolKind() const { return hasBase_ ? baseKind_ : kind_; }
        [[nodiscard]] Tool& tool() { return *tool_; }
        [[nodiscard]] const Tool& tool() const { return *tool_; }
        void mouseMove(Vec2 pixel, Modifiers modifiers);
        void mouseDown(Vec2 pixel, Modifiers modifiers);
        void mouseUp(Vec2 pixel, Modifiers modifiers);
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers);
        /// The wheel or the middle button: turn, move and zoom, whatever the tool.
        void middleDown(Vec2 pixel, Modifiers modifiers, int clicks = 1);
        void middleUp(Vec2 pixel);
        void wheel(double notches, Vec2 pixel);
        bool key(Key key, bool pressed, Modifiers modifiers);
        /// The Ctrl key that is held has turned out to be the beginning of a shortcut such as Ctrl+Z: what it switched is switched back.
        void shortcut();
        bool enter(const std::string& text);
        [[nodiscard]] Overlay overlay() const;
        [[nodiscard]] Inference& inference() { return inference_; }
        [[nodiscard]] Vec2 mouse() const { return mouse_; }
        /// @}

        /// @name Commands on the selection
        /// @{
        void deleteSelection();
        void selectAll();
        /// Lets the user change a text or what stands at a dimension, where it is.
        void writeAgain(const Entity& entity);
        /// What the lines of the selected texts do when the view turns. They stay where they are now.
        void setLeader(Note::Leader leader);
        void selectNone();
        void copySelection();
        void cutSelection();
        /// Puts what was copied into the hand of the user, who clicks where it goes.
        void paste();
        void pasteInPlace();
        [[nodiscard]] bool canPaste() const { return !clip_.empty(); }
        /// Puts a component of the model, or a clip from elsewhere, into the hand of the user.
        void place(Id definition);
        void place(commands::Clip clip, const std::string& name);
        /// Gives the user a picture to put into the model, or onto a face as its texture.
        /// @throws std::runtime_error if it is no picture that can be read
        void placePicture(const std::string& fileName, const Bytes& file, bool asTexture);
        void eraseEntities(const Selection& entities, const std::string& name);
        void undo();
        void redo();
        /// @}

        /// The open group's coordinates and those of the model.
        [[nodiscard]] Vec3 toLocal(Vec3 world) const { return document.activeTransform().inverse().point(world); }
        [[nodiscard]] Vec3 toWorld(Vec3 local) const { return document.activeTransform().point(local); }
        /// The directions called red, green and blue: those of the model, or of the open group without its scale.
        [[nodiscard]] Transform axes() const;
        /// Whether a pixel shows one of the axes, if nothing is before them.
        [[nodiscard]] bool isOnAxes(Vec2 pixel) const;
        /// How new edges and faces are made: on the active layer, with the front to the viewer.
        [[nodiscard]] Mesh::Drawing drawing() const;
        [[nodiscard]] const Units& units() const { return document.model().units; }

        /// Material for the Paint Bucket and what else tools offer to choose.
        Id paint = NONE;
        /// One that is in no model yet: it comes into it with the first thing that is painted with it.
        std::optional<commands::NewMaterial> newPaint;
        [[nodiscard]] bool hasPaint() const { return newPaint || document.model().materials.has(paint); }
        void choosePaint(commands::NewMaterial material);
        /// How the texture lay where the material was taken from; it is painted as it was there.
        std::optional<commands::TextureSample> paintSample;
        /// Takes a material into the bucket.
        void choosePaint(Id material, const std::optional<commands::TextureSample>& sample = std::nullopt);
        /// The next click is not for the tool: it tells @p done where it was. Esc ends it.
        void pick(const std::string& message, std::function<void(Vec2)> done);
        void stopPicking();
        [[nodiscard]] bool isPicking() const { return static_cast<bool>(pick_); }
        struct Shown
        {
            Id material = NONE;
            std::optional<commands::TextureSample> sample;
        };
        /// The material of what a pixel shows.
        [[nodiscard]] std::optional<Shown> materialAt(Vec2 pixel);
        /// Lets the user move and turn the texture on one side of a face.
        void positionTexture(commands::Side side);
        /// The side of a face of the open group that a pixel shows.
        [[nodiscard]] std::optional<commands::Side> sideAt(Vec2 pixel);
        /// Axes to be seen for the time being, as those of a component that is about to be made.
        std::optional<Transform> shownAxes;
        /// How the user likes to work, whatever the model.
        struct Habits
        {
            /// How lines are drawn: by dragging, by a click for each end, or both.
            enum class Lines : std::uint8_t { Either, Drag, Click };
            Lines lines = Lines::Either;
            bool goOn = true;           ///< the next line begins at the end of the last one
            bool crosshairs = false;    ///< the axes go through the mouse while drawing
            bool pushSelected = true;   ///< Push/Pull takes the selected face, wherever it is clicked
            bool wheelTurned = false;   ///< the other way round
        };
        Habits habits;
        /// How many sides circles and polygons get, and arcs per half turn.
        int circleSegments = 24, polygonSides = 6, arcSegments = 12;

        /// Called when something has to be drawn again.
        std::function<void()> onViewChange;
        /// Called when something begins to move by itself; advance() has to be called from then on.
        std::function<void()> onMotion;
        /// Called when another tool is in hand.
        std::function<void()> onToolChange;
        /// A sentence for the user, about something that could not be done.
        std::function<void(const std::string&)> onMessage;
        /// Asks for a text, with the present one; calls back only when the user agrees.
        std::function<void(const std::string& title, const std::string& present, std::function<void(std::string)>)> askText;
        /// Lets the user write in the view, from this pixel on, beginning with the present text; calls back when that is done, with
        /// nothing if the user has given up.
        /// @param lines whether Enter begins a new line, and ends only in an empty one
        std::function<void(Vec2 pixel, const std::string& present, bool lines, std::function<void(std::optional<std::string>)>)> writeText;
        /// Asks whether to do something large; calls back only when the user agrees.
        std::function<void(const std::string& question, std::function<void()>)> confirm;
        void changed();
        void tell(const std::string& message);
        /// Shows what is selected as if it was not, so that one sees what is being done to its look; until something else is
        /// selected, the user presses the mouse in the view, or it is to be marked again.
        void markSelection(bool marked) { unmarked_ = marked ? std::nullopt : std::optional(document.selectionRevision()); }
        [[nodiscard]] bool isSelectionMarked() const { return unmarked_ != document.selectionRevision(); }

    private:
        [[nodiscard]] Vec3 pivotAt(Vec2 pixel);
        struct Flight
        {
            Camera from, to;
            double seconds = 0, passed = 0;
        };
        commands::Clip clip_;
        std::optional<std::uint64_t> unmarked_; ///< the revision of the selection that is not to be marked
        Camera camera_;
        std::optional<Flight> flight_;
        Vec2 size_{800, 600};
        std::vector<Camera> viewsBefore_, viewsAfter_;
        Shapes shapes_;
        Inference inference_;
        std::unique_ptr<Tool> tool_, base_, retired_; ///< retired: the last one, which may be what is asking for another
        ToolKind kind_ = ToolKind::Select, baseKind_ = ToolKind::Select, earlier_ = ToolKind::Select;
        bool hasBase_ = false, ctrlMayBeShortcut_ = false;
        bool middle_ = false, middlePans_ = false;
        Vec2 middleAt_, mouse_;
        Vec3 middlePoint_;
        Vec3 pivot_;
        std::function<void(Vec2)> pick_;
        bool swallowUp_ = false;
    };
}
