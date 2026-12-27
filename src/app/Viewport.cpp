// SPDX-License-Identifier: MIT
#include "app/Viewport.hpp"

#include "CNAUI/geometry/VPos.hpp"
#include "CNAUI/scene/SnapshotParameters.hpp"
#include "CNAUI/scene/input/InputMethodRequests.hpp"
#include "CNAUI/scene/image/PixelFormat.hpp"
#include "CNAUI/scene/image/PixelReader.hpp"
#include "CNAUI/scene/image/WritableImage.hpp"
#include "CNAUI/scene/text/Font.hpp"
#include "CNAUI/scene/text/Text.hpp"
#include "app/Icons.hpp"

#include <map>
#include <numbers>
#include <tuple>
#include <utility>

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

    namespace
    {
        text::Font fontOf(const std::string& family, double size) { return family.empty() ? text::Font::font(size) : text::Font::font(family, size); }

        /// The width of a line of letters. The same ones are asked for again and again.
        double widthOf(const std::string& line, double height, const std::string& family)
        {
            static std::map<std::tuple<std::string, double, std::string>, double> known;
            if (known.size() > 5000)
                known.clear();
            const auto [at, isNew] = known.try_emplace({line, height, family}, 0);
            if (isNew)
            {
                text::Text measured(line);
                measured.setFont(fontOf(family, height));
                at->second = measured.getLayoutBounds().getWidth();
            }
            return at->second;
        }
    }

    Viewport::Viewport(Editor& editor) : editor_(editor), view_(std::make_shared<cna::CnaView>()), over_(std::make_shared<canvas::Canvas>(100, 100))
    {
        measureLinesWith(widthOf);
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
                if (const auto [shot, done] = std::exchange(shot_, decltype(shot_)()); done)
                {
                    sketch::Image image;
                    std::string reason;
                    try
                    {
                        image = draw(device, shot);
                    }
                    catch (const std::exception& error)
                    {
                        reason = error.what();
                    }
                    application::Platform::runLater([this, shot, done, image = std::move(image), reason]() mutable {
                        if (reason.empty())
                            putNotes(image, shot);
                        done(std::move(image), reason);
                    });
                }
                Picture picture{editor_.document, editor_.shapes(), editor_.camera(), editor_.surroundings, &overlay, height / std::max(1.0, getHeight()), editor_.isSelectionMarked()};
                picture.photo = editor_.photoOf(picture.camera);
                picture.boxesOnly = boxesOnly;
                picture.model = editor_.modelWhileMatching || !editor_.isMatchingPhoto();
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
            const bool wasWriting = endWriting_ != nullptr;
            requestFocus();
            if (wasWriting)
            {
                // A click beside the text ends it and does nothing else.
                if (const auto last = endWriting_)
                    last(true);
                endsWriting_ = true;
                event.consume();
                return;
            }
            const Vec2 at{event.getX(), event.getY()};
            if (event.getButton() == MouseButton::PRIMARY)
            {
                // The second press is told as one before the double click, as the tools expect it.
                editor_.mouseDown(at, modifiersOf(event));
            }
            else if (event.getButton() == MouseButton::MIDDLE)
                editor_.middleDown(at, modifiersOf(event), event.getClickCount());
            event.consume();
        });
        setOnMouseReleased([this](MouseEvent& event) {
            if (std::exchange(endsWriting_, false))
            {
                event.consume();
                return;
            }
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

    void Viewport::write(Vec2 pixel, const std::string& present, bool lines, std::function<void(std::optional<std::string>)> done)
    {
        if (endWriting_)
            endWriting_(true);
        writing_ = std::make_shared<TextArea>(present);
        writing_->setManaged(false);
        writing_->setStyle("-fx-font-size: 13px; -fx-padding: 0;");
        getChildren().add(writing_);
        const auto fit = [this, pixel, area = writing_.get()] {
            const Vec2 size = labelSize(area->getText());
            const double width = std::min(getWidth(), std::max(120.0, size.x + 40)), height = std::min(getHeight(), size.y + 16);
            area->resizeRelocate(std::clamp(pixel.x, 0.0, getWidth() - width), std::clamp(pixel.y, 0.0, getHeight() - height), width, height);
        };
        fit();
        endWriting_ = [this, area = writing_, present, done = std::move(done)](bool keep) {
            endWriting_ = {}; // first: taking the focus away asks for the end once more
            std::string text = area->getText();
            while (text.ends_with('\n'))
                text.pop_back();
            // Not now: this may be in the middle of an event of the area.
            application::Platform::runLater([this, area, text, keep, done] {
                getChildren().remove(area);
                if (writing_ == area)
                    writing_.reset();
                requestFocus();
                done(keep ? std::optional(text) : std::nullopt);
            });
        };
        const auto end = [this](bool keep) {
            if (const auto last = endWriting_)
                last(keep);
        };
        writing_->textProperty().addListener([fit](const auto&, const std::string&, const std::string&) { fit(); });
        writing_->addEventFilter(KeyEvent::KEY_PRESSED, [end, lines, present, area = writing_.get()](KeyEvent& event) {
            bool enter = event.getCode() == KeyCode::ENTER && !event.isShiftDown();
            const bool escape = event.getCode() == KeyCode::ESCAPE;
            if (const std::string text = area->getText(); enter && lines && !event.isShortcutDown())
                enter = text == present || text.empty() || (text.ends_with('\n') && area->getCaretPosition() == area->getLength());
            if (!enter && !escape)
                return;
            event.consume();
            end(enter);
        });
        writing_->addEventHandler(MouseEvent::ANY, [](MouseEvent& event) { event.consume(); });
        application::Platform::runLater([area = writing_, end] {
            area->requestFocus();
            area->selectAll();
            area->focusedProperty().addListener([end](const auto&, const bool&, const bool& focused) {
                if (!focused)
                    end(true);
            });
        });
    }

    void Viewport::askColor(Vec2 pixel, std::function<void(sketch::Color)> done)
    {
        wanted_ = {pixel, std::move(done)};
        view_->requestRender();
    }

    void Viewport::take(const Shot& shot, std::function<void(sketch::Image, std::string)> done)
    {
        if (failed_)
        {
            done({}, "The 3D view cannot be drawn.");
            return;
        }
        shot_ = {shot, std::move(done)};
        view_->requestRender();
    }

    sketch::Image Viewport::draw(Microsoft::Xna::Framework::Graphics::GraphicsDevice& device, const Shot& shot)
    {
        // Twice as large takes four times the memory; pictures that are huge anyway do without.
        constexpr std::int64_t MOST_PIXELS = 72'000'000;
        const int times = shot.smooth && std::int64_t{4} * shot.width * shot.height <= MOST_PIXELS ? 2 : 1;
        const int width = shot.width * times, height = shot.height * times;
        Picture picture{editor_.document, editor_.shapes(), shot.camera.value_or(editor_.camera()), editor_.surroundings, nullptr, height / std::max(1.0, getHeight()), false};
        picture.photo = editor_.photoOf(picture.camera);
        const auto drawn = [&] {
            sketch::Image image = renderer_.snapshot(device, width, height, picture);
            return times == 1 ? image : resized(image, shot.width, shot.height);
        };
        if (!shot.transparent)
        {
            sketch::Image image = drawn();
            for (std::size_t i = 3; i < image.rgba.size(); i += 4)
                image.rgba[i] = 255;
            return image;
        }
        // What is the same before white and before black is solid; what differs by all of it is not there.
        picture.behind = sketch::Color{255, 255, 255, 255};
        const sketch::Image white = drawn();
        picture.behind = sketch::Color{0, 0, 0, 255};
        sketch::Image image = drawn();
        for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
        {
            int through = 0;
            for (std::size_t k = 0; k < 3; ++k)
                through = std::max(through, white.rgba[i + k] - image.rgba[i + k]);
            const int solid = 255 - through;
            for (std::size_t k = 0; k < 3; ++k)
                image.rgba[i + k] = solid == 0 ? 0 : static_cast<std::uint8_t>(std::min(255, image.rgba[i + k] * 255 / solid));
            image.rgba[i + 3] = static_cast<std::uint8_t>(solid);
        }
        return image;
    }

    void Viewport::putNotes(sketch::Image& image, const Shot& shot)
    {
        // As large as they are in the view, compared to its height.
        const double scale = shot.height / std::max(1.0, getHeight());
        const std::vector<Label> notes = labels({shot.width / scale, shot.height / scale}, shot.camera.value_or(editor_.camera()));
        if (notes.empty())
            return;
        // In pieces, because CNAUI draws them into targets that must not be too large.
        constexpr int PIECE = 2048;
        for (int top = 0; top < shot.height; top += PIECE)
            for (int left = 0; left < shot.width; left += PIECE)
            {
                const int width = std::min(PIECE, shot.width - left), height = std::min(PIECE, shot.height - top);
                auto sheet = std::make_shared<canvas::Canvas>(width, height);
                auto& g = sheet->getGraphicsContext2D();
                g.translate(-left, -top);
                g.scale(scale, scale);
                paintNotes(g, notes, false);
                SnapshotParameters parameters;
                parameters.setFill(paint::Color::TRANSPARENT);
                parameters.setViewport(geometry::Rectangle2D(0, 0, width, height));
                const auto over = sheet->snapshot(parameters);
                std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
                over->getPixelReader()->getPixels(0, 0, width, height, image::PixelFormat::getIntArgbInstance(), std::span<std::uint32_t>(pixels), width);
                for (std::size_t i = 0; i < pixels.size(); ++i)
                {
                    const std::uint32_t a = pixels[i] >> 24U;
                    if (a == 0)
                        continue;
                    const std::size_t x = static_cast<std::size_t>(left) + i % static_cast<std::size_t>(width), y = static_cast<std::size_t>(top) + i / static_cast<std::size_t>(width);
                    std::uint8_t* const to = &image.rgba[(y * static_cast<std::size_t>(shot.width) + x) * 4];
                    const std::uint32_t under = to[3] * (255 - a) / 255, sum = a + under;
                    for (int k = 0; k < 3; ++k)
                        to[k] = static_cast<std::uint8_t>((((pixels[i] >> (16U - 8U * static_cast<unsigned>(k))) & 255U) * a + to[k] * under) / sum);
                    to[3] = static_cast<std::uint8_t>(sum);
                }
            }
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

    std::vector<Viewport::Label> Viewport::labels(Vec2 size, const sketch::Camera& camera) const
    {
        const Model& model = editor_.document.model();
        const Projection projection(camera, size.x, size.y);
        std::vector<Label> all;
        walk(editor_.document, camera, editor_.surroundings, [&](const Place& place) {
            const Definition& d = model.definition(place.definition);
            const bool active = place.where == Place::Where::Active;
            for (const Id n : d.notes.ids())
                if (isShown(model, d.notes[n]))
                    if (const auto box = labelOf(d.notes[n], place.world, projection, model.notation))
                        all.push_back({*box, d.notes[n].text, active && editor_.document.isSelected({Entity::Kind::Note, n}), d.notes[n].writing(model.notation)});
            for (const Id n : d.dimensions.ids())
                if (isShown(model, d.dimensions[n]))
                    if (const auto box = labelOf(d.dimensions[n], place.world, projection, model))
                        all.push_back({*box, textOf(d.dimensions[n], place.world, model.units), active && editor_.document.isSelected({Entity::Kind::Dimension, n}), d.dimensions[n].writing(model.notation)});
        });
        return all;
    }

    void Viewport::paintNotes(canvas::GraphicsContext& g, const std::vector<Label>& all, bool withSelection) const
    {
        g.setTextBaseline(VPos::CENTER);
        for (const Label& label : all)
        {
            g.save();
            g.setFont(fontOf(label.writing.font, label.writing.size));
            if (label.box.angle != 0)
            {
                const Vec2 middle = label.box.middle();
                g.translate(middle.x, middle.y);
                g.rotate(label.box.angle * 180 / std::numbers::pi);
                g.translate(-middle.x, -middle.y);
            }
            const double line = std::round(label.writing.size * 17.0 / 13);
            g.setFill(label.selected && withSelection ? paint::Color::rgb(30, 90, 240) : toUi(label.writing.color.value_or(inkOn(editor_.document.model().style.background))));
            double y = label.box.at.y + 1 + line / 2;
            std::size_t from = 0;
            while (from <= label.text.size())
            {
                const auto to = std::min(label.text.find('\n', from), label.text.size());
                const std::string text = label.text.substr(from, to - from);
                const double room = label.box.toRight ? label.box.size.x - labelSize(text, label.writing.size, label.writing.font).x : 0;
                g.fillText(text, label.box.at.x + 3 + room, y);
                y += line;
                from = to + 1;
            }
            g.restore();
        }
    }

    void Viewport::paintLabels()
    {
        const Overlay overlay = editor_.overlay();
        const Projection projection = editor_.projection();
        const std::vector<Label> notes = labels(editor_.size(), editor_.camera());

        // What is empty and was empty needs no painting.
        const bool empty = overlay.dots.empty() && !overlay.tip && !overlay.rectangle && notes.empty();
        if (empty && std::exchange(overEmpty_, empty))
            return;
        overEmpty_ = empty;
        auto& g = over_->getGraphicsContext2D();
        g.clearRect(0, 0, over_->getWidth(), over_->getHeight());
        paintNotes(g, notes, true);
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
            const double w = std::ceil(size.x) + 6, h = size.y + 4;
            const double x = std::clamp(overlay.tip->at.x, 0.0, std::max(0.0, over_->getWidth() - w)), y = std::clamp(overlay.tip->at.y, 0.0, std::max(0.0, over_->getHeight() - h));
            g.setFont(text::Font::font(13));
            g.setTextBaseline(VPos::CENTER);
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
