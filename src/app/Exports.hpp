// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>

#include "app/Viewport.hpp"

/// Writes the model for other programs: asks how, asks where, and does it.
namespace sketch::app
{
    class Exports
    {
    public:
        Exports(stage::Stage& stage, Viewport& viewport, Editor& editor) : stage_(stage), viewport_(viewport), editor_(editor) {}
        /// What is to be told of how it went. @{
        std::function<void(const std::string&)> tell;
        std::function<void(const std::string& header, const std::string& text)> fail;
        /// @}

        /// @param model the file of the model, beside which the others are at first; empty if it has none yet
        void picture(const std::filesystem::path& model);
        void obj(const std::filesystem::path& model);
        void gltf(const std::filesystem::path& model);

    private:
        [[nodiscard]] bool ask(const std::string& title, const std::shared_ptr<Node>& content, std::shared_ptr<Node> focus = {});
        /// The model, or what is selected of it.
        [[nodiscard]] Model content(bool selectionOnly) const;
        void write(const std::string& title, const std::string& kind, const std::vector<std::string>& extensions, const std::filesystem::path& model,
                   const std::function<std::vector<std::pair<std::string, Bytes>>(const std::filesystem::path&)>& make);

        stage::Stage& stage_;
        Viewport& viewport_;
        Editor& editor_;
        // What was chosen the last time.
        int width_ = 0;
        bool smooth_ = true, transparent_ = false;
        int unit_ = 2;
        bool yUp_ = true, triangles_ = false, bothSides_ = false, objEdges_ = false, gltfEdges_ = false;
    };
}
