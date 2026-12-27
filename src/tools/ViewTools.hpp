// SPDX-License-Identifier: MIT
#pragma once

#include <utility>

#include "tools/Editor.hpp"

namespace sketch
{
    class OrbitTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2, Modifiers) override { isDown_ = false; }
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        [[nodiscard]] std::string status() const override { return "Drag to orbit. Shift = Pan, Ctrl = roll."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Orbit; }

    private:
        Vec2 at_;
        Vec3 grabbed_;
        bool isDown_ = false;
    };

    class PanTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2, Modifiers) override { isDown_ = false; }
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        [[nodiscard]] std::string status() const override { return "Drag to pan."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Pan; }

    private:
        Vec2 at_;
        Vec3 grabbed_;
        bool isDown_ = false;
    };

    class ZoomTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2, Modifiers) override { isDown_ = false; }
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override { return "Drag up to zoom in, down to zoom out. Shift = change the field of view."; }
        [[nodiscard]] std::string measureLabel() const override { return "Field of View"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Zoom; }

    private:
        Vec2 at_;
        bool isDown_ = false;
    };

    class ZoomWindowTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        void cancel() override { isDown_ = false; }
        [[nodiscard]] bool isBusy() const override { return isDown_; }
        [[nodiscard]] std::string status() const override { return "Drag a window around what should fill the view."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Zoom; }
        void draw(Overlay& overlay) const override;

    private:
        Vec2 from_, to_;
        bool isDown_ = false;
    };

    class LookAroundTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2, Modifiers) override { isDown_ = false; }
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override { return "Drag to look around, or type the height of the eyes."; }
        [[nodiscard]] std::string measureLabel() const override { return "Eye Height"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Look; }

    private:
        Vec2 at_;
        bool isDown_ = false;
    };

    class WalkTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2, Modifiers) override { isDown_ = false; }
        void cancel() override { isDown_ = false; }
        bool enter(const std::string& text) override;
        bool advance(double seconds) override
        {
            step(seconds);
            return isDown_;
        }
        [[nodiscard]] std::string status() const override { return "Hold the button and move the mouse to walk. Ctrl = run, Shift = up, down and sideways, Alt = through walls."; }
        [[nodiscard]] std::string measureLabel() const override { return "Eye Height"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Walk; }
        void draw(Overlay& overlay) const override;

    private:
        void step(double seconds);
        Vec2 from_, at_;
        Modifiers modifiers_;
        double height_ = 1680;
        bool isDown_ = false;
    };

    class PositionCameraTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        void up(Vec2 pixel, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override
        {
            PointTool::cancel();
            from_.reset();
        }
        [[nodiscard]] bool isBusy() const override { return from_.has_value(); }
        [[nodiscard]] std::string status() const override { return "Click where to stand, or drag from there to what to look at."; }
        [[nodiscard]] std::string measureLabel() const override { return "Height Offset"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Walk; }
        void draw(Overlay& overlay) const override;
        [[nodiscard]] static double standing();

    protected:
        void clicked() override;

    private:
        /// The mouse has gone on with the button down, to what is to be looked at.
        [[nodiscard]] bool isAiming() const;
        std::optional<Vec3> from_;
        double height_ = standing();
    };
}
