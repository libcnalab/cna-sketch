// SPDX-License-Identifier: MIT
#pragma once

#include "CNAUI/cna/CnaView.hpp"
#include "CNAUI/scene/canvas/Canvas.hpp"
#include "app/Ui.hpp"
#include "render/SceneRenderer.hpp"
#include "tools/Editor.hpp"

namespace sketch::app
{
    /// The rectangle in which the model is seen and worked on. CNA draws the model; what is flat, as texts and the frame
    /// of a selection, lies over it as a part of the user interface.
    class Viewport final : public Pane
    {
    public:
        explicit Viewport(Editor& editor);
        /// Draws again: the model, the view or the tool has changed.
        void refresh();
        /// A small picture of the model, as a PNG file: how it looked when it was last changed. Empty before anything was drawn.
        [[nodiscard]] Bytes thumbnail() const;
        /// The colour that is seen at a place, without what is selected; it is known after the next picture.
        void askColor(Vec2 pixel, std::function<void(sketch::Color)> done);
        /// Called for a click with the right button.
        std::function<void(double screenX, double screenY)> onContextMenu;
        /// A sentence when the 3D view cannot be drawn.
        std::function<void(const std::string&)> onFailure;

    protected:
        void layoutChildren() override;

    private:
        void paintLabels();
        void updateCursor();
        [[nodiscard]] static Modifiers modifiersOf(const InputEvent& event) { return {event.isShiftDown(), event.isShortcutDown(), event.isAltDown()}; }
        Editor& editor_;
        SceneRenderer renderer_;
        std::shared_ptr<cna::CnaView> view_;
        std::shared_ptr<canvas::Canvas> over_;
        Image picture_;
        std::pair<Vec2, std::function<void(sketch::Color)>> wanted_;
        std::uint64_t pictured_ = 0; ///< the revision of the document in it
        bool failed_ = false, overEmpty_ = true;
        sketch::Cursor cursor_ = sketch::Cursor::Arrow;
    };
}
