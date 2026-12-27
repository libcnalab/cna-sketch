// SPDX-License-Identifier: MIT
#pragma once

#include "tools/Editor.hpp"

namespace sketch
{
    /// A whole curve for one of its edges, a whole smooth surface for one of its faces.
    [[nodiscard]] Selection wholeOf(const Mesh& mesh, Entity entity);

    class SelectTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override { isDown_ = isDragging_ = false; }
        [[nodiscard]] std::string status() const override { return "Select objects. Shift = add or remove, Ctrl = add. Drag to select several; double-click a group to edit it."; }
        void draw(Overlay& overlay) const override;

    private:
        void choose(Selection found, Modifiers modifiers);
        Vec2 from_, to_;
        bool isDown_ = false, isDragging_ = false;
    };

    class EraserTool final : public Tool
    {
    public:
        using Tool::Tool;
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return isDown_; }
        [[nodiscard]] std::string status() const override { return "Drag over edges to erase them. Shift = hide, Ctrl = soften, Ctrl+Shift = unsoften."; }
        [[nodiscard]] Cursor cursor() const override { return Cursor::Eraser; }

    private:
        void touch(Vec2 pixel, Modifiers modifiers);
        Selection touched_, before_;
        Vec2 at_;
        bool isDown_ = false;
    };
}
