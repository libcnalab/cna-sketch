// SPDX-License-Identifier: MIT
#pragma once

#include "tools/Editor.hpp"

namespace sketch
{
    class PushPullTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return face_ != NONE; }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Distance"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::PushPull; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        void beforeSnap() override;

    private:
        /// Picks up a face of the open group. False, with a word to the user, for one that cannot be moved.
        bool take(Id face, Vec3 at);
        void preview();
        void finish();
        /// The face that is selected, if it is the only one: it is meant wherever the mouse is.
        [[nodiscard]] Id selected() const;
        Id face_ = NONE, hovered_ = NONE;
        Vec3 from_, direction_; ///< in the model
        double scale_ = 1;      ///< of the open group along the direction
        double by_ = 0;         ///< in the model
        std::optional<double> limit_;
        Id moved_ = NONE; ///< the face where it has got to
        bool limited_ = false, keepStart_ = false, hasMoved_ = false, wasSelected_ = false;
        double last_ = 0;
        std::uint64_t made_ = 0;
        Id madeOf_ = NONE;
    };
}
