// SPDX-License-Identifier: MIT
#pragma once

#include "CNAUI/cna/CnaView.hpp"
#include "CNAUI/scene/canvas/Canvas.hpp"
#include "CNAUI/scene/canvas/GraphicsContext.hpp"
#include "CNAUI/scene/control/TextArea.hpp"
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
        struct Shot
        {
            int width = 1920, height = 1080;
            bool transparent = false; ///< nothing is behind the model
            bool smooth = true;       ///< drawn twice as large first
            std::optional<sketch::Camera> camera; ///< another one than that of the view
        };
        /// The view as a picture of any size, with its texts, but without what is selected. It is known after the next
        /// picture; empty, with a reason, if it could not be drawn.
        void take(const Shot& shot, std::function<void(sketch::Image, std::string)> done);
        /// Shows a place to write in, with this text to begin with. Return, or going elsewhere, ends it; Shift+Return is
        /// a new line, Escape leaves everything as it was: nothing is told then.
        /// @param lines Return is a new line, too, but for the text one begins with and in an empty line at the end
        void write(Vec2 pixel, const std::string& present, bool lines, std::function<void(std::optional<std::string>)> done);
        bool boxesOnly = false; ///< selected groups show only the box around them
        /// Called for a click with the right button.
        std::function<void(double screenX, double screenY)> onContextMenu;
        /// A sentence when the 3D view cannot be drawn.
        std::function<void(const std::string&)> onFailure;

    protected:
        void layoutChildren() override;

    private:
        void paintLabels();
        /// A note or a length, with its place in the view.
        struct Label
        {
            LabelBox box;
            std::string text;
            bool selected;
            Writing writing;
        };
        /// As they are seen in a view of this size.
        [[nodiscard]] std::vector<Label> labels(Vec2 size, const sketch::Camera& camera) const;
        void paintNotes(canvas::GraphicsContext& g, const std::vector<Label>& all, bool withSelection) const;
        void putNotes(sketch::Image& image, const Shot& shot);
        [[nodiscard]] sketch::Image draw(Microsoft::Xna::Framework::Graphics::GraphicsDevice& device, const Shot& shot);
        void updateCursor();
        [[nodiscard]] static Modifiers modifiersOf(const InputEvent& event) { return {event.isShiftDown(), event.isShortcutDown(), event.isAltDown()}; }
        Editor& editor_;
        SceneRenderer renderer_;
        std::shared_ptr<cna::CnaView> view_;
        std::shared_ptr<canvas::Canvas> over_;
        std::shared_ptr<TextArea> writing_;
        std::function<void(bool)> endWriting_;
        bool endsWriting_ = false; ///< the button that is down has only ended the writing
        Image picture_;
        std::pair<Vec2, std::function<void(sketch::Color)>> wanted_;
        std::pair<Shot, std::function<void(sketch::Image, std::string)>> shot_;
        std::uint64_t pictured_ = 0; ///< the revision of the document in it
        bool failed_ = false, overEmpty_ = true;
        sketch::Cursor cursor_ = sketch::Cursor::Arrow;
    };
}
