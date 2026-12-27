// SPDX-License-Identifier: MIT
#pragma once

#include "tools/Editor.hpp"

namespace sketch
{
    /// What the drawing tools have in common: the last thing they made can be made again with typed sizes.
    class DrawTool : public PointTool
    {
    public:
        using PointTool::PointTool;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Pencil; }

    protected:
        /// Draws a path, given in the coordinates of the model, as one operation.
        Mesh::Change drawPath(const std::string& name, const std::vector<Vec3>& points, bool closed, const std::optional<Curve>& curve = std::nullopt);
        /// Whether the last operation is still the last thing that happened; then it is taken back for doing it again.
        [[nodiscard]] bool canRepeat() const;
        void takeBackLast();
        void remember();
        /// The plane that a flat figure lies in when it begins at a point: of the face there, of the locked axis, or
        /// the one that is seen best.
        [[nodiscard]] Plane planeFor(const Snap& snap) const;
        /// The arrow keys choose the direction that the figure's plane faces.
        void togglePlane(Key key);
        std::optional<Vec3> normal_;
        Color normalColor_ = colors::BLACK;

    private:
        std::uint64_t made_ = 0;
        int normalAxis_ = -1;
    };

    class LineTool final : public DrawTool
    {
    public:
        using DrawTool::DrawTool;
        bool enter(const std::string& text) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return start_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Length"; }
        [[nodiscard]] std::string measure() const override;
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return start_; }

    private:
        void drawTo(Vec3 point);
        std::optional<Vec3> start_; ///< in the model
        std::optional<Vec3> first_;
    };

    class RectangleTool final : public DrawTool
    {
    public:
        using DrawTool::DrawTool;
        bool enter(const std::string& text) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return corner_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Dimensions"; }
        [[nodiscard]] std::string measure() const override;
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return corner_; }
        [[nodiscard]] bool roundsDistance() const override { return false; } // its sides are

    private:
        void make();
        [[nodiscard]] std::vector<Vec3> corners() const;
        std::optional<Vec3> corner_, lastCorner_;
        std::optional<Plane> facePlane_;
        Plane plane_;
        Vec2 size_;
        const char* hint_ = "";
    };

    /// Circles and regular polygons.
    class CircleTool final : public DrawTool
    {
    public:
        CircleTool(Editor& editor, bool polygon) : DrawTool(editor), polygon_(polygon) {}
        bool enter(const std::string& text) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return center_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return center_ || radius_ > 0 ? "Radius" : "Sides"; }
        [[nodiscard]] std::string measure() const override;
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return center_; }

    private:
        [[nodiscard]] int& sides() const { return polygon_ ? editor_.polygonSides : editor_.circleSegments; }
        [[nodiscard]] std::vector<Vec3> points(Vec3 center, Vec3 to) const;
        void make();
        bool polygon_;
        std::optional<Vec3> center_;
        Vec3 lastCenter_, to_; ///< to_ is a vector from the centre
        Plane plane_;
        double radius_ = 0;
    };

    /// An arc by its two ends and its bulge.
    class ArcTool final : public DrawTool
    {
    public:
        using DrawTool::DrawTool;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return a_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override;
        [[nodiscard]] std::string measure() const override;
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void prepare(Inference::Request& request) const override;
        void moved() override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return b_ ? std::optional(lerp(*a_, *b_, 0.5)) : a_; }

    private:
        /// Lets the bulge stand on the plane where the mouse goes along an axis on the screen.
        void leanOnAxis(Vec3 middle, Vec3 along);
        [[nodiscard]] std::vector<Vec3> points(Vec3 a, Vec3 b, Vec3 bulge, Curve* curve = nullptr) const;
        void make();
        std::optional<Vec3> a_, b_;
        Vec3 lastA_, lastB_, bulge_; ///< the bulge is a vector from the middle of the chord
        const char* hint_ = "";
    };

    class FreehandTool final : public DrawTool
    {
    public:
        using DrawTool::DrawTool;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return !path_.empty(); }
        [[nodiscard]] std::string status() const override { return "Drag to draw a line by hand. End where it began to make a face."; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override {}
        void moved() override;
        void prepare(Inference::Request& request) const override;

    private:
        std::vector<Vec3> path_;
        Plane plane_;
    };

    /// "24s": a number of segments.
    [[nodiscard]] std::optional<int> parseSegments(const std::string& text);
    /// "[1, 2, 3]" is a point, "<1, 2, 3>" the way to it from @p base.
    [[nodiscard]] std::optional<Vec3> parsePoint(const std::string& text, const Transform& axes, Vec3 base, const Units& units);
}
