// SPDX-License-Identifier: MIT
#include "app/Viewport.hpp"

#include "CNAUI/geometry/VPos.hpp"
#include "CNAUI/scene/canvas/GraphicsContext.hpp"
#include "CNAUI/scene/input/InputMethodRequests.hpp"
#include "CNAUI/scene/text/Font.hpp"
#include "app/Icons.hpp"

namespace sketch::app
{
    namespace
    {
        /// Without this a node is given keys, but no characters; the measurements are typed while the view has the focus.
        class Typing final : public InputMethodRequests
        {
        public:
            explicit Typing(const Viewport& viewport) : viewport_(viewport) {}
            [[nodiscard]] Point2D getTextLocation(int) override { return viewport_.localToScreen(viewport_.getWidth(), viewport_.getHeight()); }
            [[nodiscard]] int getLocationOffset(int, int) override { return 0; }
            void cancelLatestCommittedText() override {}
            [[nodiscard]] std::string getSelectedText() override { return {}; }

        private:
            const Viewport& viewport_;
        };
    }

    Viewport::Viewport(Editor& editor) : editor_(editor), view_(std::make_shared<cna::CnaView>()), over_(std::make_shared<canvas::Canvas>(100, 100))
    {
        setFocusTraversable(true);
        setInputMethodRequests(std::make_shared<Typing>(*this));
        setMinSize(100, 100);
        view_->setMouseTransparent(true);
        over_->setMouseTransparent(true);
        over_->setManaged(false);
        view_->setManaged(false);
        getChildren().addAll(view_, over_);

        view_->setOnRender([this](Microsoft::Xna::Framework::Graphics::GraphicsDevice& device, int width, int height) {
            if (failed_)
                return;
            try
            {
                // CNA draws only within a frame, so the picture for the file is taken in advance, whenever the model has
                // changed; and first, because the target of the view loses its content when another one was bound.
                if (const auto now = editor_.document.revision(); now != pictured_ && !editor_.document.isRunning())
                {
                    pictured_ = now;
                    picture_ = renderer_.snapshot(device, 256, 192, {editor_.document, editor_.shapes(), editor_.camera(), {}, nullptr, 1, false});
                }
                const Overlay overlay = editor_.overlay();
                if (const auto wanted = std::exchange(wanted_, {}); wanted.second)
                {
                    const double scale = height / std::max(1.0, getHeight());
                    const sketch::Image shown = renderer_.snapshot(device, width, height, {editor_.document, editor_.shapes(), editor_.camera(), editor_.surroundings, nullptr, scale, false});
                    const int x = std::clamp(static_cast<int>(wanted.first.x * scale), 0, width - 1), y = std::clamp(static_cast<int>(wanted.first.y * scale), 0, height - 1);
                    const std::uint8_t* p = &shown.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
                    application::Platform::runLater([done = wanted.second, c = sketch::Color{p[0], p[1], p[2], 255}] { done(c); });
                }
                Picture picture{editor_.document, editor_.shapes(), editor_.camera(), editor_.surroundings, &overlay, height / std::max(1.0, getHeight()), true};
                renderer_.draw(device, width, height, picture);
            }
            catch (const std::exception& error)
            {
                // Said once; the user interface goes on, and the model can still be saved.
                failed_ = true;
                if (onFailure)
                    application::Platform::runLater([this, text = std::string(error.what())] { onFailure(text); });
            }
        });
        view_->setOnRelease([this] {
            renderer_.release();
        });

        setOnMousePressed([this](MouseEvent& event) {
            requestFocus();
            const Vec2 at{event.getX(), event.getY()};
            if (event.getButton() == MouseButton::PRIMARY)
            {
                // The second press is told as one before the double click, as the tools expect it.
                editor_.mouseDown(at, modifiersOf(event));
            }
            else if (event.getButton() == MouseButton::MIDDLE)
                editor_.middleDown(at, modifiersOf(event));
            event.consume();
        });
        setOnMouseReleased([this](MouseEvent& event) {
            const Vec2 at{event.getX(), event.getY()};
            if (event.getButton() == MouseButton::PRIMARY)
            {
                editor_.mouseUp(at, modifiersOf(event));
                if (event.getClickCount() >= 2 && event.isStillSincePress())
                    editor_.multiClick(at, event.getClickCount(), modifiersOf(event));
            }
            else if (event.getButton() == MouseButton::MIDDLE)
                editor_.middleUp(at);
            else if (event.getButton() == MouseButton::SECONDARY && event.isStillSincePress() && onContextMenu)
                onContextMenu(event.getScreenX(), event.getScreenY());
            event.consume();
        });
        const auto moved = [this](MouseEvent& event) { editor_.mouseMove({event.getX(), event.getY()}, modifiersOf(event)); };
        setOnMouseMoved(moved);
        setOnMouseDragged(moved);
        setOnScroll([this](ScrollEvent& event) {
            if (event.getDeltaY() != 0)
                editor_.wheel(event.getDeltaY() / event.getMultiplierY(), {event.getX(), event.getY()});
            event.consume();
        });
    }

    void Viewport::layoutChildren()
    {
        const double width = getWidth(), height = getHeight();
        view_->resizeRelocate(0, 0, width, height);
        if (over_->getWidth() != width || over_->getHeight() != height)
        {
            over_->setWidth(width);
            over_->setHeight(height);
            if (width > 0 && height > 0)
                editor_.resize(width, height);
        }
    }

    void Viewport::refresh()
    {
        view_->requestRender();
        paintLabels();
        updateCursor();
    }

    void Viewport::askColor(Vec2 pixel, std::function<void(sketch::Color)> done)
    {
        wanted_ = {pixel, std::move(done)};
        view_->requestRender();
    }

    void Viewport::updateCursor()
    {
        const auto wanted = editor_.isPicking() ? sketch::Cursor::Sample : editor_.tool().cursor();
        if (wanted == cursor_)
            return;
        cursor_ = wanted;
        setCursor(cursorFor(wanted));
    }

    Bytes Viewport::thumbnail() const
    {
        try
        {
            return picture_.rgba.empty() ? Bytes{} : encodePng(picture_);
        }
        catch (const std::exception&)
        {
            return {}; // the model matters, not its picture
        }
    }

    void Viewport::paintLabels()
    {
        const Overlay overlay = editor_.overlay();
        const Model& model = editor_.document.model();
        const Projection projection = editor_.projection();
        struct Label
        {
            LabelBox box;
            std::string text;
            bool selected;
        };
        std::vector<Label> labels;
        walk(editor_.document, editor_.camera(), editor_.surroundings, [&](const Place& place) {
            const Definition& d = model.definition(place.definition);
            const bool active = place.where == Place::Where::Active;
            for (const Id n : d.notes.ids())
                if (model.isLayerVisible(d.notes[n].layer))
                    if (const auto box = labelOf(d.notes[n], place.world, projection))
                        labels.push_back({*box, d.notes[n].text, active && editor_.document.isSelected({Entity::Kind::Note, n})});
            for (const Id n : d.dimensions.ids())
                if (model.isLayerVisible(d.dimensions[n].layer))
                    if (const auto box = labelOf(d.dimensions[n], place.world, projection, model.units))
                        labels.push_back({*box, textOf(d.dimensions[n], place.world, model.units), active && editor_.document.isSelected({Entity::Kind::Dimension, n})});
        });

        // What is empty and was empty needs no painting.
        const bool empty = overlay.dots.empty() && !overlay.tip && !overlay.rectangle && labels.empty();
        if (empty && std::exchange(overEmpty_, empty))
            return;
        overEmpty_ = empty;
        auto& g = over_->getGraphicsContext2D();
        g.clearRect(0, 0, over_->getWidth(), over_->getHeight());
        g.setTextBaseline(VPos::CENTER);
        g.setFont(text::Font::font(13));
        for (const Label& label : labels)
        {
            g.setFill(label.selected ? paint::Color::rgb(30, 90, 240) : toUi(inkOn(model.style.background)));
            double y = label.box.at.y + 9.5;
            std::size_t from = 0;
            while (from <= label.text.size())
            {
                const auto to = std::min(label.text.find('\n', from), label.text.size());
                g.fillText(label.text.substr(from, to - from), label.box.at.x + 3, y);
                y += 17;
                from = to + 1;
            }
        }
        for (const auto& dot : overlay.dots)
        {
            const auto at = projection.toPixel(dot.at);
            if (!at)
                continue;
            const double r = dot.size / 2, x = std::round(at->x), y = std::round(at->y);
            g.setFill(toUi(dot.color));
            g.setStroke(paint::Color::WHITE);
            g.setLineWidth(1.2);
            switch (dot.shape)
            {
            case Overlay::Dot::Shape::Circle:
                g.fillOval(x - r, y - r, dot.size, dot.size);
                g.strokeOval(x - r, y - r, dot.size, dot.size);
                break;
            case Overlay::Dot::Shape::Square:
                g.fillRect(x - r + 1, y - r + 1, dot.size - 2, dot.size - 2);
                g.strokeRect(x - r + 1, y - r + 1, dot.size - 2, dot.size - 2);
                break;
            case Overlay::Dot::Shape::Diamond:
                g.fillPolygon(std::vector<double>{x, x + r, x, x - r}, std::vector<double>{y - r, y, y + r, y});
                g.strokePolygon(std::vector<double>{x, x + r, x, x - r}, std::vector<double>{y - r, y, y + r, y});
                break;
            case Overlay::Dot::Shape::Cross:
                g.setStroke(toUi(dot.color));
                g.setLineWidth(2);
                g.strokeLine(x - r, y - r, x + r, y + r);
                g.strokeLine(x - r, y + r, x + r, y - r);
                break;
            }
        }
        if (overlay.rectangle)
        {
            const auto [a, b] = *overlay.rectangle;
            const double x = std::min(a.x, b.x), y = std::min(a.y, b.y), w = std::abs(a.x - b.x), h = std::abs(a.y - b.y);
            g.setFill(paint::Color::rgb(47, 111, 208, 0.10));
            g.fillRect(x, y, w, h);
            g.setStroke(paint::Color::rgb(30, 60, 130));
            g.setLineWidth(1);
            if (overlay.rectangleDashed)
                g.setLineDashes(5, 4);
            g.strokeRect(std::round(x) + 0.5, std::round(y) + 0.5, std::round(w), std::round(h));
            g.setLineDashes(std::vector<double>{});
        }
        if (overlay.tip && !overlay.tip->text.empty())
        {
            const Vec2 size = labelSize(overlay.tip->text);
            const double w = size.x + 8, h = size.y + 4;
            const double x = std::clamp(overlay.tip->at.x, 0.0, std::max(0.0, over_->getWidth() - w)), y = std::clamp(overlay.tip->at.y, 0.0, std::max(0.0, over_->getHeight() - h));
            g.setFill(paint::Color::rgb(255, 255, 232, 0.94));
            g.fillRoundRect(x, y, w, h, 6, 6);
            g.setStroke(paint::Color::rgb(120, 120, 100));
            g.setLineWidth(1);
            g.strokeRoundRect(x + 0.5, y + 0.5, w - 1, h - 1, 6, 6);
            g.setFill(paint::Color::BLACK);
            g.fillText(overlay.tip->text, x + 6, y + h / 2);
        }
    }
}
