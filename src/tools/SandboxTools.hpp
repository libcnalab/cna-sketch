// SPDX-License-Identifier: MIT
#pragma once

#include "core/Terrain.hpp"
#include "tools/Tool.hpp"

namespace sketch
{
    /// Level ground in squares: a corner, the end of one side, the end of the other. Before the first, the size of the squares.
    class GridTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return corner_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return !corner_ ? "Grid Spacing" : !side_ ? "Length" : "Width"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Pencil; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return side_ ? side_ : corner_; }
        [[nodiscard]] bool roundsDistance() const override { return false; }

    private:
        void take(double length);
        std::optional<Vec3> corner_, side_; ///< in the model
        Vec3 along_, across_;
        double length_ = 0, now_ = 0;
        static inline double step_ = 1000;
    };

    /// What pulls something up and down: it follows the mouse along the blue axis and shows the outcome in the model.
    class LiftTool : public PointTool
    {
    public:
        using PointTool::PointTool;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return from_.has_value(); }
        [[nodiscard]] Cursor cursor() const override { return Cursor::PushPull; }

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        void beforeSnap() override;
        /// The first click. @return the point that is pulled, after an operation has begun; or nothing
        virtual std::optional<Vec3> take() = 0;
        /// Makes the change that the present height means. @return whether there is one
        virtual bool apply() = 0;
        bool finishAt(double by);
        std::optional<Vec3> from_; ///< in the model
        double by_ = 0;

    private:
        void finish();
        bool hasMoved_ = false, applied_ = false;
    };

    /// Raises or lowers the ground around a point.
    class SmooveTool final : public LiftTool
    {
    public:
        using LiftTool::LiftTool;
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return isBusy() ? "Offset" : "Radius"; }
        [[nodiscard]] std::string measure() const override;
        void draw(Overlay& overlay) const override;

    protected:
        std::optional<Vec3> take() override;
        bool apply() override;

    private:
        /// The selected edges and the borders of selected faces, in the model. The ground is raised along them.
        [[nodiscard]] terrain::Lines selected() const;
        terrain::Lines along_;
        static inline double radius_ = 5000;
    };

    /// A vertex more, which can be pulled up at once; or the selected faces divided into four each.
    class AddDetailTool final : public LiftTool
    {
    public:
        using LiftTool::LiftTool;
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Offset"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Pencil; }
        void draw(Overlay& overlay) const override;

    protected:
        std::optional<Vec3> take() override;
        bool apply() override;

    private:
        Id face_ = NONE;
        Vec3 at_; ///< in the open group
    };

    /// Lays the ground flat under something: first that is clicked, then the ground, then how high it should be.
    class StampTool final : public LiftTool
    {
    public:
        /// What is selected already is stamped.
        explicit StampTool(Editor& editor);
        bool enter(const std::string& text) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return isBusy() ? "Height" : "Offset"; }
        [[nodiscard]] std::string measure() const override;
        void draw(Overlay& overlay) const override;

    protected:
        std::optional<Vec3> take() override;
        bool apply() override;

    private:
        void prepareFootprint();
        std::vector<terrain::Outline> footprint_;
        double bottom_ = 0;
        commands::Ground ground_;
        std::string why_;
        static inline double around_ = 1000;
    };

    /// Draws the lines of something onto the ground below or above it.
    class DrapeTool final : public Tool
    {
    public:
        explicit DrapeTool(Editor& editor);
        void move(Vec2 pixel, Modifiers modifiers) override { find(pixel, modifiers); }
        void down(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void refresh() override { find(pixel_, {}); }
        void cancel() override { lines_.clear(); }
        [[nodiscard]] bool isBusy() const override { return !lines_.empty(); }
        [[nodiscard]] std::string status() const override;
        void draw(Overlay& overlay) const override;

    private:
        void find(Vec2 pixel, Modifiers modifiers);
        terrain::Lines lines_;
        std::optional<Entity> under_;
        Vec2 pixel_;
    };

    /// Lets edges of the ground go the other way across their two triangles.
    class FlipEdgeTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void refresh() override { move(pixel_, {}); }
        [[nodiscard]] std::string status() const override { return "Click an edge between two triangles to let it go the other way."; }
        void draw(Overlay& overlay) const override;

    private:
        Id edge_ = NONE;
        Vec2 pixel_;
    };
}
