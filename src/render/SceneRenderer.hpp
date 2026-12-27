// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <string>

#include "core/Image.hpp"
#include "tools/Tool.hpp"
#include "tools/View.hpp"

namespace Microsoft::Xna::Framework::Graphics
{
    class GraphicsDevice;
}

namespace sketch
{
    /// What is to be seen, and from where.
    struct Picture
    {
        const Document& document;
        Shapes& shapes;
        Camera camera;
        Surroundings surroundings;
        const Overlay* overlay = nullptr;
        double scale = 1;       ///< pixels of the target for one of the user interface
        bool selection = true;  ///< whether to show what is selected
        bool boxesOnly = false; ///< selected groups and components show only the box around them
        /// The target gets only this much of the picture, in pixels from its upper left corner.
        struct Part
        {
            int x = 0, y = 0, width = 0, height = 0;
        };
        std::optional<Part> part = {};
        const PhotoMatch* photo = nullptr; ///< that the camera is matched to
        bool model = true;                 ///< whether to show more than that
        std::optional<Color> behind = {}; ///< instead of the background, the sky and the watermarks behind the model
    };

    /// Draws the model with CNA into whatever target is bound. It keeps buffers for the definitions it has seen.
    class SceneRenderer
    {
    public:
        SceneRenderer();
        ~SceneRenderer();
        SceneRenderer(const SceneRenderer&) = delete;
        SceneRenderer& operator=(const SceneRenderer&) = delete;

        /// @param width of the whole picture, also where only a part of it is drawn
        /// Throws std::runtime_error when the device cannot draw this at all.
        void draw(Microsoft::Xna::Framework::Graphics::GraphicsDevice& device, int width, int height, const Picture& picture);
        /// A picture of the model by itself, for thumbnails and exports. It may be larger than the targets of the device.
        [[nodiscard]] Image snapshot(Microsoft::Xna::Framework::Graphics::GraphicsDevice& device, int width, int height, const Picture& picture);
        /// Frees everything that belongs to the device, before it goes.
        void release();

    private:
        struct Device;
        std::unique_ptr<Device> device_;
    };
}
