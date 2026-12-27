// SPDX-License-Identifier: MIT
#pragma once

#include "core/Commands.hpp"
#include "tools/DrawTools.hpp"
#include "tools/Editor.hpp"

namespace sketch
{
    /// Gives faces, groups and components the material that is chosen in the editor.
    class PaintTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Paint; }

    private:
        struct Aim
        {
            Entity entity;
            Id material = NONE;
            bool back = false;
            bool hasOwn = false; ///< a face in a group with a material of its own, which the group's does not change
        };
        [[nodiscard]] std::optional<Aim> aim(Vec2 pixel);
    };

    /// Divides the selected edge or curve: into halves near its middle, into more parts the nearer the mouse is to an end.
    class DivideTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override { return "Click where the first part ends, or type how many parts."; }
        [[nodiscard]] std::string measureLabel() const override { return "Segments"; }
        [[nodiscard]] std::string measure() const override { return std::to_string(parts_); }
        void draw(Overlay& overlay) const override;

    private:
        bool finish(int parts);
        int parts_ = 2;
        std::optional<Vec2> pixel_;
    };

    /// A length written beside what it measures.
    class DimensionTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return a_.has_value() || round_; }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Text; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void beforeSnap() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return b_ ? std::nullopt : a_; }

    private:
        [[nodiscard]] Plane planeOf() const;
        [[nodiscard]] Vec3 offset() const;
        /// Of a circle or an arc, with the text at the mouse.
        [[nodiscard]] Dimension round() const;
        bool takeCurve();
        /// While its place is looked for, the dimension is in the model already, as it will be.
        void place();
        void show();
        bool isPlacing_ = false;
        Selection under_; ///< the mouse: what a click would measure
        std::optional<Vec3> a_, b_; ///< in the model
        bool isEdge_ = false;       ///< they are the ends of an edge that was clicked
        struct Round
        {
            Vec3 center, normal;
            double radius;
            Dimension::Kind kind;
            std::vector<Vec3> points; ///< pairs, the ends of the segments
        };
        std::optional<Round> round_;
    };

    /// A note with a line to what it is about, or one that stands still on the screen.
    class TextTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        void cancel() override
        {
            PointTool::cancel();
            putBack();
        }
        [[nodiscard]] bool isBusy() const override { return anchor_.has_value(); }
        [[nodiscard]] std::string status() const override { return anchor_ ? "Click where the text goes." : "Click what the text is about, or an empty place for a text on the screen."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Text; }
        void draw(Overlay& overlay) const override;

    protected:
        void beforeSnap() override;
        void moved() override;
        void clicked() override;
        void prepare(Inference::Request& request) const override;

    private:
        [[nodiscard]] std::string about() const;
        /// The text as it would be where the mouse is.
        [[nodiscard]] Note placed() const;
        /// Takes the one away that is being placed.
        void putBack();
        void make(Note note);
        std::optional<Vec3> anchor_;
        std::string text_;
        /// What is being written about and where: its line is seen meanwhile. Shared with what the editor calls back.
        std::shared_ptr<std::optional<std::pair<Vec3, Vec3>>> writing_ = std::make_shared<std::optional<std::pair<Vec3, Vec3>>>();
    };

    /// A plane that cuts the model open.
    class SectionTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        [[nodiscard]] std::string status() const override { return "Click where to cut the model. Arrow keys or Shift = keep the direction. The Move tool moves the plane afterwards."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Section; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;

    private:
        [[nodiscard]] Section section() const;
        Vec3 normal_ = Z_AXIS;
        std::optional<Vec3> locked_;
        int lockedBy_ = -1;
    };

    /// Holds something that is not in the model yet until the user clicks where it goes.
    /// Puts a picture into the model: a click for the corner and one for the size. As a texture it is only shown there, and
    /// the face under it gets it.
    class PictureTool final : public DrawTool
    {
    public:
        /// @throws std::runtime_error if it is no picture that can be read
        PictureTool(Editor& editor, const std::string& fileName, const Bytes& file, bool asTexture);
        void cancel() override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Width, height"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Move; }

    protected:
        void clicked() override;
        void moved() override;
        void beforeSnap() override;
        void prepare(Inference::Request& request) const override;

    private:
        void show();
        void finish();
        void lieOn(const Plane& plane);
        [[nodiscard]] Vec3 begin() const; ///< its corner at the left below
        commands::Clip clip_;
        commands::NewMaterial material_;
        double ratio_ = 1; ///< height by width
        bool asTexture_, isRunning_ = false, isDone_ = false;
        std::optional<Vec3> corner_;
        Transform frame_;        ///< of the plane: to the right, upwards, towards the viewer
        Vec2 size_, usual_;
        bool left_ = false, down_ = false, centered_ = false; ///< where it is from the corner
        Id face_ = NONE;
        bool isAtBorder_ = false; ///< the corner is on several faces: the mouse says on which of them it goes on
        Selection put_;
    };

    class PlaceTool final : public PointTool
    {
    public:
        PlaceTool(Editor& editor, commands::Clip clip, std::string name);
        void cancel() override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        [[nodiscard]] std::string status() const override { return sticky() != nullptr ? "Click the face on which it goes. Esc = put it away." : "Click where it goes. Esc = put it away."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Move; }

    protected:
        void clicked() override;
        void moved() override;
        void beforeSnap() override;

    private:
        /// The component that is held, if it is one that sticks to faces.
        [[nodiscard]] const Instance* sticky() const;
        /// Where the face under the mouse looks to, if something of that kind sticks to it.
        [[nodiscard]] std::optional<Vec3> normalUnder(Definition::Glue glue);
        commands::Clip clip_;
        std::string name_;
        std::optional<Plane> on_;
        Vec3 grip_;          ///< the point of the content that is at the mouse
        bool isRunning_ = false, isDone_ = false;
        Selection put_;
    };
}
