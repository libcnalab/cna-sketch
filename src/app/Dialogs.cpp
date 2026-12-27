// SPDX-License-Identifier: MIT
#include "app/Dialogs.hpp"

#include <algorithm>

#include "CNAUI/scene/control/DialogPane.hpp"
#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/TextArea.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"

namespace sketch::app::dialogs
{
    std::shared_ptr<CheckBox> option(const std::string& text, bool value)
    {
        auto box = std::make_shared<CheckBox>(text);
        box->setMinWidth(Region::USE_PREF_SIZE);
        box->setSelected(value);
        return box;
    }

    std::shared_ptr<HBox> line(const std::string& label, const std::shared_ptr<Node>& control, const std::string& after)
    {
        auto name = std::make_shared<Label>(label);
        name->setMinWidth(70);
        auto row = std::make_shared<HBox>(8);
        row->setAlignment(Pos::CENTER_LEFT);
        row->getChildren().addAll(name, control);
        if (!after.empty())
            row->getChildren().add(std::make_shared<Label>(after));
        return row;
    }

    std::shared_ptr<ComboBox<std::string>> choice(const std::vector<std::string>& names, int chosen)
    {
        auto box = std::make_shared<ComboBox<std::string>>();
        for (const auto& one : names)
            box->getItems().add(one);
        box->getSelectionModel()->select(std::clamp(chosen, 0, std::max(0, static_cast<int>(names.size()) - 1)));
        return box;
    }

    int chosenIn(const ComboBox<std::string>& box) { return std::max(0, const_cast<ComboBox<std::string>&>(box).getSelectionModel()->getSelectedIndex()); }

    bool ask(stage::Window& owner, const std::string& title, const std::shared_ptr<Node>& content, std::shared_ptr<Node> focus)
    {
        Alert alert(Alert::AlertType::NONE, "", ButtonType::OK, ButtonType::CANCEL);
        alert.initOwner(&owner);
        alert.setTitle(title);
        alert.setHeaderText("");
        auto name = std::make_shared<Label>(title);
        name->setStyle("-fx-font-weight: bold; -fx-font-size: 1.15em;");
        auto all = std::make_shared<VBox>(10);
        all->getChildren().addAll(name, content);
        alert.getDialogPane()->setContent(all);
        const auto ok = alert.getDialogPane()->lookupButton(ButtonType::OK);
        if (!focus)
            focus = ok;
        // A box to check or a choice is changed with the space bar; Return would do the same instead of ending the dialog.
        const auto returns = alert.getDialogPane()->addEventFilter(input::KeyEvent::KEY_PRESSED, [weak = std::weak_ptr(ok)](input::KeyEvent& event) {
            const auto last = std::dynamic_pointer_cast<Button>(weak.lock());
            if (event.getCode() != input::KeyCode::ENTER || !last || !last->getScene())
                return;
            const Node* at = last->getScene()->getFocusOwner();
            if (dynamic_cast<const CheckBox*>(at) || dynamic_cast<const RadioButton*>(at))
            {
                event.consume();
                last->fire();
            }
        });
        application::Platform::runLater([focus] {
            if (focus)
                focus->requestFocus();
        });
        return alert.showAndWait() == ButtonType::OK;
    }

    const std::vector<std::pair<std::string, double>>& units()
    {
        static const std::vector<std::pair<std::string, double>> all{{"Millimeters", 1}, {"Centimeters", 10}, {"Meters", 1000}, {"Inches", 25.4}, {"Feet", 304.8}};
        return all;
    }

    std::optional<lettering::Options> askText(stage::Window& owner, const Units& units)
    {
        static lettering::Options last;
        static std::string family;
        const auto& families = lettering::families();
        if (families.empty())
        {
            Alert alert(Alert::AlertType::WARNING, "No fonts are installed where the program looks for them.", ButtonType::OK);
            alert.initOwner(&owner);
            alert.showAndWait();
            return std::nullopt;
        }
        std::vector<std::string> names;
        for (const auto& one : families)
            names.push_back(one.name);
        const auto position = [&](const std::string& name) { return static_cast<int>(std::ranges::find(names, name) - names.begin()); };
        int start = position(family);
        for (const char* usual : {"Arial", "Liberation Sans", "DejaVu Sans"})
            if (start >= static_cast<int>(names.size()))
                start = position(usual);
        if (start >= static_cast<int>(names.size()))
            start = 0;

        auto text = std::make_shared<TextArea>(last.text.empty() ? "Text" : last.text);
        text->setPrefRowCount(3);
        text->setPrefColumnCount(30);
        auto font = choice(names, start);
        font->setPrefWidth(220);
        auto style = std::make_shared<ComboBox<std::string>>();
        style->setPrefWidth(130);
        const auto fill = [&families, style = style.get()](int at) {
            style->getItems().clear();
            for (const auto& one : families[static_cast<std::size_t>(at)].styles)
                style->getItems().add(one.name);
            style->getSelectionModel()->select(0);
        };
        fill(start);
        for (int i = 0; i < static_cast<int>(families[static_cast<std::size_t>(start)].styles.size()); ++i)
            if (families[static_cast<std::size_t>(start)].styles[static_cast<std::size_t>(i)].name == last.font.name)
                style->getSelectionModel()->select(i);
        font->setOnAction([fill, font = font.get()] { fill(chosenIn(*font)); });
        auto align = choice({"Left", "Center", "Right"}, static_cast<int>(last.align));
        auto height = std::make_shared<TextField>(formatLength(last.height, units)), depth = std::make_shared<TextField>(formatLength(last.depth > 0 ? last.depth : 50, units));
        height->setPrefColumnCount(9);
        depth->setPrefColumnCount(9);
        auto filled = option("Filled", last.filled), extruded = option("Extruded", last.depth > 0);
        const auto match = [filled = filled.get(), extruded = extruded.get(), depth = depth.get()] {
            extruded->setDisable(!filled->isSelected());
            depth->setDisable(!filled->isSelected() || !extruded->isSelected());
        };
        filled->setOnAction(match);
        extruded->setOnAction(match);
        match();
        auto fonts = std::make_shared<HBox>(8), form = std::make_shared<HBox>(8);
        fonts->getChildren().addAll(font, style);
        form->setAlignment(Pos::CENTER_LEFT);
        form->getChildren().addAll(filled, extruded, depth);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(text, line("Font", fonts), line("Align", align), line("Height", height, "of a capital letter"), line("Form", form));

        for (;;)
        {
            text->selectAll();
            if (!ask(owner, "Place 3D Text", box, text))
                return std::nullopt;
            const auto high = parseLength(height->getText(), units), deep = parseLength(depth->getText(), units);
            const bool raised = filled->isSelected() && extruded->isSelected();
            if (!high || *high < 1 || (raised && (!deep || *deep <= 0)))
            {
                Alert alert(Alert::AlertType::WARNING, "The height has to be at least 1 mm, and the depth more than nothing.", ButtonType::OK);
                alert.initOwner(&owner);
                alert.showAndWait();
                continue;
            }
            const auto& chosen = families[static_cast<std::size_t>(chosenIn(*font))];
            family = chosen.name;
            last = {text->getText(), chosen.styles[static_cast<std::size_t>(chosenIn(*style))], static_cast<lettering::Options::Align>(chosenIn(*align)), *high, filled->isSelected(), raised ? *deep : 0};
            return last;
        }
    }

    std::optional<imports::ObjOptions> askObj(stage::Window& owner, const std::string& title, bool& up)
    {
        static int unit = 2;
        static bool merge = true;
        std::vector<std::string> names;
        for (const auto& one : units())
            names.push_back(one.first);
        auto units_ = choice(names, unit);
        auto yUp = option("Y is up", up), merged = option("Join the pieces of flat surfaces", merge);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(std::make_shared<Label>("The file does not say in what it is measured."), line("Units", units_), yUp, merged);
        if (!ask(owner, title, box))
            return std::nullopt;
        unit = chosenIn(*units_);
        up = yUp->isSelected();
        merge = merged->isSelected();
        return imports::ObjOptions{units()[static_cast<std::size_t>(unit)].second, up, merge};
    }

    std::optional<imports::GroundOptions> askGround(stage::Window& owner)
    {
        static imports::GroundOptions last;
        auto points = std::make_shared<TextField>(std::to_string(last.points));
        points->setPrefColumnCount(6);
        auto low = option("Put the lowest place at the height of the origin", last.fromZero), colored = option("Color by height", last.colored);
        auto box = std::make_shared<VBox>(8);
        box->getChildren().addAll(std::make_shared<Label>("More points follow the ground better, fewer are quicker to work with."), line("Points", points), low, colored);
        if (!ask(owner, "Import Ground", box))
            return std::nullopt;
        if (const auto wanted = parseNumber(points->getText()); wanted && *wanted >= 3)
            last.points = static_cast<std::size_t>(std::min(*wanted, 20000.0));
        last.fromZero = low->isSelected();
        last.colored = colored->isSelected();
        return last;
    }

    std::optional<imports::DxfOptions> askDxf(stage::Window& owner, std::optional<double> said)
    {
        static imports::DxfOptions last;
        static int unit = 0;
        std::vector<std::string> names;
        if (said)
            names.emplace_back("As the file says");
        for (const auto& one : units())
            names.push_back(one.first);
        auto units_ = choice(names, said ? 0 : unit);
        auto merged = option("Join the pieces of flat surfaces", last.merge), fill = option("Make faces between closed lines", last.fill), keep = option("Keep the place, however far from the origin it is", last.keepPlace);
        auto box = std::make_shared<VBox>(8);
        if (!said)
            box->getChildren().add(std::make_shared<Label>("The file does not say in what it is measured."));
        box->getChildren().addAll(line("Units", units_), merged, fill, keep);
        if (!ask(owner, "Import DXF", box))
            return std::nullopt;
        const int chosen = chosenIn(*units_) - (said ? 1 : 0);
        if (chosen >= 0)
            unit = chosen;
        last = {chosen < 0 ? *said : units()[static_cast<std::size_t>(chosen)].second, merged->isSelected(), fill->isSelected(), keep->isSelected()};
        return last;
    }

    std::optional<commands::SceneParts> askSceneParts(stage::Window& owner, std::size_t scenes)
    {
        static commands::SceneParts last{.camera = false};
        auto box = std::make_shared<VBox>(8);
        box->getChildren().add(std::make_shared<Label>("What shall the " + std::to_string(scenes) + " scenes take over from what is seen now?"));
        using Parts = commands::SceneParts;
        std::vector<std::pair<std::shared_ptr<CheckBox>, bool Parts::*>> all;
        for (const auto& [text, part] : {std::pair{"Camera", &Parts::camera}, {"Style and fog", &Parts::style}, {"Shadows", &Parts::shadows}, {"Visible layers", &Parts::layers}, {"Hidden geometry", &Parts::hidden}, {"Active section plane", &Parts::sections}, {"Axes", &Parts::axes}})
        {
            all.emplace_back(option(text, last.*part), part);
            box->getChildren().add(all.back().first);
        }
        if (!ask(owner, "Update Scenes", box))
            return std::nullopt;
        for (const auto& [box_, part] : all)
            last.*part = box_->isSelected();
        return last;
    }

    std::optional<PictureUse> askPictureUse(stage::Window& owner)
    {
        static PictureUse last = PictureUse::Picture;
        auto group = std::make_shared<ToggleGroup>();
        auto box = std::make_shared<VBox>(8);
        std::vector<std::pair<std::shared_ptr<RadioButton>, PictureUse>> all;
        for (const auto& [text, use] : {std::pair{"As a picture in the model", PictureUse::Picture}, {"As the texture of a face", PictureUse::Texture}, {"As a photograph to match the camera with", PictureUse::Photo}})
        {
            auto one = std::make_shared<RadioButton>(text);
            one->setToggleGroup(group);
            one->setSelected(use == last);
            box->getChildren().add(one);
            all.emplace_back(one, use);
        }
        if (!ask(owner, "Import a Picture", box))
            return std::nullopt;
        for (const auto& [one, use] : all)
            if (one->isSelected())
                last = use;
        return last;
    }
}
