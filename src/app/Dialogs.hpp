// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>

#include "CNAUI/scene/control/ComboBox.hpp"
#include "app/Ui.hpp"
#include "core/Commands.hpp"
#include "core/Lettering.hpp"
#include "core/ObjImport.hpp"
#include "core/Units.hpp"

/// Windows that ask for a few things before something is done.
namespace sketch::app::dialogs
{
    /// @name Parts
    /// @{
    [[nodiscard]] std::shared_ptr<CheckBox> option(const std::string& text, bool value);
    [[nodiscard]] std::shared_ptr<HBox> line(const std::string& label, const std::shared_ptr<Node>& control, const std::string& after = {});
    [[nodiscard]] std::shared_ptr<ComboBox<std::string>> choice(const std::vector<std::string>& names, int chosen);
    [[nodiscard]] int chosenIn(const ComboBox<std::string>& box);
    /// Shows them until the user agrees or not. Return means OK, wherever the focus is not on a text.
    [[nodiscard]] bool ask(stage::Window& owner, const std::string& title, const std::shared_ptr<Node>& content, std::shared_ptr<Node> focus = {});
    /// What a picture that is imported is to be.
    enum class PictureUse { Picture, Texture, Photo };
    [[nodiscard]] std::optional<PictureUse> askPictureUse(stage::Window& owner);
    /// The lengths that a unit of another program's file may have.
    [[nodiscard]] const std::vector<std::pair<std::string, double>>& units();
    /// @}

    /// What was chosen the last time is offered again. @{
    [[nodiscard]] std::optional<lettering::Options> askText(stage::Window& owner, const Units& units);
    [[nodiscard]] std::optional<imports::ObjOptions> askObj(stage::Window& owner, const std::string& title, bool& yUp);
    /// How ground is made of a file with heights.
    [[nodiscard]] std::optional<imports::GroundOptions> askGround(stage::Window& owner);
    /// @param said what the file says about its unit, in millimetres
    [[nodiscard]] std::optional<imports::DxfOptions> askDxf(stage::Window& owner, std::optional<double> said);
    [[nodiscard]] std::optional<commands::SceneParts> askSceneParts(stage::Window& owner, std::size_t scenes);
    /// @}
}
