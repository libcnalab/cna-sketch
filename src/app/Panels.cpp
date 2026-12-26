// SPDX-License-Identifier: MIT
#include <algorithm>
#include <map>
#include <numbers>
#include <sstream>

#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/ScrollPane.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "CNAUI/scene/control/TreeItem.hpp"
#include "CNAUI/scene/control/TreeView.hpp"
#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/layout/FlowPane.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"
#include "CNAUI/stage/FileChooser.hpp"
#include "app/Browser.hpp"
#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Library.hpp"
#include "core/Openings.hpp"
#include "core/Sun.hpp"

namespace sketch::app
{
    namespace
    {
        /// A small picture of a material.
        std::shared_ptr<Node> swatch(const Material& material, const Bytes* picture, double size)
        {
            if (picture != nullptr && !picture->empty())
            {
                static std::map<const void*, std::pair<std::size_t, std::shared_ptr<image::Image>>> known;
                auto& [length, image] = known[picture->data()];
                if (!image || length != picture->size())
                {
                    image = std::make_shared<image::Image>(std::span<const unsigned char>(*picture));
                    length = picture->size();
                }
                auto view = std::make_shared<image::ImageView>(image);
                view->setFitWidth(size);
                view->setFitHeight(size);
                return view;
            }
            auto tile = std::make_shared<shape::Rectangle>(size, size);
            tile->setFill(toUi(material.color));
            tile->setStroke(paint::Color::rgb(120, 120, 120));
            tile->setStrokeWidth(0.5);
            return tile;
        }
        const Bytes* pictureOf(const Model& model, const Material& material)
        {
            const auto at = model.textures.find(material.texture);
            return at == model.textures.end() ? nullptr : at->second.get();
        }

        // ---- Entity Info ---------------------------------------------------------------------------

        class EntityInfo final : public Panel
        {
        public:
            explicit EntityInfo(Context& context) : Panel(context, "Entity Info", 270, 260) {}

        protected:
            std::string state() const override { return std::to_string(document().revision()) + "/" + std::to_string(document().selectionRevision()); }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                const Selection& selection = document().selection();
                const Definition& d = document().activeContent();
                const Units& units = model().units;
                if (selection.empty())
                {
                    box->getChildren().add(note("Nothing is selected."));
                    return box;
                }
                const auto edges = document().selected(Entity::Kind::Edge), faces = document().selected(Entity::Kind::Face), instances = document().selected(Entity::Kind::Instance);
                const Entity first = *selection.begin();
                std::string what;
                if (selection.size() == 1)
                    switch (first.kind)
                    {
                    case Entity::Kind::Edge: what = "Edge"; break;
                    case Entity::Kind::Face: what = "Face"; break;
                    case Entity::Kind::Instance: what = model().definition(d.instances[first.id].definition).kind == Definition::Kind::Group ? "Group" : "Component"; break;
                    case Entity::Kind::Guide: what = "Guide"; break;
                    case Entity::Kind::Note: what = "Text"; break;
                    case Entity::Kind::Dimension: what = "Dimension"; break;
                    case Entity::Kind::Section: what = "Section Plane"; break;
                    }
                else if (edges.size() == selection.size())
                {
                    const Id curve = d.mesh.edges[*edges.begin()].curve;
                    const bool one = curve != NONE && std::ranges::all_of(edges, [&](Id e) { return d.mesh.edges[e].curve == curve; });
                    static constexpr const char* names[] = {"Curve", "Arc", "Circle", "Polygon"};
                    what = one && d.mesh.curves.has(curve) ? names[static_cast<int>(d.mesh.curves[curve].kind)] : std::to_string(selection.size()) + " Edges";
                    if (one && d.mesh.curves.has(curve) && d.mesh.curves[curve].radius > 0)
                    {
                        const Curve& shape = d.mesh.curves[curve];
                        const bool free = commands::canReshape(document(), curve);
                        const auto change = [this, curve](double radius, int segments) {
                            run([&] {
                                if (!commands::reshape(document(), curve, radius, segments))
                                    context_.editor.tell("The curve cannot be like that.");
                            });
                        };
                        if (free && shape.kind != Curve::Kind::Arc)
                            box->getChildren().add(row("Radius", field(formatLength(shape.radius, units), [this, change, n = static_cast<int>(edges.size()), before = shape.radius](const std::string& text) { change(parseLength(text, model().units).value_or(before), n); })));
                        else
                            box->getChildren().add(row("Radius", std::make_shared<Label>(formatLength(shape.radius, units))));
                        if (free)
                            box->getChildren().add(row("Segments", field(std::to_string(edges.size()), [change, r = shape.radius](const std::string& text) { change(r, static_cast<int>(std::clamp(parseNumber(text).value_or(0), 0.0, 1000.0))); })));
                        else
                            box->getChildren().add(row("Segments", std::make_shared<Label>(std::to_string(edges.size()))));
                    }
                }
                else
                    what = std::to_string(selection.size()) + " Entities";
                box->getChildren().add(0, heading(what));

                std::vector<std::string> names;
                std::vector<Id> layers;
                int chosen = -1;
                const auto layerOf = [&](const Entity& e) -> Id {
                    switch (e.kind)
                    {
                    case Entity::Kind::Edge: return d.mesh.edges[e.id].layer;
                    case Entity::Kind::Face: return d.mesh.faces[e.id].look.layer;
                    case Entity::Kind::Instance: return d.instances[e.id].layer;
                    case Entity::Kind::Note: return d.notes[e.id].layer;
                    case Entity::Kind::Dimension: return d.dimensions[e.id].layer;
                    case Entity::Kind::Section: return d.sections[e.id].layer;
                    case Entity::Kind::Guide: return 0;
                    }
                    return 0;
                };
                const bool alike = std::ranges::all_of(selection, [&](const Entity& e) { return layerOf(e) == layerOf(first); });
                for (const Id l : model().layers.ids())
                {
                    if (alike && l == layerOf(first))
                        chosen = static_cast<int>(layers.size());
                    names.push_back(model().layers[l].name);
                    layers.push_back(l);
                }
                box->getChildren().add(row("Layer", choice(names, chosen, [this, layers](int i) { run([&] { commands::moveToLayer(document(), layers[static_cast<std::size_t>(i)]); }); })));

                if (instances.size() == 1 && selection.size() == 1)
                {
                    const Id id = first.id;
                    const Instance& instance = d.instances[id];
                    box->getChildren().add(row("Name", field(instance.name, [this, id](const std::string& name) {
                                                   run([&] {
                                                       if (!document().activeContent().instances.has(id))
                                                           return;
                                                       document().begin("Rename");
                                                       document().active().instances[id].name = name;
                                                       document().commit();
                                                   });
                                               })));
                    const Id definition = instance.definition;
                    if (model().definition(definition).kind == Definition::Kind::Component)
                    {
                        box->getChildren().add(row("Definition", field(model().definition(definition).name, [this, definition](const std::string& name) {
                                                       run([&] {
                                                           if (model().definitions.has(definition))
                                                               commands::rename(document(), definition, name, model().definition(definition).description);
                                                       });
                                                   })));
                        box->getChildren().add(row("Instances", std::make_shared<Label>(std::to_string(model().uses(definition)) + " in the model")));
                    }
                    const Mesh& mesh = model().definition(definition).mesh;
                    if (mesh.isSolid())
                        box->getChildren().add(row("Volume", std::make_shared<Label>(formatVolume(mesh.volume() * std::abs(instance.at.determinant()), units))));
                }
                if (!edges.empty())
                {
                    double length = 0;
                    for (const Id e : edges)
                        length += d.mesh.edgeLength(e);
                    box->getChildren().add(row("Length", std::make_shared<Label>(formatLength(length, units))));
                }
                if (!faces.empty())
                {
                    double area = 0;
                    for (const Id f : faces)
                        area += areaOf(model(), d, f);
                    box->getChildren().add(row("Area", std::make_shared<Label>(formatArea(area, units))));
                    const auto side = [&](const char* label, bool back) {
                        const FaceLook& look = d.mesh.faces[*faces.begin()].look;
                        const Id m = back ? look.back : look.front;
                        const Material shown = model().materials.has(m) ? model().materials[m] : Material{"Default", back ? model().style.back : model().style.front, "", 0, 0};
                        auto paint = button(shown.name, [this, back] { run([&] { commands::paint(document(), document().selection(), model().materials.has(context_.editor.paint) ? context_.editor.paint : NONE, back); }); });
                        paint->setGraphic(swatch(shown, pictureOf(model(), shown), 16));
                        paint->setTooltip(std::make_shared<Tooltip>("Click to paint with the material that is chosen in Materials"));
                        box->getChildren().add(row(label, paint));
                    };
                    side("Front", false);
                    side("Back", true);
                }
                const auto flag = [&](const std::string& text, bool value, auto set) { box->getChildren().add(check(text, value, [this, set](bool on) { run([&] { set(on); }); })); };
                const auto isHidden = [&](const Entity& e) {
                    switch (e.kind)
                    {
                    case Entity::Kind::Edge: return d.mesh.edges[e.id].hidden;
                    case Entity::Kind::Face: return d.mesh.faces[e.id].look.hidden;
                    case Entity::Kind::Instance: return d.instances[e.id].hidden;
                    case Entity::Kind::Guide: return d.guides[e.id].hidden;
                    case Entity::Kind::Note: return d.notes[e.id].hidden;
                    case Entity::Kind::Dimension: return d.dimensions[e.id].hidden;
                    case Entity::Kind::Section: return d.sections[e.id].hidden;
                    }
                    return false;
                };
                // Of one text or dimension also what it says.
                if (selection.size() == 1 && (first.kind == Entity::Kind::Note || first.kind == Entity::Kind::Dimension))
                {
                    const bool note = first.kind == Entity::Kind::Note;
                    if (!note)
                        box->getChildren().add(row("Length", std::make_shared<Label>(formatLength(distance(d.dimensions[first.id].a, d.dimensions[first.id].b), units))));
                    box->getChildren().add(row("Text", button(note || !d.dimensions[first.id].text.empty() ? "Edit" : "Write Instead", [this, first] { context_.editor.writeAgain(first); })));
                }
                flag("Hidden", isHidden(first), [this](bool on) { commands::setHidden(document(), on); });
                if (!instances.empty())
                    flag("Locked", d.instances[*instances.begin()].locked, [this](bool on) { commands::setLocked(document(), on); });
                if (!edges.empty())
                {
                    const auto set = [this](bool Edge::*member, const char* name) {
                        return [this, member, name](bool on) {
                            const auto some = document().selected(Entity::Kind::Edge);
                            document().begin(name);
                            for (const Id e : some)
                                document().mesh().edges[e].*member = on;
                            document().commit();
                        };
                    };
                    flag("Soft", d.mesh.edges[*edges.begin()].soft, set(&Edge::soft, "Soften"));
                    flag("Smooth", d.mesh.edges[*edges.begin()].smooth, set(&Edge::smooth, "Smooth"));
                }
                if (selection.size() == 1 && first.kind == Entity::Kind::Section)
                    flag("Active", d.sections[first.id].active, [this, id = first.id](bool on) { commands::activateSection(document(), on ? id : NONE); });
                return box;
            }
        };

        // ---- Layers --------------------------------------------------------------------------------

        class Layers final : public Panel
        {
        public:
            explicit Layers(Context& context) : Panel(context, "Layers", 360, 260) {}

        protected:
            std::string state() const override
            {
                std::ostringstream text;
                text << model().activeLayer << model().style.colorByLayer;
                for (const Id l : model().layers.ids())
                {
                    const Layer& one = model().layers[l];
                    text << '|' << l << one.name << one.visible << int{one.color.r} << ',' << int{one.color.g} << ',' << int{one.color.b};
                }
                return text.str();
            }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                box->getChildren().add(line({button("Add Layer", [this] { run([&] { commands::addLayer(document()); }); }), check("Color by layer", model().style.colorByLayer, [this](bool on) {
                                                 own([&] { document().adjust([on](Model& m) { m.style.colorByLayer = on; }, true); });
                                             })}));
                auto group = std::make_shared<ToggleGroup>();
                for (const Id l : model().layers.ids())
                {
                    const Layer layer = model().layers[l];
                    auto active = std::make_shared<RadioButton>();
                    active->setToggleGroup(group);
                    active->setSelected(l == model().activeLayer);
                    active->setTooltip(std::make_shared<Tooltip>("Draw on this layer"));
                    active->setOnAction([this, l] { run([&] { commands::activateLayer(document(), l); }); });
                    auto name = field(layer.name, [this, l](const std::string& text) { edit(l, [&](Layer& to) { to.name = text; }); });
                    HBox::setHgrow(name, Priority::ALWAYS);
                    name->setMinWidth(60);
                    auto visible = check("", layer.visible, [this, l](bool on) { edit(l, [&](Layer& to) { to.visible = on; }); });
                    visible->setTooltip(std::make_shared<Tooltip>("Visible"));
                    visible->setDisable(l == model().activeLayer);
                    auto shade = color(layer.color, [this, l](Color c) { edit(l, [&](Layer& to) { to.color = c; }); });
                    std::static_pointer_cast<Region>(shade)->setPrefWidth(56);
                    shade->setStyle("-fx-color-label-visible: false;");
                    auto remove = button("Delete", [this, l] { application::Platform::runLater([this, l] { askRemove(l); }); });
                    remove->setDisable(l == 0);
                    box->getChildren().add(line({active, visible, name, shade, remove}));
                }
                return box;
            }

        private:
            void edit(Id layer, const std::function<void(Layer&)>& change)
            {
                run([&] {
                    if (!model().layers.has(layer))
                        return;
                    Layer to = model().layers[layer];
                    change(to);
                    commands::changeLayer(document(), layer, to);
                });
            }
            void askRemove(Id layer)
            {
                if (!model().layers.has(layer))
                    return;
                const ButtonType keep("Move to " + model().layers[0].name, ButtonBar::ButtonData::YES), drop("Delete it, too", ButtonBar::ButtonData::NO);
                Alert alert(Alert::AlertType::CONFIRMATION, "What shall happen to what is on the layer?", keep, drop, ButtonType::CANCEL);
                alert.initOwner(&context_.stage);
                alert.setTitle(APP_NAME);
                alert.setHeaderText("Delete \"" + model().layers[layer].name + "\"?");
                const auto answer = alert.showAndWait();
                if (answer == keep || answer == drop)
                    run([&] { commands::removeLayer(document(), layer, answer == drop); });
            }
        };

        // ---- Outliner ------------------------------------------------------------------------------

        class Outliner final : public Panel
        {
        public:
            explicit Outliner(Context& context) : Panel(context, "Outliner", 270, 380) {}

        protected:
            std::string state() const override { return std::to_string(document().revision()) + "/" + std::to_string(document().selectionRevision()) + filter_; }
            std::shared_ptr<Node> build() override
            {
                auto box = std::make_shared<BorderPane>();
                auto search = field(filter_, [this](const std::string& text) { run([&] { filter_ = text; }); });
                search->setPromptText("Filter");
                BorderPane::setMargin(search, Insets(6));
                box->setTop(search);
                places_.clear();
                auto root = std::make_shared<TreeItem<std::string>>("Model");
                root->setExpanded(true);
                places_[root.get()] = {};
                std::shared_ptr<TreeItem<std::string>> selected;
                fill(*root, Model::ROOT, {}, 0, selected);
                auto tree = std::make_shared<TreeView<std::string>>(root);
                if (selected)
                    tree->getSelectionModel()->select(selected);
                tree->getSelectionModel()->selectedItemProperty().addListener([this](const auto&, const auto&, const std::shared_ptr<TreeItem<std::string>>& item) {
                    const auto at = item ? places_.find(item.get()) : places_.end();
                    if (at != places_.end())
                        own([&] { go(at->second, false); });
                });
                tree->setOnMouseClicked([this, tree = tree.get()](MouseEvent& event) {
                    const auto item = tree->getSelectionModel()->getSelectedItem();
                    const auto at = item ? places_.find(item.get()) : places_.end();
                    if (event.getClickCount() == 2 && at != places_.end())
                        run([&] { go(std::vector<Id>(at->second), true); });
                });
                box->setCenter(tree);
                return box;
            }

        private:
            bool fill(TreeItem<std::string>& parent, Id definition, const std::vector<Id>& path, int depth, std::shared_ptr<TreeItem<std::string>>& selected)
            {
                bool any = false;
                if (depth > 20)
                    return any;
                const Definition& d = model().definition(definition);
                for (const Id i : d.instances.ids())
                {
                    const Instance& instance = d.instances[i];
                    const Definition& inner = model().definition(instance.definition);
                    std::string name = inner.kind == Definition::Kind::Group ? (instance.name.empty() ? "Group" : instance.name) : (instance.name.empty() ? "" : instance.name + " ") + "<" + inner.name + ">";
                    if (instance.hidden)
                        name += " (hidden)";
                    if (instance.locked)
                        name += " (locked)";
                    auto item = std::make_shared<TreeItem<std::string>>(name);
                    auto place = path;
                    place.push_back(i);
                    const bool inside = fill(*item, instance.definition, place, depth + 1, selected);
                    if (!filter_.empty() && !inside && name.find(filter_) == std::string::npos)
                        continue;
                    const auto& open = document().path();
                    item->setExpanded(!filter_.empty() || (place.size() <= open.size() && std::equal(place.begin(), place.end(), open.begin())));
                    places_[item.get()] = place;
                    if (path == open && document().isSelected({Entity::Kind::Instance, i}))
                        selected = item;
                    parent.getChildren().add(item);
                    any = true;
                }
                return any;
            }
            /// Opens the groups around an entry and selects it, or opens it, too.
            void go(const std::vector<Id>& place, bool open)
            {
                Document& all = document();
                all.closeAll();
                for (std::size_t i = 0; i + (open ? 0 : 1) < place.size(); ++i)
                    all.open(place[i]);
                if (!open && !place.empty() && all.path().size() + 1 == place.size())
                    all.select({{Entity::Kind::Instance, place.back()}});
            }
            std::map<const TreeItem<std::string>*, std::vector<Id>> places_;
            std::string filter_;
        };

        // ---- Scenes --------------------------------------------------------------------------------

        class Scenes final : public Panel
        {
        public:
            explicit Scenes(Context& context) : Panel(context, "Scenes", 350, 460) {}

        protected:
            std::string state() const override
            {
                std::ostringstream text;
                text << chosen_ << ' ' << model().sceneSeconds << ' ' << model().sceneDelay;
                for (const auto& s : model().scenes)
                    text << '|' << s.name << '/' << s.description << s.inAnimation << s.keepsCamera << s.keepsStyle << s.keepsShadows << s.keepsLayers << s.keepsSections << s.keepsAxes;
                return text.str();
            }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                const auto& scenes = model().scenes;
                const bool any = chosen_ < scenes.size();
                const auto disabled = [&](std::shared_ptr<Button> b) {
                    b->setDisable(!any);
                    return b;
                };
                box->getChildren().add(line({button("Add", [this] {
                                                 context_.addScene();
                                                 run([&] { chosen_ = model().scenes.size() - 1; });
                                             }),
                                             disabled(button("Update", [this] { context_.updateScene(chosen_); })), disabled(button("Delete", [this] {
                                                 run([&] {
                                                     commands::change(document(), "Delete Scene", [&](Model& m) { m.scenes.erase(m.scenes.begin() + static_cast<std::ptrdiff_t>(chosen_)); });
                                                     chosen_ = chosen_ == 0 ? 0 : chosen_ - 1;
                                                 });
                                             })),
                                             disabled(button("Up", [this] { shift(-1); })), disabled(button("Down", [this] { shift(1); }))}));
                auto group = std::make_shared<ToggleGroup>();
                for (std::size_t i = 0; i < scenes.size(); ++i)
                {
                    auto entry = std::make_shared<RadioButton>(scenes[i].name);
                    entry->setMnemonicParsing(false);
                    entry->setToggleGroup(group);
                    entry->setSelected(i == chosen_);
                    entry->setOnAction([this, i] {
                        run([&] { chosen_ = i; });
                        context_.goToScene(i);
                    });
                    box->getChildren().add(entry);
                }
                if (scenes.empty())
                    box->getChildren().add(note("A scene keeps the view, the style, the shadows and which layers are visible. Add one to return to this view."));
                if (any)
                {
                    const Scene& scene = scenes[chosen_];
                    const std::size_t i = chosen_;
                    const auto edit = [this, i](const std::function<void(Scene&)>& change) {
                        run([&] {
                            if (i < model().scenes.size())
                                commands::change(document(), "Edit Scene", [&](Model& m) { change(m.scenes[i]); });
                        });
                    };
                    box->getChildren().add(row("Name", field(scene.name, [edit](const std::string& text) {
                                                   if (!text.empty())
                                                       edit([&](Scene& s) { s.name = text; });
                                               })));
                    box->getChildren().add(row("Description", field(scene.description, [edit](const std::string& text) { edit([&](Scene& s) { s.description = text; }); })));
                    const auto flag = [&](const char* text, bool Scene::*member) { box->getChildren().add(check(text, scene.*member, [edit, member](bool on) { edit([&](Scene& s) { s.*member = on; }); })); };
                    flag("Include in animation", &Scene::inAnimation);
                    box->getChildren().add(heading("Properties to keep"));
                    flag("Camera", &Scene::keepsCamera);
                    flag("Style and fog", &Scene::keepsStyle);
                    flag("Shadows", &Scene::keepsShadows);
                    flag("Visible layers", &Scene::keepsLayers);
                    flag("Active section plane", &Scene::keepsSections);
                    flag("Axes", &Scene::keepsAxes);
                }
                box->getChildren().add(heading("Animation"));
                const auto seconds = [&](const char* label, double Model::*member) {
                    box->getChildren().add(row(label, field(formatNumber(model().*member, 1), [this, member](const std::string& text) {
                                                   run([&] {
                                                       if (const auto value = parseNumber(text); value && *value >= 0 && *value <= 60)
                                                           commands::change(document(), "Animation", [&](Model& m) { m.*member = *value; });
                                                   });
                                               })));
                };
                seconds("Transition (s)", &Model::sceneSeconds);
                seconds("Delay (s)", &Model::sceneDelay);
                return box;
            }

        private:
            void shift(int by)
            {
                const auto to = static_cast<std::ptrdiff_t>(chosen_) + by;
                if (to < 0 || to >= static_cast<std::ptrdiff_t>(model().scenes.size()))
                    return;
                run([&] {
                    commands::change(document(), "Move Scene", [&](Model& m) { std::swap(m.scenes[chosen_], m.scenes[static_cast<std::size_t>(to)]); });
                    chosen_ = static_cast<std::size_t>(to);
                });
            }
            std::size_t chosen_ = 0;
        };

        // ---- Shadows -------------------------------------------------------------------------------

        class ShadowPanel final : public Panel
        {
        public:
            explicit ShadowPanel(Context& context) : Panel(context, "Shadows", 320, 420) {}

        protected:
            std::string state() const override
            {
                const Shadows& s = model().shadows;
                std::ostringstream text;
                text << s.shown << s.onFaces << s.onGround << s.useSunForShading << ' ' << s.month << ' ' << s.day << ' ' << s.minute << ' ' << s.latitude << ' ' << s.longitude << ' ' << s.zone << ' ' << s.north << ' ' << s.light << ' ' << s.dark;
                return text.str();
            }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                const Shadows& s = model().shadows;
                // Moving a slider makes no steps in the history.
                const auto change = [this](const std::function<void(Shadows&)>& how) { own([&] { document().adjust([&](Model& m) { how(m.shadows); }, true); }); };
                const auto flag = [&](const char* text, bool Shadows::*member) { return check(text, s.*member, [change, member](bool on) { change([&](Shadows& to) { to.*member = on; }); }); };
                box->getChildren().add(flag("Show shadows", &Shadows::shown));

                static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
                static constexpr const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
                const auto clock = [](int minute) { return std::to_string(minute / 60) + (minute % 60 < 10 ? ":0" : ":") + std::to_string(minute % 60); };
                auto time = std::make_shared<Label>(clock(s.minute)), date = std::make_shared<Label>(std::string(months[std::clamp(s.month, 1, 12) - 1]) + " " + std::to_string(s.day)), sun = std::make_shared<Label>();
                time->setMinWidth(48);
                date->setMinWidth(48);
                const auto sunny = [this, sun = sun.get()] {
                    const auto rise = sunriseAndSunset(model().shadows);
                    const auto shown = [](int minute) { return std::to_string(minute / 60) + (minute % 60 < 10 ? ":0" : ":") + std::to_string(minute % 60); };
                    sun->setText(rise ? "Sunrise " + shown(rise->first) + ", sunset " + shown(rise->second) : "The sun does not rise or set on this day.");
                };
                sunny();
                auto hours = slider(0, 1439, s.minute, [change, clock, time = time.get()](double v) {
                    change([&](Shadows& to) { to.minute = static_cast<int>(v); });
                    time->setText(clock(static_cast<int>(v)));
                });
                int dayOfYear = s.day;
                for (int m = 1; m < s.month; ++m)
                    dayOfYear += days[m - 1];
                auto year = slider(1, 365, dayOfYear, [change, sunny, date = date.get()](double v) {
                    int day = static_cast<int>(v), month = 1;
                    while (month < 12 && day > days[month - 1])
                        day -= days[month++ - 1];
                    change([&](Shadows& to) {
                        to.month = month;
                        to.day = day;
                    });
                    date->setText(std::string(months[month - 1]) + " " + std::to_string(day));
                    sunny();
                });
                const auto wide = [](const std::shared_ptr<Node>& slider, const std::shared_ptr<Node>& label) {
                    HBox::setHgrow(slider, Priority::ALWAYS);
                    return line({slider, label});
                };
                box->getChildren().addAll(row("Time", wide(hours, time)), row("Date", wide(year, date)), sun);
                box->getChildren().add(row("Light", slider(0, 100, s.light, [change](double v) { change([&](Shadows& to) { to.light = static_cast<int>(v); }); })));
                box->getChildren().add(row("Dark", slider(0, 100, s.dark, [change](double v) { change([&](Shadows& to) { to.dark = static_cast<int>(v); }); })));
                box->getChildren().add(flag("Use the sun for shading without shadows", &Shadows::useSunForShading));
                box->getChildren().add(heading("Show on"));
                box->getChildren().addAll(flag("Faces", &Shadows::onFaces), flag("Ground", &Shadows::onGround));
                box->getChildren().add(heading("Place"));
                const auto number = [&](const char* label, double Shadows::*member, double least, double most) {
                    box->getChildren().add(row(label, field(formatNumber(s.*member, 4), [this, change, member, least, most](const std::string& text) {
                                                   if (const auto value = parseNumber(text); value && *value >= least && *value <= most)
                                                       change([&](Shadows& to) { to.*member = *value; });
                                               })));
                };
                number("Latitude", &Shadows::latitude, -90, 90);
                number("Longitude", &Shadows::longitude, -180, 180);
                number("Hours to UTC", &Shadows::zone, -12, 14);
                number("North angle", &Shadows::north, -360, 360);
                return box;
            }
        };

        // ---- Fog -----------------------------------------------------------------------------------

        class FogPanel final : public Panel
        {
        public:
            explicit FogPanel(Context& context) : Panel(context, "Fog", 290, 200) {}

        protected:
            std::string state() const override
            {
                const Fog& f = model().fog;
                std::ostringstream text;
                text << f.shown << f.useBackground << ' ' << f.from << ' ' << f.to << ' ' << int{f.color.r} << ',' << int{f.color.g} << ',' << int{f.color.b};
                return text.str();
            }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                const Fog& f = model().fog;
                const auto change = [this](const std::function<void(Fog&)>& how) { own([&] { document().adjust([&](Model& m) { how(m.fog); }, true); }); };
                box->getChildren().add(check("Show fog", f.shown, [change](bool on) { change([&](Fog& to) { to.shown = on; }); }));
                box->getChildren().add(row("Begins at", slider(0, 1, f.from, [change](double v) { change([&](Fog& to) { to.from = v; }); })));
                box->getChildren().add(row("Full at", slider(0, 2, f.to, [change](double v) { change([&](Fog& to) { to.to = v; }); })));
                box->getChildren().add(check("Use the color of the background", f.useBackground, [change](bool on) { change([&](Fog& to) { to.useBackground = on; }); }));
                box->getChildren().add(row("Color", color(f.color, [change](Color c) { change([&](Fog& to) { to.color = c; }); })));
                return box;
            }
        };

        // ---- Soften Edges --------------------------------------------------------------------------

        class SoftenEdges final : public Panel
        {
        public:
            explicit SoftenEdges(Context& context) : Panel(context, "Soften Edges", 300, 170) {}

        protected:
            std::string state() const override { return document().selected(Entity::Kind::Edge).empty() && document().selected(Entity::Kind::Face).empty() ? "none" : "some"; }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                if (state() == "none")
                {
                    box->getChildren().add(note("Select edges or faces first."));
                    return box;
                }
                auto shown = std::make_shared<Label>(std::to_string(static_cast<int>(angle_)) + " deg");
                shown->setMinWidth(52);
                auto line1 = slider(0, 180, angle_, [this, shown = shown.get()](double v) {
                    angle_ = v;
                    shown->setText(std::to_string(static_cast<int>(v)) + " deg");
                });
                HBox::setHgrow(line1, Priority::ALWAYS);
                box->getChildren().add(row("Up to", line({line1, shown})));
                box->getChildren().add(check("Smooth normals", smooth_, [this](bool on) { smooth_ = on; }));
                box->getChildren().add(check("Soften coplanar", coplanar_, [this](bool on) { coplanar_ = on; }));
                box->getChildren().add(line({button("Apply", [this] { run([&] { commands::soften(document(), angle_ * std::numbers::pi / 180, smooth_, coplanar_); }); })}));
                return box;
            }

        private:
            double angle_ = 20;
            bool smooth_ = true, coplanar_ = false;
        };

        // ---- Model Info ----------------------------------------------------------------------------

        /// What holds for the whole model, in pages with a list of them at the left.
        class ModelInfo final : public Panel
        {
        public:
            explicit ModelInfo(Context& context) : Panel(context, "Model Info", 520, 400) {}

        protected:
            std::string state() const override { return std::to_string(document().revision()) + ' ' + std::to_string(static_cast<int>(page_)) + (nested_ ? " all" : ""); }
            std::shared_ptr<Node> build() override
            {
                auto list = std::make_shared<VBox>(1);
                list->setPadding(Insets(8, 6, 8, 8));
                list->setMinWidth(112);
                list->setStyle("-fx-background-color: -fx-control-inner-background; -fx-border-color: transparent -fx-box-border transparent transparent;");
                for (const auto& [page, name] : {std::pair{Page::Animation, "Animation"}, {Page::Components, "Components"}, {Page::Dimensions, "Dimensions"}, {Page::File, "File"}, {Page::Statistics, "Statistics"}, {Page::Text, "Text"}, {Page::Units, "Units"}})
                {
                    auto entry = button(name, [this, page] {
                        page_ = page;
                        rebuildLater();
                    });
                    entry->setMaxWidth(std::numeric_limits<double>::infinity());
                    entry->setAlignment(Pos::CENTER_LEFT);
                    entry->setPadding(Insets(4, 8, 4, 8));
                    entry->setStyle(page == page_ ? "-fx-background-color: -fx-accent; -fx-text-fill: white; -fx-background-radius: 2;" : "-fx-background-color: transparent;");
                    list->getChildren().add(entry);
                }
                auto box = column();
                switch (page_)
                {
                case Page::Animation: animation(*box); break;
                case Page::Components: components(*box); break;
                case Page::Dimensions: dimensions(*box); break;
                case Page::File: file(*box); break;
                case Page::Statistics: statistics(*box); break;
                case Page::Text: texts(*box); break;
                case Page::Units: units(*box); break;
                }
                auto all = std::make_shared<BorderPane>();
                all->setLeft(list);
                all->setCenter(box);
                return all;
            }

        private:
            enum class Page { Animation, Components, Dimensions, File, Statistics, Text, Units };

            void change(const char* name, const std::function<void(Model&)>& how)
            {
                run([&] { commands::change(document(), name, how); });
            }
            std::shared_ptr<Node> seconds(double Model::* which, double most)
            {
                return field(formatNumber(model().*which, 2), [this, which, most](const std::string& text) {
                    if (const auto value = parseNumber(text); value && *value >= 0 && *value <= most)
                        change("Animation", [&](Model& m) { m.*which = *value; });
                    else
                        rebuildLater();
                });
            }
            void animation(VBox& box)
            {
                box.getChildren().add(heading("From one scene to the next"));
                box.getChildren().add(row("Moving, seconds", seconds(&Model::sceneSeconds, 60)));
                box.getChildren().add(row("Staying, seconds", seconds(&Model::sceneDelay, 600)));
            }
            void components(VBox& box)
            {
                Surroundings& around = context_.editor.surroundings;
                box.getChildren().add(heading("While a group or component is open"));
                box.getChildren().add(check("Hide the rest of the model", around.hideRest, [this, &around](bool on) {
                    around.hideRest = on;
                    context_.editor.changed();
                }));
                box.getChildren().add(check("Hide the other places of the same component", around.hideSimilar, [this, &around](bool on) {
                    around.hideSimilar = on;
                    context_.editor.changed();
                }));
            }
            void file(VBox& box)
            {
                box.getChildren().add(heading("General"));
                box.getChildren().add(row("Title", field(model().title, [this](const std::string& text) { change("Title", [&](Model& m) { m.title = text; }); })));
                box.getChildren().add(row("Description", field(model().description, [this](const std::string& text) { change("Description", [&](Model& m) { m.description = text; }); })));
            }
            /// The size and the color of some writing.
            void writing(VBox& box, int Notation::* size, std::optional<Color> Notation::* ink)
            {
                static constexpr std::array SIZES{9, 10, 11, 12, 13, 14, 16, 18, 20, 24, 30, 36, 48};
                const Notation& now = model().notation;
                std::vector<std::string> names;
                int chosen = -1;
                for (const int s : SIZES)
                {
                    if (s == now.*size)
                        chosen = static_cast<int>(names.size());
                    names.push_back(std::to_string(s));
                }
                box.getChildren().add(row("Size, pixels", choice(names, chosen, [this, size](int i) { change("Size of Texts", [&](Model& m) { m.notation.*size = SIZES[static_cast<std::size_t>(i)]; }); })));
                auto usual = button("Usual", [this, ink] { change("Color of Texts", [&](Model& m) { (m.notation.*ink).reset(); }); });
                usual->setDisable(!(now.*ink));
                usual->setTooltip(std::make_shared<Tooltip>("Black, or white before a dark background"));
                box.getChildren().add(row("Color", line({color((now.*ink).value_or(inkOn(model().style.background)), [this, ink](Color c) { change("Color of Texts", [&](Model& m) { m.notation.*ink = c; }); }), usual})));
            }
            [[nodiscard]] std::shared_ptr<Node> ends(Notation::End Notation::* which)
            {
                return choice({"None", "Slash", "Dot", "Closed Arrow", "Open Arrow"}, static_cast<int>(model().notation.*which), [this, which](int i) { change("Ends of Lines", [&](Model& m) { m.notation.*which = static_cast<Notation::End>(i); }); });
            }
            void dimensions(VBox& box)
            {
                box.getChildren().add(heading("Numbers"));
                writing(box, &Notation::dimensionSize, &Notation::dimensionColor);
                box.getChildren().add(row("Place", choice({"Level with the screen", "Above the line", "In the line", "Beyond the line"}, static_cast<int>(model().notation.place), [this](int i) { change("Place of Numbers", [&](Model& m) { m.notation.place = static_cast<Notation::Place>(i); }); })));
                box.getChildren().add(heading("Lines"));
                box.getChildren().add(row("Ends", ends(&Notation::dimensionEnd)));
                box.getChildren().add(line({button("Select All Dimensions", [this] {
                    run([&] {
                        Selection all;
                        for (const Id n : document().activeContent().dimensions.ids())
                            all.insert({Entity::Kind::Dimension, n});
                        document().select(all);
                    });
                })}));
            }
            void texts(VBox& box)
            {
                const auto selecting = [this](const char* name, bool onScreen) {
                    return line({button(name, [this, onScreen] {
                        run([&] {
                            Selection all;
                            for (const Id n : document().activeContent().notes.ids())
                                if (document().activeContent().notes[n].onScreen == onScreen)
                                    all.insert({Entity::Kind::Note, n});
                            document().select(all);
                        });
                    })});
                };
                box.getChildren().add(heading("Texts on the screen"));
                writing(box, &Notation::screenSize, &Notation::screenColor);
                box.getChildren().add(selecting("Select All of Them", true));
                box.getChildren().add(heading("Texts with a line"));
                writing(box, &Notation::textSize, &Notation::textColor);
                box.getChildren().add(row("End of the line", ends(&Notation::textEnd)));
                box.getChildren().add(selecting("Select All of Them", false));
            }
            void statistics(VBox& box)
            {
                box.getChildren().add(heading("Entire model"));
                box.getChildren().add(check("Count what is in groups and components, too", nested_, [this](bool on) {
                    nested_ = on;
                    rebuildLater();
                }));
                const commands::Statistics all = commands::statisticsOf(model(), Model::ROOT, nested_);
                const auto count = [&](const char* label, std::size_t n) { box.getChildren().add(row(label, std::make_shared<Label>(std::to_string(n)))); };
                count("Edges", static_cast<std::size_t>(all.edges));
                count("Faces", static_cast<std::size_t>(all.faces));
                count("Groups", static_cast<std::size_t>(all.groups));
                count("Component instances", static_cast<std::size_t>(all.instances));
                count("Guides", static_cast<std::size_t>(all.guides + all.guidePoints));
                count("Section planes", static_cast<std::size_t>(all.sections));
                std::size_t definitions = 0;
                for (const Id id : model().definitions.ids())
                    definitions += id != Model::ROOT && model().definition(id).kind == Definition::Kind::Component ? 1U : 0U;
                count("Components", definitions);
                count("Materials", model().materials.size());
                count("Layers", model().layers.size());
                const Vec3 size = model().bounds().size();
                const Units& units = model().units;
                box.getChildren().add(row("Size", std::make_shared<Label>(formatLength(size.x, units) + " x " + formatLength(size.y, units) + " x " + formatLength(size.z, units))));
                box.getChildren().add(line({button("Purge Unused", [this] { run([&] { commands::purge(document()); }); })}));
            }
            void units(VBox& box)
            {
                const Units& units = model().units;
                box.getChildren().add(heading("Length"));
                std::vector<std::string> names;
                for (int i = 0; i <= static_cast<int>(Units::Length::FeetAndInches); ++i)
                    names.emplace_back(nameOf(static_cast<Units::Length>(i)));
                box.getChildren().add(row("Format", choice(names, static_cast<int>(units.length), [this](int i) {
                                              change("Units", [&](Model& m) {
                                                  m.units.length = static_cast<Units::Length>(i);
                                                  m.units.decimals = usualUnits(m.units.length).decimals;
                                              });
                                          })));
                const bool fractions = units.length == Units::Length::FeetAndInches;
                box.getChildren().add(row("Precision", choice(fractions ? std::vector<std::string>{"1\"", "1/2\"", "1/4\"", "1/8\"", "1/16\"", "1/32\"", "1/64\""} : std::vector<std::string>{"0", "0.0", "0.00", "0.000", "0.0000", "0.00000", "0.000000"}, units.decimals,
                                                              [this](int i) { change("Units", [&](Model& m) { m.units.decimals = i; }); })));
                box.getChildren().add(heading("Angles"));
                box.getChildren().add(row("Precision", choice({"0", "0.0", "0.00", "0.000"}, units.angleDecimals, [this](int i) { change("Units", [&](Model& m) { m.units.angleDecimals = i; }); })));
            }
            Page page_ = Page::File;
            bool nested_ = true;
        };
    }

    std::unique_ptr<Panel> makePanel(PanelKind kind, Context& context)
    {
        switch (kind)
        {
        case PanelKind::EntityInfo: return std::make_unique<EntityInfo>(context);
        case PanelKind::Materials: return makeMaterials(context);
        case PanelKind::Components: return makeComponents(context);
        case PanelKind::Layers: return std::make_unique<Layers>(context);
        case PanelKind::Outliner: return std::make_unique<Outliner>(context);
        case PanelKind::Scenes: return std::make_unique<Scenes>(context);
        case PanelKind::Styles: return makeStyles(context);
        case PanelKind::Shadows: return std::make_unique<ShadowPanel>(context);
        case PanelKind::Fog: return std::make_unique<FogPanel>(context);
        case PanelKind::SoftenEdges: return std::make_unique<SoftenEdges>(context);
        case PanelKind::ModelInfo: return std::make_unique<ModelInfo>(context);
        }
        return nullptr;
    }
}
