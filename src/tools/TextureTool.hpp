// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <tuple>

#include "tools/Editor.hpp"

namespace sketch
{
    /// Moves the texture on one side of a face. Dragging it anywhere moves it; three pins at the corners of one tile move it
    /// (red), turn and scale it (green), or stretch and slant it (blue). Every drag is one step that can be undone.
    class TextureTool final : public Tool
    {
    public:
        TextureTool(Editor& editor, commands::Side side) : Tool(editor), side_(side) {}
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        void cancel() override;
        void refresh() override;
        [[nodiscard]] bool isBusy() const override { return dragging_; }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Texture; }
        void draw(Overlay& overlay) const override;
        [[nodiscard]] commands::Side side() const { return side_; }

    private:
        enum class Pin { None, Move, Turn, Stretch, Bend };
        [[nodiscard]] bool isThere() const { return commands::texturedMaterial(editor_.document, side_) != NONE; }
        using Corners = std::array<Vec3, 4>;
        /// The corners of the tile, in the model: beginning, right of it, the one across, above it.
        [[nodiscard]] Corners tile() const;
        /// The texture with its tile between these corners; nothing if it cannot lie so.
        [[nodiscard]] std::optional<Placement> laid(const Corners& corners) const;
        [[nodiscard]] Placement now() const;
        [[nodiscard]] Pin pinAt(Vec2 pixel) const;
        /// Where a pixel meets the plane of the face, or a corner of the face that is near.
        [[nodiscard]] std::optional<Vec3> place(Vec2 pixel, bool snaps) const;
        commands::Side side_;
        mutable std::optional<std::tuple<Placement, double, double>> known_; ///< how it lay, and the size, when the tile was chosen
        mutable double across_ = 0, upward_ = 0; ///< which tile has the pins, counted from the first
        Pin pin_ = Pin::None, hovered_ = Pin::None;
        bool dragging_ = false, moved_ = false, refused_ = false;
        Corners before_{};
        std::optional<Placement> good_; ///< the last during a drag that was possible
        Vec3 from_;
    };
}
