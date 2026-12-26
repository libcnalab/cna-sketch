// SPDX-License-Identifier: MIT
#pragma once

#include "CNAUI/scene/image/Image.hpp"
#include "app/Ui.hpp"
#include "core/Colors.hpp"
#include "core/Image.hpp"
#include "core/Units.hpp"

namespace sketch::app
{
    [[nodiscard]] std::shared_ptr<image::Image> toUi(const sketch::Image& picture);

    /// A bar on which one value is set with the mouse, over the colours that it leads to.
    class Track final : public Pane
    {
    public:
        /// @param value from 0 to 1
        Track(double value, std::function<Color(double)> colors, std::function<void(double)> change);
        void show(double value);
        /// The colours are others now.
        void recolor();

    protected:
        void layoutChildren() override;

    private:
        void take(double x);
        double value_;
        std::function<Color(double)> colors_;
        std::function<void(double)> change_;
        std::shared_ptr<Node> strip_, mark_;
    };

    /// Chooses a colour on a wheel or by three numbers. The alpha of the colour is not touched.
    class ColorEditor final : public VBox
    {
    public:
        enum class Mode { Wheel, Hls, Hsb, Rgb };
        static const std::vector<std::string>& modeNames();
        /// @param hue is kept for colours that have none, as gray
        ColorEditor(Mode mode, Color color, double hue, std::function<void(Color, double hue)> change);

    private:
        struct Part;
        [[nodiscard]] Color made() const;
        void put(std::size_t part, double value);
        void update(std::size_t except);
        void buildWheel();
        void buildBars();
        Mode mode_;
        std::array<double, 3> parts_{}; ///< each from 0 to 1
        std::function<void(Color, double)> change_;
        std::vector<std::shared_ptr<Track>> tracks_;
        std::vector<std::shared_ptr<TextField>> numbers_;
        std::function<void()> updateWheel_;
    };
}
