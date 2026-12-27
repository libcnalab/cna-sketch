// SPDX-License-Identifier: MIT
#pragma once

#include "tools/Editor.hpp"

namespace sketch
{
    /// Matches the camera of a scene to its photograph: the ends of two red and two green lines are moved onto edges of what
    /// the photograph shows, the yellow square onto the origin, and dragging along an axis gives the scale.
    class PhotoTool final : public Tool
    {
    public:
        /// @param before for a photograph that was just added: where the user looked from until then
        PhotoTool(Editor& editor, std::size_t scene, std::optional<Camera> before = std::nullopt);
        void move(Vec2 pixel, Modifiers modifiers) override;
        void down(Vec2 pixel, Modifiers modifiers) override;
        void up(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override;
        void refresh() override;
        [[nodiscard]] bool isBusy() const override { return dragging_; }
        [[nodiscard]] bool holdsView() const override { return true; }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Length"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override;
        void draw(Overlay& overlay) const override;
        [[nodiscard]] std::size_t scene() const { return scene_; }
        /// The lines as they were in the beginning.
        void startOver();
        /// Turns the axes by a right angle about the blue one.
        void turn(bool right);
        /// Shows where the lines meet, which mostly is beside the photograph.
        void zoomVanishing();
        /// Everything as it was before the matching began; a new photograph goes. The tool is gone afterwards.
        void giveUp();

    private:
        struct Grip
        {
            enum class Kind { None, End, Origin, Axis, Vanishing, Horizon };
            Kind kind = Kind::None;
            int which = 0; ///< of the eight ends, red first; or the axis, or 1 for where the green lines meet
            friend bool operator==(const Grip&, const Grip&) = default;
        };
        /// A place on an axis that was dragged or clicked, for which a length can be typed.
        struct Mark
        {
            int axis = 0;
            Vec2 at; ///< on the photograph
        };
        [[nodiscard]] const PhotoMatch* match() const;
        [[nodiscard]] static Vec2& endOf(PhotoMatch& match, int which);
        [[nodiscard]] Grip gripAt(Vec2 pixel) const;
        [[nodiscard]] Vec3 axis(int which) const;
        /// How far along an axis the place is that a pixel shows.
        [[nodiscard]] std::optional<double> along(int which, Vec2 pixel) const;
        [[nodiscard]] bool isOutside(Vec2 pixel) const;
        void apply(Model& model, const PhotoMatch& match);
        /// Shows the scene as it is now, with the same part of the photograph.
        void look();
        std::size_t scene_;
        Camera seen_; ///< that of the scene when it was last shown
        Grip grip_, hovered_;
        bool dragging_ = false, moved_ = false, refused_ = false, leaving_ = false;
        bool outside_ = false, clicked_ = false; ///< the mouse is, or was pressed, beside the photograph
        std::optional<Camera> added_;
        PhotoMatch first_, before_;
        Projection from_; ///< when the drag began
        double grabbed_ = 0;
        std::optional<Mark> mark_;
    };
}
