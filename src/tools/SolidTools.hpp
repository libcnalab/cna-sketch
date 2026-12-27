// SPDX-License-Identifier: MIT
#pragma once

#include "core/Solids.hpp"
#include "tools/Tool.hpp"

namespace sketch
{
    [[nodiscard]] std::optional<solids::Operation> operationOf(ToolKind kind);

    /// Makes one body of two: the user clicks the first and then the second.
    class SolidTool final : public Tool
    {
    public:
        /// A single solid group that is selected already is the first one.
        SolidTool(Editor& editor, solids::Operation operation);
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override { first_ = NONE; }
        void refresh() override;
        [[nodiscard]] bool isBusy() const override { return first_ != NONE; }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Arrow; }
        void draw(Overlay& overlay) const override;

    private:
        solids::Operation operation_;
        Id first_ = NONE, under_ = NONE;
        bool fits_ = false; ///< what is under the mouse can be used
        Vec2 pixel_;
    };

    /// Three short axes at a place, whatever is in front of it.
    void drawAxes(Overlay& overlay, const Transform& axes, double size);

    /// Puts the axes elsewhere: a click for their origin, one for red and one for green. In an open group they are the group's.
    class AxesTool final : public PointTool
    {
    public:
        /// @param instance a group or component of the open one, whose axes are meant
        explicit AxesTool(Editor& editor, Id instance = NONE) : PointTool(editor), instance_(instance) {}
        /// Changes nothing, but tells where the axes would be; none if the user does not want to.
        AxesTool(Editor& editor, const Transform& from, std::function<void(std::optional<Transform>)> done) : PointTool(editor), from_(from), done_(std::move(done)) {}
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        [[nodiscard]] bool isBusy() const override { return origin_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Coordinates"; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Cross; }
        void draw(Overlay& overlay) const override;

    protected:
        void moved() override;
        void clicked() override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return origin_; }
        [[nodiscard]] bool roundsDistance() const override { return false; }

    private:
        [[nodiscard]] Transform present() const;
        void take(Vec3 point);
        [[nodiscard]] Transform preview(Vec3 point) const;
        void finish(const Transform& axes);
        Id instance_ = NONE;
        std::optional<Transform> from_;
        std::function<void(std::optional<Transform>)> done_;
        std::optional<Vec3> origin_, red_;
        Transform shown_;
    };
}
