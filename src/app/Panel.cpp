// SPDX-License-Identifier: MIT
#include "app/Panel.hpp"

#include "CNAUI/scene/control/ColorPicker.hpp"
#include "CNAUI/scene/control/ComboBox.hpp"
#include "CNAUI/scene/control/ScrollPane.hpp"
#include "CNAUI/scene/control/Slider.hpp"
#include "CNAUI/scene/control/TextInputControl.hpp"
#include "CNAUI/stage/Screen.hpp"

#include <algorithm>
#include <cmath>

namespace sketch::app
{
    Panel::Panel(Context& context, std::string title, double width, double height) : context_(context), title_(std::move(title)), width_(width), height_(height) {}

    Panel::~Panel()
    {
        if (stage_)
            stage_->close();
    }

    bool Panel::isShown() const { return stage_ && stage_->isShowing(); }

    void Panel::show()
    {
        if (isShown())
        {
            stage_->toFront();
            return;
        }
        if (!stage_)
        {
            stage_ = std::make_shared<stage::Stage>(stage::StageStyle::UTILITY);
            stage_->initOwner(&context_.stage);
            stage_->setTitle(title_);
            root_ = std::make_shared<StackPane>();
            root_->setFocusTraversable(true);
            auto scene = std::make_shared<scene::Scene>(root_, width_, height_);
            passKeysOn(*scene);
            stage_->setScene(scene);
            keys_.push_back(scene->addEventFilter(MouseEvent::MOUSE_PRESSED, [this](MouseEvent&) { dragging_ = true; }));
            keys_.push_back(scene->addEventFilter(MouseEvent::MOUSE_RELEASED, [this](MouseEvent&) {
                dragging_ = false;
                endLive();
            }));
            stage_->setOnHidden([this](auto&) {
                dragging_ = false;
                endLive();
                hidden();
            });
            const auto first = std::exchange(first_, std::nullopt);
            forgetPlace();
            // Only where there is a screen today, too.
            if (first && !stage::Screen::getScreensForRectangle(context_.stage.getX() + first->x, context_.stage.getY() + first->y, 60, 20).empty())
            {
                stage_->setX(context_.stage.getX() + first->x);
                stage_->setY(context_.stage.getY() + first->y);
            }
        }
        rebuild();
        stage_->show();
        context_.stage.requestFocus(); // the keys go on belonging to the tools
    }

    void Panel::passKeysOn(scene::Scene& scene)
    {
        keys_.push_back(scene.addEventFilter(KeyEvent::KEY_PRESSED, [this, &scene](KeyEvent& event) {
            const KeyCode code = event.getCode();
            const bool writing = dynamic_cast<TextInputControl*>(scene.getFocusOwner()) != nullptr;
            const bool ofText = code == KeyCode::A || code == KeyCode::C || code == KeyCode::V || code == KeyCode::X || code == KeyCode::Y || code == KeyCode::Z;
            const bool meant = event.isShortcutDown() ? code.isLetterKey() && !(writing && ofText) : code.isFunctionKey() || (!writing && !event.isAltDown() && (code.isLetterKey() || code == KeyCode::DELETE || code == KeyCode::ESCAPE));
            const auto main = context_.stage.getScene();
            if (!meant || !main)
                return;
            event.consume();
            // Later: the shortcut may close this panel.
            application::Platform::runLater([main, code, modifiers = input::Modifiers{event.isShiftDown(), event.isControlDown(), event.isAltDown(), event.isMetaDown()}] {
                (void)main->keyPressed(code, modifiers);
                (void)main->keyReleased(code, modifiers);
            });
        }));
    }

    void Panel::hide()
    {
        if (stage_)
            stage_->hide();
    }

    void Panel::forgetPlace()
    {
        first_.reset();
        if (!stage_)
            return;
        const double right = context_.stage.getWidth() - 24, bottom = context_.stage.getHeight() - 40;
        constexpr double TOP = 90, TITLE = 32, GAP = 4;
        const Vec2 usual{isLeft() ? 100 : right - width_, TOP};
        Vec2 at = usual;
        // Under the others or beside them, as long as there is room.
        const auto taken = context_.placesTaken ? context_.placesTaken() : std::vector<Context::Taken>{};
        const auto isFree = [&](Vec2 place) {
            return std::ranges::none_of(taken, [&](const Context::Taken& other) {
                return place.x < other.at.x + other.size.x && other.at.x < place.x + width_ && place.y < other.at.y + other.size.y + TITLE && other.at.y < place.y + height_ + TITLE;
            });
        };
        std::vector<double> columns{usual.x}, lines{TOP};
        for (const Context::Taken& other : taken)
        {
            columns.push_back(isLeft() ? other.at.x + other.size.x + GAP : other.at.x - width_ - GAP);
            columns.push_back(isLeft() ? other.at.x : other.at.x + other.size.x - width_);
            lines.push_back(other.at.y + other.size.y + TITLE + GAP);
        }
        std::ranges::sort(lines);
        std::ranges::sort(columns, [this](double a, double b) { return isLeft() ? a < b : a > b; });
        const auto find = [&]() -> std::optional<Vec2> {
            for (const double x : columns)
                for (const double y : lines)
                    if (x >= 0 && x + width_ <= right + 1 && y >= TOP && (y == TOP || y + height_ <= bottom) && isFree({x, y}))
                        return Vec2{x, y};
            return std::nullopt;
        };
        if (const auto place = find())
            at = *place;
        else // At least no title is covered.
            for (int n = 0; n < 8 && std::ranges::any_of(taken, [&](const Context::Taken& other) { return std::abs(other.at.y - at.y) < 24 && std::abs(other.at.x - at.x) < width_; }); ++n)
                at = at + Vec2{-30, 32};
        stage_->setX(context_.stage.getX() + at.x);
        stage_->setY(context_.stage.getY() + at.y);
    }

    std::optional<Vec2> Panel::place() const
    {
        if (!stage_)
            return first_;
        const Vec2 at{stage_->getX() - context_.stage.getX(), stage_->getY() - context_.stage.getY()};
        return std::isfinite(at.x) && std::isfinite(at.y) ? std::optional(at) : std::nullopt;
    }

    void Panel::refresh()
    {
        if (isShown() && !waiting_ && !changing_ && !document().isRunning() && state() != state_)
            rebuildLater();
    }

    void Panel::rebuildLater()
    {
        if (waiting_)
            return;
        // Later: what has caused this may be a control in here, which would go while it is being used.
        waiting_ = true;
        application::Platform::runLater([this, alive = std::weak_ptr<int>(alive_)] {
            if (alive.expired())
                return;
            waiting_ = false;
            if (isShown() && !document().isRunning())
                rebuild();
        });
    }

    void Panel::rebuild()
    {
        state_ = state();
        changing_ = true; // new controls tell of their first values
        root_->getChildren().clear();
        auto content = build();
        if (std::dynamic_pointer_cast<VBox>(content) != nullptr)
        {
            auto pane = std::make_shared<ScrollPane>();
            pane->setFitToWidth(true);
            pane->setContent(content);
            content = pane;
        }
        root_->getChildren().add(content);
        root_->requestFocus(); // not the first text field: the keys are for the tools until one is clicked
        changing_ = false;
    }

    void Panel::live(const std::string& name, const std::function<void(Model&)>& change)
    {
        if (changing_)
            return;
        if (!dragging_)
        {
            own([&] { commands::change(document(), name, change); });
            changedLive();
            return;
        }
        changing_ = true;
        if (live_)
            document().restart();
        else
        {
            context_.editor.tool().cancel();
            document().begin(name);
            live_ = true;
        }
        change(document().change());
        changing_ = false;
        context_.editor.changed();
        changedLive();
    }

    void Panel::endLive()
    {
        if (!live_)
            return;
        live_ = false;
        document().commit();
    }

    std::shared_ptr<Node> Panel::scrolled(const std::string& key, const std::shared_ptr<Node>& content)
    {
        auto pane = std::make_shared<ScrollPane>();
        pane->setFitToWidth(true);
        pane->setHbarPolicy(ScrollPane::ScrollBarPolicy::NEVER);
        pane->setContent(content);
        if (const auto at = places_.find(key); at != places_.end())
            pane->setVvalue(at->second);
        pane->vvalueProperty().addListener([this, key](const auto&, const double&, const double& now) { places_[key] = now; });
        return pane;
    }

    void Panel::own(const std::function<void()>& change)
    {
        if (changing_)
            return;
        changing_ = true;
        context_.editor.tool().cancel();
        change();
        state_ = state();
        changing_ = false;
    }

    void Panel::run(const std::function<void()>& change)
    {
        if (changing_)
            return;
        context_.editor.tool().cancel();
        change();
        refresh();
    }

    // ---- parts -------------------------------------------------------------------------------------

    Panel::Row Panel::row(const std::string& label, std::shared_ptr<Node> control, double width)
    {
        auto text = std::make_shared<Label>(label);
        text->setMinWidth(width);
        text->setPrefWidth(width);
        auto line = std::make_shared<HBox>(6);
        line->setAlignment(Pos::CENTER_LEFT);
        HBox::setHgrow(control, Priority::ALWAYS);
        if (const auto region = std::dynamic_pointer_cast<Region>(control))
            region->setMaxWidth(100000);
        line->getChildren().addAll(text, control);
        return line;
    }

    void Panel::alignment(VBox& box, Id d)
    {
        const Definition& one = model().definition(d);
        box.getChildren().add(row("Glue to", choice(GLUE_NAMES, static_cast<int>(one.glue), [this, d](int to) {
            run([&] { commands::setGluing(document(), static_cast<Definition::Glue>(to), model().definition(d).cutsOpening, d); });
        })));
        auto cuts = check("Cut an opening into the face", one.cutsOpening, [this, d](bool on) { run([&] { commands::setGluing(document(), model().definition(d).glue, on, d); }); });
        cuts->setDisable(one.glue == Definition::Glue::None);
        const auto flag = [&](const char* text, bool value, bool Definition::*member) {
            return check(text, value, [this, d, member](bool on) {
                run([&] {
                    document().begin("Edit Component");
                    document().edit(d).*member = on;
                    document().commit();
                });
            });
        };
        auto faces = flag("Always face the camera", one.facesCamera, &Definition::facesCamera);
        faces->setDisable(one.glue != Definition::Glue::None);
        auto shadows = flag("Its shadow faces the sun", one.facesCamera && one.shadowsFaceSun, &Definition::shadowsFaceSun);
        shadows->setDisable(!one.facesCamera);
        box.getChildren().addAll(cuts, faces, shadows);
    }

    std::shared_ptr<Label> Panel::heading(const std::string& text)
    {
        auto label = std::make_shared<Label>(text);
        label->setStyle("-fx-font-weight: bold;");
        label->setPadding(Insets(6, 0, 0, 0));
        return label;
    }

    std::shared_ptr<CheckBox> Panel::check(const std::string& text, bool value, std::function<void(bool)> change)
    {
        auto box = std::make_shared<CheckBox>(text);
        box->setSelected(value);
        box->setOnAction([box = box.get(), change = std::move(change)] { change(box->isSelected()); });
        return box;
    }

    std::shared_ptr<TextField> Panel::field(const std::string& value, std::function<void(const std::string&)> change)
    {
        auto line = std::make_shared<TextField>(value);
        auto last = std::make_shared<std::string>(value);
        const auto commit = [line = line.get(), last, change = std::move(change)] {
            if (line->getText() != *last)
            {
                *last = line->getText();
                change(*last);
            }
        };
        line->setOnAction([commit] { commit(); });
        line->focusedProperty().addListener([commit](const auto&, const bool&, const bool& focused) {
            if (!focused)
                commit();
        });
        return line;
    }

    std::shared_ptr<TextArea> Panel::about(const std::string& value, std::function<void(const std::string&)> change)
    {
        auto text = std::make_shared<TextArea>(value);
        text->setPromptText("Description");
        text->setWrapText(true);
        text->setPrefColumnCount(8);
        text->setPrefRowCount(2);
        text->setMinHeight(50);
        text->setPrefHeight(50);
        text->focusedProperty().addListener([text = text.get(), last = value, change = std::move(change)](const auto&, const bool&, const bool& focused) mutable {
            if (focused || text->getText() == last)
                return;
            last = text->getText();
            change(last);
        });
        return text;
    }

    std::shared_ptr<Node> Panel::slider(double least, double most, double value, std::function<void(double)> change)
    {
        auto line = std::make_shared<Slider>(least, most, std::clamp(value, least, most));
        line->setBlockIncrement((most - least) / 20);
        line->valueProperty().addListener([change = std::move(change)](const auto&, const double&, const double& now) { change(now); });
        return line;
    }

    std::shared_ptr<Node> Panel::color(Color value, std::function<void(Color)> change)
    {
        auto picker = std::make_shared<ColorPicker>(toUi(value));
        picker->setOnAction([picker = picker.get(), change = std::move(change)] { change(fromUi(picker->getValue())); });
        return picker;
    }

    std::shared_ptr<Node> Panel::choice(const std::vector<std::string>& names, int chosen, std::function<void(int)> change)
    {
        auto box = std::make_shared<ComboBox<std::string>>();
        box->getItems().addAll(names);
        box->setVisibleRowCount(24);
        if (chosen >= 0)
            box->getSelectionModel()->select(chosen);
        // While the list is open, the arrow keys go through it: the choice counts when it closes. Else the first key would build the panel
        // anew, and the list would be gone.
        auto last = std::make_shared<int>(chosen);
        const auto tell = [alive = std::weak_ptr<int>(alive_), box = box.get(), last, change = std::make_shared<std::function<void(int)>>(std::move(change))] {
            const int now = box->getSelectionModel()->getSelectedIndex();
            if (now < 0 || box->isShowing() || std::exchange(*last, now) == now)
                return;
            application::Platform::runLater([alive, change, now] {
                if (!alive.expired())
                    (*change)(now);
            });
        };
        box->setOnAction([tell] { tell(); });
        box->setOnHidden([tell](event::Event&) { tell(); });
        return box;
    }

    std::shared_ptr<Button> Panel::button(const std::string& text, std::function<void()> action)
    {
        auto result = std::make_shared<Button>(text);
        if (!text.empty())
            result->setMinWidth(Region::USE_PREF_SIZE);
        result->setOnAction([action = std::move(action)] { action(); });
        return result;
    }

    void Panel::add(ContextMenu& menu, const std::string& text, std::function<void()> action, bool enabled)
    {
        auto entry = std::make_shared<MenuItem>(text);
        // Later: what is done may build the panel anew, and the menu belongs to it.
        entry->setOnAction([action = std::move(action)] { application::Platform::runLater(action); });
        entry->setDisable(!enabled);
        menu.getItems().add(entry);
    }

    std::shared_ptr<Button> Panel::tool(Icon icon, const std::string& tip, std::function<void()> action, bool enabled)
    {
        auto result = button("", std::move(action));
        result->setGraphic(iconFor(icon, 18));
        result->setPadding(Insets(3));
        result->setTooltip(std::make_shared<Tooltip>(tip));
        result->setDisable(!enabled);
        return result;
    }

    void Panel::addCheck(ContextMenu& menu, const std::string& text, bool checked, std::function<void()> action)
    {
        auto entry = std::make_shared<CheckMenuItem>(text);
        entry->setSelected(checked);
        entry->setOnAction([action = std::move(action)] { application::Platform::runLater(action); });
        menu.getItems().add(entry);
    }

    void Panel::openMenu(Control& below)
    {
        // What the button is called would lie over the menu.
        if (const std::shared_ptr<Tooltip> name = below.getTooltip())
        {
            name->hide();
            below.setTooltip(nullptr);
            menu_->setOnHidden([button = std::weak_ptr<Node>(below.shared_from_this()), name](stage::WindowEvent&) {
                if (const auto there = std::dynamic_pointer_cast<Control>(button.lock()))
                    there->setTooltip(name);
            });
        }
        menu_->show(below, geometry::Side::BOTTOM, 0, 0);
    }

    std::shared_ptr<Button> Panel::menuButton(Icon icon, const std::string& tip, std::function<void(ContextMenu&)> fill)
    {
        auto result = tool(icon, tip, {});
        result->setOnAction([this, result = result.get(), fill = std::move(fill)] {
            menu_ = std::make_shared<ContextMenu>();
            fill(*menu_);
            openMenu(*result);
        });
        return result;
    }
}
