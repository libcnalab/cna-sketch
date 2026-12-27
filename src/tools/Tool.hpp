// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <memory>
#include <string>

#include "tools/Snap.hpp"

namespace sketch
{
    class Editor;

    struct Modifiers
    {
        bool shift = false, ctrl = false, alt = false;
    };
    enum class Key { Escape, Enter, Delete, Left, Right, Up, Down, Shift, Ctrl, Alt };
    enum class Cursor { Arrow, Cross, Pencil, Eraser, Move, Rotate, Scale, PushPull, Offset, Follow, Tape, Protractor, Paint, Orbit, Pan, Zoom, Walk, Look, Text, Section, Sample, Texture };

    /// What a tool shows over the model while it is used.
    struct Overlay
    {
        struct Line
        {
            Vec3 a, b;
            Color color;
            double width = 1; ///< pixels
            bool dashed = false;
            bool endless = false; ///< goes on beyond both ends, as a guide does
            bool isCovered = false; ///< by the faces that are before it
            bool dotted = false;    ///< leads from a point to one that is in line with it
        };
        struct Dot
        {
            enum class Shape { Circle, Square, Diamond, Cross };
            Vec3 at;
            Color color;
            Shape shape = Shape::Circle;
            double size = 9; ///< pixels
        };
        struct Label
        {
            Vec2 at;
            std::string text;
        };
        /// Something to take hold of, as large on the screen wherever it is.
        struct Cube
        {
            Vec3 at;
            std::array<Vec3, 3> axes; ///< of length one, across each other
            Color color;
            double size = 10; ///< pixels
        };
        std::vector<Line> lines;
        std::vector<Cube> cubes; ///< over the lines
        std::vector<Dot> dots;
        std::vector<std::pair<std::vector<Vec3>, Color>> fills; ///< triangles
        std::optional<std::pair<Vec2, Vec2>> rectangle;         ///< on the screen
        bool rectangleDashed = false;
        std::optional<Label> tip; ///< beside the mouse
        Selection hovered;        ///< shown like what is selected
        void add(const std::vector<Vec3>& path, bool closed, Color color, double width = 1, bool dashed = false)
        {
            for (std::size_t i = 0; i + (closed ? 0 : 1) < path.size(); ++i)
                lines.push_back({path[i], path[(i + 1) % path.size()], color, width, dashed});
        }
    };

    enum class ToolKind
    {
        Select, Eraser, Line, Rectangle, PushPull, Orbit, Pan, Zoom, ZoomWindow,
        Circle, Arc, Polygon, Freehand, Move, Rotate, Scale, Offset, FollowMe, TapeMeasure, Protractor,
        PaintBucket, Dimension, Text, SectionPlane, Walk, LookAround, PositionCamera,
        Axes, OuterShell, Intersect, Union, Subtract, Trim, Split,
        FromScratch, Smoove, Stamp, Drape, AddDetail, FlipEdge,
        Divide, ///< only from the menu of what is selected
    };

    /// Something the user holds. Points are in the coordinates of the model; Editor::toLocal brings them into the open group.
    class Tool
    {
    public:
        explicit Tool(Editor& editor) : editor_(editor) {}
        Tool(const Tool&) = delete;
        Tool& operator=(const Tool&) = delete;
        virtual ~Tool() = default;

        virtual void move(Vec2 pixel, Modifiers modifiers) = 0;
        virtual void down(Vec2 pixel, Modifiers modifiers) = 0;
        virtual void up(Vec2, Modifiers) {}
        /// @param clicks 2 or 3; the second press of a double click has been told to down() already
        virtual void multiClick(Vec2, int, Modifiers) {}
        /// @return whether the key meant something to the tool
        virtual bool key(Key, bool, Modifiers) { return false; }
        /// Something typed into the measurement box. @return false if it cannot be meant
        virtual bool enter(const std::string&) { return false; }
        /// Goes on by itself, as walking does while the button is held. @return false when it has come to rest
        virtual bool advance(double) { return false; }
        /// Whether the view may only be moved and enlarged, not turned.
        [[nodiscard]] virtual bool holdsView() const { return false; }
        /// Ends what has begun, so that another tool can follow.
        virtual void cancel() {}
        /// The view or the model has changed under the tool.
        virtual void refresh() {}
        [[nodiscard]] virtual bool isBusy() const { return false; }
        [[nodiscard]] virtual std::string status() const { return {}; }
        [[nodiscard]] virtual std::string measureLabel() const { return "Measurements"; }
        [[nodiscard]] virtual std::string measure() const { return {}; }
        [[nodiscard]] virtual Cursor cursor() const { return Cursor::Arrow; }
        virtual void draw(Overlay&) const {}

    protected:
        Editor& editor_;
    };

    /// A tool that is used by giving points: by clicking, or by pressing, dragging and letting go.
    class PointTool : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        void refresh() override;
        void draw(Overlay& overlay) const override;

    protected:
        /// Another place under the mouse; snap_ says which.
        virtual void moved() {}
        virtual void clicked() = 0;
        /// Changes what is looked for: the point before, a plane.
        virtual void prepare(Inference::Request&) const {}
        /// Called around looking for a point: a preview in the model has to go first.
        virtual void beforeSnap() {}
        /// The restriction that the arrow keys set or take back.
        void toggleAxis(int axis);
        void releaseLock();
        void find();
        [[nodiscard]] virtual std::optional<Vec3> basePoint() const { return std::nullopt; }
        [[nodiscard]] Vec3 local(Vec3 world) const;
        /// Whether the distance from the point before is what is measured, so that it is rounded as the model says.
        [[nodiscard]] virtual bool roundsDistance() const { return true; }
        /// A length that is measured with the hand, rounded if nothing else says how long it is.
        [[nodiscard]] double rounded(double length) const;

        Snap snap_;
        bool hasSnap_ = false;
        Vec2 pixel_, pressed_;
        Modifiers modifiers_;
        bool isDown_ = false;
        static constexpr double DRAG = 6; ///< pixels that make a drag of a click
        void roundPoint();
        std::optional<Snap> begin_; ///< what was clicked last; shown as long as things start there
        std::optional<Lock> lock_;
        int lockedAxis_ = -1;
        bool shiftLocked_ = false;
    };

    [[nodiscard]] std::unique_ptr<Tool> makeTool(ToolKind kind, Editor& editor);
    [[nodiscard]] const char* nameOf(ToolKind kind);
}
