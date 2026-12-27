// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CNAUI/application/Application.hpp"
#include "CNAUI/application/Platform.hpp"
#include "CNAUI/geometry/Insets.hpp"
#include "CNAUI/geometry/Pos.hpp"
#include "CNAUI/scene/Cursor.hpp"
#include "CNAUI/scene/Scene.hpp"
#include "CNAUI/scene/control/Alert.hpp"
#include "CNAUI/scene/control/Button.hpp"
#include "CNAUI/scene/control/ButtonType.hpp"
#include "CNAUI/scene/control/CheckBox.hpp"
#include "CNAUI/scene/control/CheckMenuItem.hpp"
#include "CNAUI/scene/control/ContextMenu.hpp"
#include "CNAUI/scene/control/Label.hpp"
#include "CNAUI/scene/control/Menu.hpp"
#include "CNAUI/scene/control/MenuBar.hpp"
#include "CNAUI/scene/control/MenuItem.hpp"
#include "CNAUI/scene/control/Separator.hpp"
#include "CNAUI/scene/control/SeparatorMenuItem.hpp"
#include "CNAUI/scene/control/TextArea.hpp"
#include "CNAUI/scene/control/TextField.hpp"
#include "CNAUI/scene/control/ToggleButton.hpp"
#include "CNAUI/scene/control/ToolBar.hpp"
#include "CNAUI/scene/control/Tooltip.hpp"
#include "CNAUI/scene/input/KeyCode.hpp"
#include "CNAUI/scene/input/KeyCombination.hpp"
#include "CNAUI/scene/input/KeyEvent.hpp"
#include "CNAUI/scene/input/MouseEvent.hpp"
#include "CNAUI/scene/input/ScrollEvent.hpp"
#include "CNAUI/scene/layout/BorderPane.hpp"
#include "CNAUI/scene/layout/HBox.hpp"
#include "CNAUI/scene/layout/Priority.hpp"
#include "CNAUI/scene/layout/Region.hpp"
#include "CNAUI/scene/layout/StackPane.hpp"
#include "CNAUI/scene/layout/VBox.hpp"
#include "CNAUI/scene/paint/Color.hpp"
#include "CNAUI/stage/Stage.hpp"
#include "core/Model.hpp"

namespace sketch::app
{
    using namespace cnaui;
    using namespace cnaui::geometry;
    using namespace cnaui::scene;
    using namespace cnaui::scene::control;
    using namespace cnaui::scene::input;
    using namespace cnaui::scene::layout;

    inline constexpr const char* APP_NAME = "CNA Sketch";

    [[nodiscard]] inline paint::Color toUi(sketch::Color c) { return paint::Color::rgb(c.r, c.g, c.b, c.a / 255.0); }
    [[nodiscard]] inline sketch::Color fromUi(const paint::Color& c)
    {
        const auto part = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
        return {part(c.getRed()), part(c.getGreen()), part(c.getBlue()), part(c.getOpacity())};
    }
}
