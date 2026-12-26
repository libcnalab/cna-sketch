// SPDX-License-Identifier: MIT
#include "app/ColorEditor.hpp"

#include <cmath>
#include <numbers>

#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/image/WritableImage.hpp"
#include "CNAUI/scene/shape/Circle.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"

namespace sketch::app
{
    std::shared_ptr<image::Image> toUi(const sketch::Image& picture)
    {
        auto result = std::make_shared<image::WritableImage>(picture.width, picture.height);
        std::vector<std::uint32_t> pixels;
        pixels.reserve(picture.rgba.size() / 4);
        for (std::size_t i = 0; i + 3 < picture.rgba.size(); i += 4)
            pixels.push_back(std::uint32_t{picture.rgba[i + 3]} << 24U | std::uint32_t{picture.rgba[i]} << 16U | std::uint32_t{picture.rgba[i + 1]} << 8U | picture.rgba[i + 2]);
        result->getPixelWriter()->setPixels(0, 0, picture.width, picture.height, image::PixelFormat::getIntArgbInstance(), std::span<const std::uint32_t>(pixels), 0, picture.width);
        return result;
    }

    // ---- a bar -------------------------------------------------------------------------------------

    Track::Track(double value, std::function<Color(double)> colors, std::function<void(double)> change)
        : value_(value), colors_(std::move(colors)), change_(std::move(change)), strip_(std::make_shared<image::ImageView>()), mark_(std::make_shared<shape::Rectangle>(5, 18))
    {
        setMinSize(40, 18);
        setPrefSize(120, 18);
        setMaxHeight(18);
        auto& mark = static_cast<shape::Rectangle&>(*mark_);
        mark.setFill(paint::Color::WHITE);
        mark.setStroke(paint::Color::rgb(40, 40, 40));
        mark_->setManaged(false);
        strip_->setManaged(false);
        getChildren().addAll(strip_, mark_);
        recolor();
        const auto set = [this](MouseEvent& event) {
            if (event.isPrimaryButtonDown())
                take(event.getX());
            event.consume();
        };
        setOnMousePressed(set);
        setOnMouseDragged(set);
    }

    void Track::recolor()
    {
        constexpr int MANY = 64;
        sketch::Image strip{MANY, 1, {}};
        for (int i = 0; i < MANY; ++i)
        {
            const Color c = colors_((i + 0.5) / MANY);
            strip.rgba.insert(strip.rgba.end(), {c.r, c.g, c.b, 255});
        }
        static_cast<image::ImageView&>(*strip_).setImage(toUi(strip));
    }

    void Track::show(double value)
    {
        value_ = value;
        requestLayout();
    }

    void Track::take(double x)
    {
        show(std::clamp((x - 3) / std::max(1.0, getWidth() - 6), 0.0, 1.0));
        change_(value_);
    }

    void Track::layoutChildren()
    {
        auto& strip = static_cast<image::ImageView&>(*strip_);
        strip.setFitWidth(std::max(1.0, getWidth()));
        strip.setFitHeight(12);
        strip.relocate(0, 3);
        mark_->relocate(value_ * (getWidth() - 6), 0);
    }

    // ---- the whole ---------------------------------------------------------------------------------

    const std::vector<std::string>& ColorEditor::modeNames()
    {
        static const std::vector<std::string> names{"Color Wheel", "HLS", "HSB", "RGB"};
        return names;
    }

    ColorEditor::ColorEditor(Mode mode, Color color, double hue, std::function<void(Color, double)> change) : VBox(5), mode_(mode), change_(std::move(change))
    {
        if (mode == Mode::Rgb)
            parts_ = {color.r / 255.0, color.g / 255.0, color.b / 255.0};
        else if (mode == Mode::Hls)
        {
            const Hls c = toHls(color);
            parts_ = {(c.s > 0 ? c.h : hue) / 360, c.l, c.s};
        }
        else
        {
            const Hsb c = toHsb(color);
            parts_ = {(c.s > 0 ? c.h : hue) / 360, c.s, c.b};
        }
        mode == Mode::Wheel ? buildWheel() : buildBars();
    }

    Color ColorEditor::made() const
    {
        const auto byte = [](double v) { return static_cast<std::uint8_t>(std::lround(v * 255)); };
        if (mode_ == Mode::Rgb)
            return {byte(parts_[0]), byte(parts_[1]), byte(parts_[2]), 255};
        return mode_ == Mode::Hls ? fromHls({parts_[0] * 360, parts_[1], parts_[2]}) : fromHsb({parts_[0] * 360, parts_[1], parts_[2]});
    }

    void ColorEditor::put(std::size_t part, double value)
    {
        parts_[part] = std::clamp(value, 0.0, 1.0);
        update(part);
        change_(made(), mode_ == Mode::Rgb ? toHsb(made()).h : parts_[0] * 360);
    }

    void ColorEditor::update(std::size_t except)
    {
        const std::size_t first = mode_ == Mode::Wheel ? 2 : 0;
        for (std::size_t i = 0; i < tracks_.size(); ++i)
        {
            tracks_[i]->show(parts_[first + i]);
            if (first + i != except)
                tracks_[i]->recolor();
        }
        const double most = mode_ == Mode::Rgb ? 255 : 100;
        for (std::size_t i = 0; i < numbers_.size(); ++i)
            numbers_[i]->setText(std::to_string(std::lround(parts_[i] * (i == 0 && mode_ != Mode::Rgb ? 360 : most))));
        if (updateWheel_)
            updateWheel_();
    }

    void ColorEditor::buildWheel()
    {
        constexpr int SIZE = 150;
        constexpr double HALF = SIZE / 2.0;
        // The wheel in full brightness; a black disc over it takes the brightness away.
        static const auto picture = [] {
            sketch::Image wheel{SIZE * 2, SIZE * 2, {}};
            for (int y = 0; y < SIZE * 2; ++y)
                for (int x = 0; x < SIZE * 2; ++x)
                {
                    const double dx = (x + 0.5) / SIZE - 1, dy = 1 - (y + 0.5) / SIZE, r = std::hypot(dx, dy);
                    const Color c = fromHsb({std::atan2(dy, dx) * 180 / std::numbers::pi, std::min(1.0, r), 1});
                    wheel.rgba.insert(wheel.rgba.end(), {c.r, c.g, c.b, static_cast<std::uint8_t>(std::clamp((1 - r) * SIZE + 0.5, 0.0, 1.0) * 255)});
                }
            return toUi(wheel);
        }();
        auto pane = std::make_shared<Pane>();
        pane->setMinSize(SIZE, SIZE);
        pane->setPrefSize(SIZE, SIZE);
        pane->setMaxSize(SIZE, SIZE);
        auto wheel = std::make_shared<image::ImageView>(picture);
        wheel->setFitWidth(SIZE);
        wheel->setFitHeight(SIZE);
        auto shade = std::make_shared<shape::Circle>(HALF, HALF, HALF);
        auto mark = std::make_shared<shape::Circle>(HALF, HALF, 5);
        mark->setFill(paint::Color::TRANSPARENT);
        mark->setStroke(paint::Color::WHITE);
        mark->setStrokeWidth(2);
        auto ring = std::make_shared<shape::Circle>(HALF, HALF, 6.5);
        ring->setFill(paint::Color::TRANSPARENT);
        ring->setStroke(paint::Color::rgb(30, 30, 30));
        for (const std::shared_ptr<Node>& node : std::initializer_list<std::shared_ptr<Node>>{wheel, shade, ring, mark})
        {
            node->setMouseTransparent(true);
            node->setManaged(false);
            pane->getChildren().add(node);
        }
        updateWheel_ = [this, shade = shade.get(), mark = mark.get(), ring = ring.get()] {
            shade->setFill(paint::Color::rgb(0, 0, 0, 1 - parts_[2]));
            const double a = parts_[0] * 2 * std::numbers::pi, x = HALF + parts_[1] * HALF * std::cos(a), y = HALF - parts_[1] * HALF * std::sin(a);
            for (shape::Circle* c : {mark, ring})
            {
                c->setCenterX(x);
                c->setCenterY(y);
            }
        };
        updateWheel_();
        const auto set = [this](MouseEvent& event) {
            if (event.isPrimaryButtonDown())
            {
                const double x = (event.getX() - HALF) / HALF, y = (HALF - event.getY()) / HALF, h = std::atan2(y, x) / (2 * std::numbers::pi);
                parts_[0] = h - std::floor(h);
                put(1, std::hypot(x, y));
            }
            event.consume();
        };
        pane->setOnMousePressed(set);
        pane->setOnMouseDragged(set);
        auto bright = std::make_shared<Track>(parts_[2], [this](double v) { return fromHsb({parts_[0] * 360, parts_[1], v}); }, [this](double v) { put(2, v); });
        tracks_.push_back(bright);
        auto middle = std::make_shared<StackPane>();
        middle->getChildren().add(pane);
        getChildren().addAll(middle, bright);
    }

    void ColorEditor::buildBars()
    {
        static constexpr const char* names[][3] = {{}, {"H", "L", "S"}, {"H", "S", "B"}, {"R", "G", "B"}};
        for (std::size_t i = 0; i < 3; ++i)
        {
            const double most = mode_ == Mode::Rgb ? 255 : i == 0 ? 360 : 100;
            auto track = std::make_shared<Track>(
                parts_[i],
                [this, i](double v) {
                    // A hue alone is shown pure, else a gray would have none to choose from.
                    if (i == 0 && mode_ != Mode::Rgb)
                        return fromHsb({v * 360, 1, 1});
                    const auto kept = parts_[i];
                    parts_[i] = v;
                    const Color c = made();
                    parts_[i] = kept;
                    return c;
                },
                [this, i](double v) { put(i, v); });
            auto number = std::make_shared<TextField>(std::to_string(std::lround(parts_[i] * most)));
            number->setPrefWidth(48);
            number->setMinWidth(48);
            number->setOnAction([this, i, most, number = number.get()] {
                if (const auto value = parseNumber(number->getText()))
                    put(i, *value / most);
            });
            auto label = std::make_shared<Label>(names[static_cast<int>(mode_)][i]);
            label->setMinWidth(14);
            auto row = std::make_shared<HBox>(6);
            row->setAlignment(Pos::CENTER_LEFT);
            HBox::setHgrow(track, Priority::ALWAYS);
            track->setMaxWidth(100000);
            row->getChildren().addAll(label, track, number);
            getChildren().add(row);
            tracks_.push_back(track);
            numbers_.push_back(number);
        }
    }
}
