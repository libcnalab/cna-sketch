// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <tuple>
#include <numbers>
#include <sstream>

#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/ScrollPane.hpp"
#include "CNAUI/scene/control/Slider.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "CNAUI/scene/control/TreeItem.hpp"
#include "CNAUI/scene/control/TreeView.hpp"
#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/layout/FlowPane.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"
#include "CNAUI/stage/FileChooser.hpp"
#include "app/Browser.hpp"
#include "app/Configuration.hpp"
#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Library.hpp"
#include "core/Openings.hpp"
#include "core/Sun.hpp"
#include "tools/Instructions.hpp"

namespace sketch::app
{
    namespace
    {
        /// For comparing names whatever their case.
        std::string small(std::string text)
        {
            for (char& c : text)
                c = c >= 'A' && c <= 'Z' ? static_cast<char>(c | 0x20) : c;
            return text;
        }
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

        constexpr std::array SIZES{9, 10, 11, 12, 13, 14, 16, 18, 20, 24, 30, 36, 48};
        const std::vector<std::string> ENDINGS{"None", "Slash", "Dot", "Closed Arrow", "Open Arrow"};
        const std::vector<std::string> PLACES{"Level with the screen", "Above the line", "In the line", "Beyond the line"};

        class EntityInfo final : public Panel
        {
        public:
            explicit EntityInfo(Context& context) : Panel(context, "Entity Info", 270, 340) {}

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
                    box->getChildren().add(heading("No Selection"));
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
                    case Entity::Kind::Instance:
                        what = model().definition(d.instances[first.id].definition).kind == Definition::Kind::Group ? "Group" : "Component";
                        if (model().definition(d.instances[first.id].definition).isPicture)
                            what = "Picture";
                        else if (model().definition(d.instances[first.id].definition).mesh.isSolid())
                            what = "Solid " + what;
                        if (!model().definition(d.instances[first.id].definition).isPicture)
                            what += " (" + std::to_string(model().uses(d.instances[first.id].definition)) + " in the model)";
                        break;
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
                        if (free)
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
                                                   run([&] { commands::renameInstance(document(), id, name); });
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
                    }
                    const Mesh& mesh = model().definition(definition).mesh;
                    if (mesh.isSolid())
                        box->getChildren().add(row("Volume", std::make_shared<Label>(formatVolume(mesh.volume() * std::abs(instance.at.determinant()), units))));
                }
                if (!edges.empty())
                {
                    const std::string length = formatLength(commands::lengthOf(d.mesh, edges), units);
                    if (selection.size() == 1 && commands::canStretch(document(), first.id))
                        box->getChildren().add(row("Length", field(length, [this, length, id = first.id](const std::string& text) {
                                                       // What is shown may be rounded: only what was typed counts.
                                                       if (text != length)
                                                           run([&] {
                                                               if (const auto to = parseLength(text, model().units); !to || !commands::stretch(document(), id, *to))
                                                                   context_.editor.tell("The edge cannot be that long.");
                                                           });
                                                   })));
                    else
                        box->getChildren().add(row("Length", std::make_shared<Label>(length)));
                }
                if (!faces.empty())
                {
                    double area = 0;
                    for (const Id f : faces)
                        area += areaOf(model(), d, f);
                    box->getChildren().add(row("Area", std::make_shared<Label>(formatArea(area, units))));
                }
                // What it is painted with. Of faces alone both sides are told, of anything else what is seen from in front.
                const auto paintedWith = [&](const Entity& e, bool back) -> std::optional<Id> {
                    switch (e.kind)
                    {
                    case Entity::Kind::Edge: return d.mesh.edges[e.id].material;
                    case Entity::Kind::Face: return back ? d.mesh.faces[e.id].look.back : d.mesh.faces[e.id].look.front;
                    case Entity::Kind::Instance: return d.instances[e.id].material;
                    default: return std::nullopt;
                    }
                };
                const auto side = [&](const char* label, bool back) {
                    std::optional<Id> one;
                    bool several = false;
                    for (const Entity& e : selection)
                        if (const auto with = paintedWith(e, back))
                        {
                            const Id known = model().materials.has(*with) ? *with : NONE;
                            several = several || (one && *one != known);
                            one = known;
                        }
                    if (!one)
                        return;
                    const Material usual{"Default", faces.empty() && instances.empty() ? model().style.edge : back ? model().style.back : model().style.front, "", 0, 0};
                    const Material shown = several ? Material{"Several", {200, 200, 200, 255}, "", 0, 0} : *one == NONE ? usual : model().materials[*one];
                    auto paint = button(shown.name, {});
                    if (!several && (*one != NONE || instances.empty()))
                        paint->setGraphic(swatch(shown, pictureOf(model(), shown), 16));
                    paint->setTooltip(std::make_shared<Tooltip>("Choose another material"));
                    paint->setOnAction([this, usual, back, at = paint.get()] {
                        menu_ = std::make_shared<ContextMenu>();
                        const auto offer = [&](const std::string& name, Id id) {
                            add(*menu_, name, [this, id, back] { run([&] { commands::paint(document(), document().selection(), model().materials.has(id) ? id : NONE, back); }); });
                            const Material& it = id == NONE ? usual : model().materials[id];
                            menu_->getItems().get(menu_->getItems().size() - 1)->setGraphic(swatch(it, pictureOf(model(), it), 16));
                        };
                        offer("Default", NONE);
                        std::vector<Id> all = model().materials.ids().list();
                        std::ranges::stable_sort(all, {}, [&](Id m) { return small(model().materials[m].name); });
                        if (const Id brush = context_.editor.paint; model().materials.has(brush))
                        {
                            offer(model().materials[brush].name + " (chosen in Materials)", brush);
                            std::erase(all, brush);
                        }
                        if (!all.empty())
                            menu_->getItems().add(std::make_shared<SeparatorMenuItem>());
                        for (const Id m : all)
                            offer(model().materials[m].name, m);
                        openMenu(*at);
                    });
                    box->getChildren().add(row(label, paint));
                };
                if (faces.size() == selection.size())
                {
                    side("Front", false);
                    side("Back", true);
                }
                else
                    side("Material", false);
                // A box is neither on nor off if some of it is and some is not.
                const auto flag = [&](const std::string& text, bool value, auto set, bool mixed = false) {
                    auto one = check(text, value, [this, set](bool on) { run([&] { set(on); }); });
                    one->setIndeterminate(mixed);
                    box->getChildren().add(one);
                };
                const auto differs = [](const auto& all, const auto& of) { return !all.empty() && std::ranges::any_of(all, [&](const auto& e) { return of(e) != of(*all.begin()); }); };
                const auto isHidden = [&](const Entity& e) -> bool {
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
                if (std::ranges::all_of(selection, [](const Entity& e) { return e.kind == Entity::Kind::Note || e.kind == Entity::Kind::Dimension; }))
                    look(*box, first, std::ranges::any_of(selection, [](const Entity& e) { return e.kind == Entity::Kind::Note; }));
                if (!commands::isLocked(document()) || isHidden(first))
                    flag("Hidden", isHidden(first), [this](bool on) { commands::setHidden(document(), on); }, differs(selection, isHidden));
                if (!instances.empty() || !faces.empty())
                {
                    const bool ofFace = instances.empty();
                    const FaceLook look = ofFace ? d.mesh.faces[*faces.begin()].look : FaceLook{};
                    flag("Casts shadows", ofFace ? look.castsShadows : d.instances[*instances.begin()].castsShadows, [this](bool on) { commands::setCastsShadows(document(), on); });
                    flag("Receives shadows", ofFace ? look.receivesShadows : d.instances[*instances.begin()].receivesShadows, [this](bool on) { commands::setReceivesShadows(document(), on); });
                }
                if (!instances.empty())
                    flag("Locked", d.instances[*instances.begin()].locked, [this](bool on) { commands::setLocked(document(), on); }, differs(instances, [&](Id i) { return d.instances[i].locked; }));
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
                    flag("Soft", d.mesh.edges[*edges.begin()].soft, set(&Edge::soft, "Soften"), differs(edges, [&](Id e) { return d.mesh.edges[e].soft; }));
                    flag("Smooth", d.mesh.edges[*edges.begin()].smooth, set(&Edge::smooth, "Smooth"), differs(edges, [&](Id e) { return d.mesh.edges[e].smooth; }));
                }
                if (selection.size() == 1 && first.kind == Entity::Kind::Section)
                    flag("Active", d.sections[first.id].active, [this, id = first.id](bool on) { commands::activateSection(document(), on ? id : NONE); });
                return box;
            }

        private:
            /// How the selected texts and dimensions look; what is shown is that of the first.
            void look(VBox& box, const Entity& first, bool withNotes)
            {
                const Definition& d = document().activeContent();
                const bool isNote = first.kind == Entity::Kind::Note;
                const Notation& notation = model().notation;
                const OwnWriting own = isNote ? d.notes[first.id].own : d.dimensions[first.id].own;
                const Writing now = isNote ? d.notes[first.id].writing(notation) : d.dimensions[first.id].writing(notation);
                const auto set = [this](std::function<void(OwnWriting&)> how) { run([&] { commands::changeWriting(document(), how); }); };
                static const std::string USUAL = "As in Model Info";

                std::vector<std::string> fonts{USUAL};
                std::ranges::copy(text::Font::getFamilies(), std::back_inserter(fonts));
                if (own.font && std::ranges::find(fonts, *own.font) == fonts.end())
                    fonts.push_back(*own.font); // not on this computer
                const int font = own.font ? static_cast<int>(std::ranges::find(fonts, *own.font) - fonts.begin()) : 0;
                box.getChildren().add(row("Font", choice(fonts, font, [set, fonts](int i) {
                                              set([&](OwnWriting& w) {
                                                  w.font.reset();
                                                  if (i > 0)
                                                      w.font = fonts[static_cast<std::size_t>(i)];
                                              });
                                          })));

                std::vector<int> sizes(SIZES.begin(), SIZES.end());
                if (own.size && std::ranges::find(sizes, *own.size) == sizes.end())
                    sizes.insert(std::ranges::lower_bound(sizes, *own.size), *own.size);
                std::vector<std::string> names{USUAL};
                for (const int size : sizes)
                    names.push_back(std::to_string(size));
                const int size = own.size ? static_cast<int>(std::ranges::find(sizes, *own.size) - sizes.begin()) + 1 : 0;
                box.getChildren().add(row("Size, pixels", choice(names, size, [set, sizes](int i) {
                                              set([&](OwnWriting& w) {
                                                  w.size.reset();
                                                  if (i > 0)
                                                      w.size = sizes[static_cast<std::size_t>(i - 1)];
                                              });
                                          })));

                auto usual = button(USUAL, [set] { set([](OwnWriting& w) { w.color.reset(); }); });
                usual->setDisable(!own.color);
                box.getChildren().add(row("Color", line({color(now.color.value_or(inkOn(model().style.background)), [set](Color c) { set([&](OwnWriting& w) { w.color = c; }); }), usual})));

                const auto withUsual = [](const std::vector<std::string>& all) {
                    std::vector<std::string> some{USUAL};
                    some.insert(some.end(), all.begin(), all.end());
                    return some;
                };
                if (!(isNote && d.notes[first.id].onScreen))
                {
                    const auto end = isNote ? d.notes[first.id].end : d.dimensions[first.id].end;
                    box.getChildren().add(row("Ends", choice(withUsual(ENDINGS), end ? static_cast<int>(*end) + 1 : 0, [this](int i) {
                                                  run([&] { commands::setEnds(document(), i > 0 ? std::optional(static_cast<Notation::End>(i - 1)) : std::nullopt); });
                                              })));
                }
                if (!withNotes)
                {
                    const auto place = d.dimensions[first.id].place;
                    box.getChildren().add(row("Place", choice(withUsual(PLACES), place ? static_cast<int>(*place) + 1 : 0, [this](int i) {
                                                  run([&] { commands::setPlace(document(), i > 0 ? std::optional(static_cast<Notation::Place>(i - 1)) : std::nullopt); });
                                              })));
                }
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
                std::erase_if(chosen_, [this](Id l) { return !model().layers.has(l); });
                rows_.clear();
                remove_ = tool(Icon::Remove, "Delete the chosen layers", [this] { application::Platform::runLater([this] { askRemove(); }); }, canRemove());
                auto space = std::make_shared<Region>();
                HBox::setHgrow(space, Priority::ALWAYS);
                box->getChildren().add(line({tool(Icon::Add, "Add a layer", [this] { add(); }), remove_, space, menuButton(Icon::Details, "Details", [this](ContextMenu& menu) {
                                                 Panel::add(menu, "Select All", [this] {
                                                     const auto all = model().layers.ids().list();
                                                     chosen_ = {all.begin(), all.end()};
                                                     mark();
                                                 });
                                                 Panel::add(menu, "Purge", [this] { purge(); });
                                                 addCheck(menu, "Color by Layer", model().style.colorByLayer, [this] {
                                                     run([&] { document().adjust([](Model& m) { m.style.colorByLayer = !m.style.colorByLayer; }, true); });
                                                 });
                                                 addCheck(menu, "Sort by Name", sorted_, [this] {
                                                     sorted_ = !sorted_;
                                                     settings::set("layer order", sorted_ ? "name" : "age");
                                                     rebuildLater();
                                                 });
                                             })}));
                auto group = std::make_shared<ToggleGroup>();
                const auto head = [](const char* text, double width) {
                    auto one = std::make_shared<Label>(text);
                    one->setMinWidth(width);
                    one->setPrefWidth(width);
                    one->setStyle("-fx-text-fill: #666666; -fx-font-size: 11px;");
                    return one;
                };
                auto names = head("Name", 60);
                names->setMaxWidth(1e6);
                HBox::setHgrow(names, Priority::ALWAYS);
                box->getChildren().add(line({head("", 24), names, head("Visible", 44), head("Color", 56)}));
                std::vector<Id> order = model().layers.ids().list();
                if (sorted_) // the first one stays the first
                    std::ranges::stable_sort(order.begin() + 1, order.end(), {}, [&](Id l) { return small(model().layers[l].name); });
                for (const Id l : order)
                {
                    const Layer layer = model().layers[l];
                    auto active = std::make_shared<RadioButton>();
                    active->setMinWidth(24);
                    active->setToggleGroup(group);
                    active->setSelected(l == model().activeLayer);
                    active->setTooltip(std::make_shared<Tooltip>("Draw on this layer"));
                    active->setOnAction([this, l] { run([&] { commands::activateLayer(document(), l); }); });
                    auto name = field(layer.name, [this, l](const std::string& text) { edit(l, [&](Layer& to) { to.name = text; }); });
                    HBox::setHgrow(name, Priority::ALWAYS);
                    name->setMinWidth(60);
                    auto visible = check("", layer.visible, [this, l](bool on) { run([&] { commands::showLayers(document(), chosen_.contains(l) ? chosen_ : std::set<Id>{l}, on); }); });
                    visible->setMinWidth(44);
                    visible->setDisable(l == model().activeLayer);
                    auto shade = color(layer.color, [this, l](Color c) { edit(l, [&](Layer& to) { to.color = c; }); });
                    std::static_pointer_cast<Region>(shade)->setPrefWidth(56);
                    std::static_pointer_cast<Region>(shade)->setMinWidth(56);
                    shade->setStyle("-fx-color-label-visible: false;");
                    name->focusedProperty().addListener([this, l](const auto&, const bool&, const bool& on) {
                        if (on)
                            choose({l});
                    });
                    if (l == named_) // it has just been made: the first thing is to give it a name
                        application::Platform::runLater([weak = std::weak_ptr(name)] {
                            if (const auto one = weak.lock())
                            {
                                one->requestFocus();
                                one->selectAll();
                            }
                        });
                    auto entry = line({active, name, visible, shade});
                    entry->setPickOnBounds(true);
                    entry->addEventFilter(MouseEvent::MOUSE_PRESSED, [this, l, order](MouseEvent& event) {
                        std::set<Id> some = chosen_;
                        if (event.isShiftDown() && !chosen_.empty())
                        {
                            // From the one that was clicked before to this one.
                            auto from = std::ranges::find(order, last_), to = std::ranges::find(order, l);
                            if (from == order.end())
                                from = to;
                            if (from > to)
                                std::swap(from, to);
                            some = {from, to + 1};
                        }
                        else if (event.isShortcutDown())
                        {
                            if (some.erase(l) == 0)
                                some.insert(l);
                        }
                        else if (!some.contains(l))
                            some = {l};
                        if (!event.isShiftDown())
                            last_ = l;
                        choose(some);
                        if (event.isShiftDown() || event.isShortcutDown())
                            event.consume();
                    });
                    rows_.emplace_back(l, entry);
                    box->getChildren().add(entry);
                }
                named_ = NONE;
                mark();
                return scrolled("layers", box);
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
            void add()
            {
                run([&] {
                    named_ = last_ = commands::addLayer(document());
                    chosen_ = {named_};
                });
            }
            /// Those that "Delete" and "Visible" are for. Nothing is built anew, for the user may be about to write a name.
            void choose(const std::set<Id>& layers)
            {
                chosen_ = layers;
                mark();
            }
            [[nodiscard]] bool canRemove() const { return std::ranges::any_of(chosen_, [](Id l) { return l != 0; }); }
            void mark()
            {
                remove_->setDisable(!canRemove());
                for (const auto& [layer, entry] : rows_)
                    entry->setStyle(chosen_.contains(layer) ? "-fx-background-color: #dce8fa;" : "");
            }
            void purge()
            {
                run([&] {
                    document().begin("Purge Layers");
                    const int gone = document().change().purge(false, false, true);
                    if (gone > 0)
                        document().commit();
                    else
                        document().abort();
                    context_.editor.tell(gone == 0 ? "Something is on every layer." : gone == 1 ? "One empty layer was removed." : std::to_string(gone) + " empty layers were removed.");
                });
            }
            void askRemove()
            {
                std::set<Id> gone = chosen_;
                std::erase_if(gone, [this](Id l) { return l == 0 || !model().layers.has(l); });
                if (gone.empty())
                    return;
                const auto used = model().usedLayers();
                if (std::ranges::none_of(gone, [&](Id l) { return l == model().activeLayer || used.contains(l); }))
                {
                    run([&] { commands::removeLayers(document(), gone, 0); }); // there is nothing to ask about
                    return;
                }
                const Id active = model().activeLayer;
                const bool elsewhere = active != 0 && !gone.contains(active);
                const ButtonType keep("Move to " + model().layers[0].name, ButtonBar::ButtonData::YES), drop("Delete it, too", ButtonBar::ButtonData::NO);
                const ButtonType move("Move to " + model().layers[active].name, ButtonBar::ButtonData::YES);
                Alert alert(Alert::AlertType::CONFIRMATION, gone.size() == 1 ? "What shall happen to what is on the layer?" : "What shall happen to what is on the layers?", keep, drop, ButtonType::CANCEL);
                if (elsewhere)
                    alert.getButtonTypes().add(1, move);
                alert.initOwner(&context_.stage);
                alert.setTitle(APP_NAME);
                alert.setHeaderText(gone.size() == 1 ? "Delete \"" + model().layers[*gone.begin()].name + "\"?" : "Delete " + std::to_string(gone.size()) + " layers?");
                const auto answer = alert.showAndWait();
                if (answer == keep || answer == drop || (elsewhere && answer == move))
                    run([&] { commands::removeLayers(document(), gone, answer == drop ? NONE : answer == keep ? 0 : active); });
            }
            std::set<Id> chosen_;
            Id last_ = 0;      ///< the one that was clicked last
            Id named_ = NONE;  ///< the one whose name is to be written
            std::shared_ptr<Button> remove_;
            std::vector<std::pair<Id, std::shared_ptr<Node>>> rows_;
            bool sorted_ = settings::get("layer order", "age") == "name";
        };

        // ---- Outliner ------------------------------------------------------------------------------

        class Outliner final : public Panel
        {
        public:
            explicit Outliner(Context& context) : Panel(context, "Outliner", 270, 380) {}

        protected:
            std::string state() const override { return std::to_string(document().revision()) + "/" + std::to_string(document().selectionRevision()) + filter_ + "/" + nameOfFile() + (expandAll_ ? "+" : ""); }
            std::shared_ptr<Node> build() override
            {
                auto box = std::make_shared<BorderPane>();
                auto search = field(filter_, [this](const std::string& text) { run([&] { filter_ = text; }); });
                HBox::setHgrow(search, Priority::ALWAYS);
                auto details = menuButton(Icon::Details, "Details", [this](ContextMenu& menu) {
                    add(menu, "Expand All", [this] {
                        expandAll_ = true;
                        rebuildLater();
                    });
                    add(menu, "Collapse All", [this] {
                        expandAll_ = false;
                        expanded_.clear();
                        rebuildLater();
                    });
                    addCheck(menu, "Sort by Name", sorted_, [this] {
                        sorted_ = !sorted_;
                        settings::set("outliner order", sorted_ ? "name" : "age");
                        rebuildLater();
                    });
                });
                auto top = line({std::make_shared<Label>("Filter:"), search, details});
                BorderPane::setMargin(top, Insets(6));
                box->setTop(top);
                places_.clear();
                auto root = std::make_shared<TreeItem<std::string>>(nameOfFile());
                root->setExpanded(true);
                places_[root.get()] = {};
                std::vector<std::shared_ptr<TreeItem<std::string>>> selected;
                fill(*root, Model::ROOT, {}, 0, selected);
                auto tree = std::make_shared<TreeView<std::string>>(root);
                tree->setCellFactory([this](auto&) { return std::make_shared<Entry>(*this); });
                tree->getSelectionModel()->setSelectionMode(SelectionMode::MULTIPLE);
                for (const auto& item : selected)
                    tree->getSelectionModel()->select(item);
                tree->getSelectionModel()->getSelectedItems().addListener([this, weak = std::weak_ptr(tree)](collections::ObservableList<std::shared_ptr<TreeItem<std::string>>>::Change&) {
                    // Not until all of the selection is as it will be.
                    application::Platform::runLater([this, weak] {
                        if (const auto one = weak.lock(); one && one->getScene())
                            choose(*one);
                    });
                });
                tree->setOnMouseClicked([this, tree = tree.get()](MouseEvent& event) {
                    const auto item = tree->getSelectionModel()->getSelectedItem();
                    const auto at = item ? places_.find(item.get()) : places_.end();
                    if (event.getClickCount() == 2 && at != places_.end())
                        run([&] { go(std::vector<Id>(at->second), true); });
                });
                tree->setOnContextMenuRequested([this, tree = tree.get()](ContextMenuEvent& event) {
                    const auto item = tree->getSelectionModel()->getSelectedItem();
                    const auto at = item ? places_.find(item.get()) : places_.end();
                    if (at == places_.end() || at->second.empty())
                        return;
                    choose(*tree);
                    context_.showMenu(*tree, event.getScreenX(), event.getScreenY());
                    event.consume();
                });
                // Entries stay open when the list is made anew.
                for (const auto& [item, place] : places_)
                    if (!place.empty())
                        const_cast<TreeItem<std::string>*>(item)->expandedProperty().addListener([this, place](const auto&, const bool&, const bool& open) {
                            if (open)
                                expanded_.insert(place);
                            else
                                expanded_.erase(place);
                        });
                box->setCenter(tree);
                return box;
            }

        private:
            /// Can be dragged onto another entry, into which the group or component is put then.
            class Entry final : public TreeCell<std::string>
            {
            public:
                explicit Entry(Outliner& of)
                {
                    setOnDragDetected([this, &of](MouseEvent& event) {
                        const auto* place = of.placeOf(getTreeItem());
                        if (!place || place->empty())
                            return;
                        of.dragged_ = *place;
                        input::ClipboardContent content;
                        content.putString(getItem());
                        startDragAndDrop(input::TransferMode::MOVE).setContent(content);
                        event.consume();
                    });
                    setOnDragOver([this, &of](input::DragEvent& event) {
                        const auto* place = of.placeOf(getTreeItem());
                        if (!place || of.dragged_.empty() || *place == of.dragged_)
                            return;
                        event.acceptTransferModes(input::TransferMode::MOVE);
                        event.consume();
                    });
                    setOnDragEntered([this, &of](input::DragEvent&) {
                        if (const auto* place = of.placeOf(getTreeItem()); place && !of.dragged_.empty() && *place != of.dragged_)
                            setStyle("-fx-background-color: #cfe3ff; -fx-text-fill: black;");
                    });
                    setOnDragExited([this](input::DragEvent&) { setStyle(""); });
                    setOnDragDropped([this, &of](input::DragEvent& event) {
                        const auto* place = of.placeOf(getTreeItem());
                        if (!place || of.dragged_.empty())
                            return;
                        event.setDropCompleted(true);
                        event.consume();
                        // Not now: the list is made anew, with this cell in it.
                        application::Platform::runLater([&of, what = of.dragged_, into = *place] { of.put(what, into); });
                    });
                    setOnDragDone([&of](input::DragEvent&) { of.dragged_.clear(); });
                }

            protected:
                void updateItem(const std::string& name, bool empty) override
                {
                    TreeCell::updateItem(name, empty);
                    setText(empty ? "" : name);
                    setGraphic(empty || !getTreeItem() ? nullptr : getTreeItem()->getGraphic());
                }
            };
            [[nodiscard]] const std::vector<Id>* placeOf(const std::shared_ptr<TreeItem<std::string>>& item) const
            {
                const auto at = item ? places_.find(item.get()) : places_.end();
                return at == places_.end() ? nullptr : &at->second;
            }
            void put(const std::vector<Id>& what, const std::vector<Id>& into)
            {
                std::string why;
                run([&] {
                    why = commands::regroup(document(), what, into);
                    if (why.empty())
                        expanded_.insert(into);
                });
                if (!why.empty())
                    context_.editor.tell(why);
            }
            /// Selects in the model what is selected in the list: that which was clicked last, and what is in the same group.
            void choose(TreeView<std::string>& tree)
            {
                const auto* last = placeOf(tree.getSelectionModel()->getSelectedItem());
                if (!last)
                    return;
                const std::vector<Id> place = *last;
                Selection some;
                if (!place.empty())
                    for (const auto& item : tree.getSelectionModel()->getSelectedItems())
                        if (const auto* other = placeOf(item); other && other->size() == place.size() && std::equal(place.begin(), place.end() - 1, other->begin()))
                            some.insert({Entity::Kind::Instance, other->back()});
                own([&] {
                    go(place, false);
                    if (some.size() > 1 && document().path().size() + 1 == place.size())
                        document().select(some);
                });
            }
            std::vector<Id> dragged_;
            [[nodiscard]] std::string nameOfFile() const
            {
                const auto name = context_.file().stem().u8string();
                return name.empty() ? "Untitled" : std::string(name.begin(), name.end());
            }
            bool fill(TreeItem<std::string>& parent, Id definition, const std::vector<Id>& path, int depth, std::vector<std::shared_ptr<TreeItem<std::string>>>& selected)
            {
                bool any = false;
                if (depth > 20)
                    return any;
                const Definition& d = model().definition(definition);
                std::vector<std::pair<std::string, Id>> entries;
                for (const Id i : d.instances.ids())
                {
                    const Instance& instance = d.instances[i];
                    const Definition& inner = model().definition(instance.definition);
                    entries.emplace_back(inner.kind == Definition::Kind::Group ? (instance.name.empty() ? "Group" : instance.name) : (instance.name.empty() ? "" : instance.name + " ") + "<" + inner.name + ">", i);
                }
                if (sorted_)
                    std::ranges::stable_sort(entries, {}, [](const auto& entry) { return small(entry.first); });
                for (auto& [name, i] : entries)
                {
                    const Instance& instance = d.instances[i];
                    if (instance.hidden)
                        name += " (hidden)";
                    if (instance.locked)
                        name += " (locked)";
                    auto item = std::make_shared<TreeItem<std::string>>(name, iconFor(model().definition(instance.definition).kind == Definition::Kind::Group ? Icon::Group : Icon::Component, 15));
                    auto place = path;
                    place.push_back(i);
                    const bool inside = fill(*item, instance.definition, place, depth + 1, selected);
                    if (!filter_.empty() && !inside && small(name).find(small(filter_)) == std::string::npos)
                        continue;
                    const auto& open = document().path();
                    item->setExpanded(!filter_.empty() || expandAll_ || expanded_.contains(place) || (place.size() <= open.size() && std::equal(place.begin(), place.end(), open.begin())));
                    places_[item.get()] = place;
                    if (path == open && document().isSelected({Entity::Kind::Instance, i}))
                        selected.push_back(item);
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
            std::set<std::vector<Id>> expanded_;
            bool expandAll_ = false, sorted_ = settings::get("outliner order", "name") == "name";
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
                for (const std::size_t i : all())
                    text << i << ',';
                text << chosen_ << ' ' << context_.currentScene() << ' ' << shows_ << details_ << ' ' << model().sceneSeconds << ' ' << model().sceneDelay;
                for (const auto& s : model().scenes)
                    text << '|' << s.name << '/' << s.description << s.inAnimation << s.keepsCamera << s.keepsStyle << s.keepsShadows << s.keepsLayers << s.keepsHidden << s.keepsSections << s.keepsAxes << s.picture.get();
                return text.str();
            }
            std::shared_ptr<Node> build() override
            {
                follow();
                if (std::exchange(count_, model().scenes.size()) != model().scenes.size())
                    others_.clear(); // their numbers mean others now
                auto box = column();
                const auto& scenes = model().scenes;
                const bool any = chosen_ < scenes.size(), several = all().size() > 1;
                auto space = std::make_shared<Region>();
                HBox::setHgrow(space, Priority::ALWAYS);
                auto top = line({tool(Icon::Update, "Update: the scene shows what is seen now", [this] { context_.updateScenes(all()); }, any), tool(Icon::Add, "Add a scene of what is seen now", [this] { append(); }),
                                 tool(Icon::Remove, "Delete the scene", [this] { remove(); }, any), tool(Icon::Up, "Earlier", [this] { shift(-1); }, any && !several && chosen_ > 0),
                                 tool(Icon::Down, "Later", [this] { shift(1); }, !several && chosen_ + 1 < scenes.size()), space, menuButton(Icon::List, "How the scenes are listed", [this](ContextMenu& menu) {
                                     for (int i = 0; i < 4; ++i)
                                         addCheck(menu, std::array{"Small Pictures", "Large Pictures", "Details", "List"}[static_cast<std::size_t>(i)], i == shows_, [this, i] {
                                             shows_ = i;
                                             settings::set("scene list", std::to_string(i));
                                             rebuildLater();
                                         });
                                 }),
                                 menuButton(Icon::Details, "Details", [this](ContextMenu& menu) { fillMenu(menu); })});
                top->setSpacing(3);
                box->getChildren().add(top);
                std::shared_ptr<Pane> list;
                if (shows_ < 2)
                    list = std::make_shared<FlowPane>(4, 4);
                else
                    list = std::make_shared<VBox>(3);
                for (std::size_t i = 0; i < scenes.size(); ++i)
                    list->getChildren().add(entryOf(i));
                if (any)
                    box->getChildren().add(list);
                if (scenes.empty())
                    box->getChildren().add(note("A scene keeps the view, the style, the shadows, and what is hidden. Add one to return to this view."));
                if (any && details_)
                {
                    const Scene& scene = scenes[chosen_];
                    const std::size_t i = chosen_;
                    const auto edit = [this, i](const std::function<void(Scene&)>& change) {
                        run([&] {
                            if (i < model().scenes.size())
                                commands::change(document(), "Edit Scene", [&](Model& m) { change(m.scenes[i]); });
                        });
                    };
                    // What can be switched on and off counts for all that are chosen.
                    const auto editAll = [this](const std::function<void(Model&, std::size_t)>& change) {
                        run([&] {
                            if (const auto some = all(); !some.empty())
                                commands::change(document(), some.size() == 1 ? "Edit Scene" : "Edit Scenes", [&](Model& m) {
                                    for (const std::size_t one : some)
                                        change(m, one);
                                });
                        });
                    };
                    if (several)
                        box->getChildren().add(heading(std::to_string(all().size()) + " Scenes"));
                    else
                    {
                        auto name = field(scene.name, [edit](const std::string& text) {
                            if (!text.empty())
                                edit([&](Scene& s) { s.name = text; });
                        });
                        if (std::exchange(renames_, false))
                            application::Platform::runLater([weak = std::weak_ptr(name)] {
                                if (const auto one = weak.lock())
                                {
                                    one->requestFocus();
                                    one->selectAll();
                                }
                            });
                        box->getChildren().add(row("Name", name));
                        box->getChildren().add(row("Description", about(scene.description, [edit](const std::string& text) { edit([&](Scene& s) { s.description = text; }); })));
                    }
                    const auto flag = [&](const char* text, bool Scene::*member) { box->getChildren().add(check(text, scene.*member, [editAll, member](bool on) { editAll([&](Model& m, std::size_t one) { m.scenes[one].*member = on; }); })); };
                    flag("Include in animation", &Scene::inAnimation);
                    box->getChildren().add(heading("Properties to keep"));
                    flag("Camera", &Scene::keepsCamera);
                    flag("Style and fog", &Scene::keepsStyle);
                    flag("Shadows", &Scene::keepsShadows);
                    flag("Visible layers", &Scene::keepsLayers);
                    box->getChildren().add(check("Hidden geometry", scene.keepsHidden, [editAll](bool on) {
                        editAll([&](Model& m, std::size_t one) {
                            if (on && m.scenes[one].mark < 0)
                                commands::keepHidden(m, one);
                            else
                                m.scenes[one].keepsHidden = on;
                        });
                    }));
                    flag("Active section plane", &Scene::keepsSections);
                    flag("Axes", &Scene::keepsAxes);
                }
                if (!details_)
                    return scrolled("scenes", box);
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
                return scrolled("scenes", box);
            }

        private:
            /// Those that are chosen: chosen_ is the one that was clicked last.
            [[nodiscard]] std::set<std::size_t> all() const
            {
                std::set<std::size_t> some = others_;
                some.insert(chosen_);
                some.erase(some.lower_bound(model().scenes.size()), some.end());
                return some;
            }
            void choose(std::size_t scene)
            {
                chosen_ = scene;
                others_.clear();
            }
            void append()
            {
                context_.addScene();
                run([&] { choose(model().scenes.size() - 1); });
            }
            void remove()
            {
                run([&] {
                    const auto gone = all();
                    if (gone.empty())
                        return;
                    const std::size_t first = *gone.begin();
                    context_.removeScenes(gone);
                    choose(first == 0 ? 0 : first - 1);
                });
            }
            void fillMenu(ContextMenu& menu)
            {
                const auto separate = [&] { menu.getItems().add(std::make_shared<SeparatorMenuItem>()); };
                const bool any = chosen_ < model().scenes.size();
                const bool one = all().size() == 1;
                add(menu, "Go to Scene", [this] { context_.goToScene(chosen_); }, any);
                separate();
                add(menu, "Add Scene", [this] { append(); });
                add(menu, one ? "Update Scene" : "Update Scenes...", [this] { application::Platform::runLater([this] { context_.updateScenes(all()); }); }, any);
                add(menu, "Rename Scene", [this] {
                    renames_ = details_ = true;
                    rebuildLater();
                }, any && one);
                add(menu, one ? "Delete Scene" : "Delete Scenes", [this] { remove(); }, any);
                separate();
                add(menu, "Update the Picture", [this] { context_.pictureScenes({chosen_}); }, any && one);
                add(menu, "Add Scene with a Photograph...", [this] { context_.newPhoto(); });
                separate();
                addCheck(menu, "Show Details", details_, [this] {
                    details_ = !details_;
                    settings::set("scene details", details_ ? "on" : "off");
                    rebuildLater();
                });
            }
            /// One scene in the list. A click chooses it, a double-click goes there.
            std::shared_ptr<Node> entryOf(std::size_t i)
            {
                const Scene& scene = model().scenes[i];
                const double width = shows_ == 1 ? 132 : 72;
                std::shared_ptr<Node> picture;
                if (shows_ < 3)
                {
                    auto frame = std::make_shared<StackPane>();
                    frame->setMinSize(width, width * 0.75);
                    frame->setMaxSize(width, width * 0.75);
                    frame->setStyle("-fx-background-color: #c8ccd0;");
                    if (scene.picture)
                        if (const auto known = pictures_.of(scene.picture))
                        {
                            auto view = std::make_shared<image::ImageView>(known);
                            view->setFitWidth(width);
                            view->setFitHeight(width * 0.75);
                            view->setPreserveRatio(true);
                            frame->getChildren().add(view);
                        }
                    picture = frame;
                }
                auto name = std::make_shared<Label>(scene.name);
                name->setMnemonicParsing(false);
                std::shared_ptr<Pane> entry;
                if (shows_ < 2)
                {
                    name->setMaxWidth(width);
                    entry = std::make_shared<VBox>(2);
                    entry->getChildren().addAll(picture, name);
                }
                else if (shows_ == 2)
                {
                    name->setStyle("-fx-font-weight: bold;");
                    auto text = std::make_shared<VBox>(1);
                    text->getChildren().addAll(name, note(scene.description.empty() ? "No description" : scene.description));
                    if (scene.photo)
                        text->getChildren().add(note("With a photograph"));
                    if (!scene.inAnimation)
                        text->getChildren().add(note("Not in the animation"));
                    auto row = line({picture, text});
                    row->setAlignment(Pos::TOP_LEFT);
                    entry = row;
                }
                else
                    entry = line({name});
                entry->setStyle(std::string("-fx-padding: 3; -fx-border-width: 2; -fx-border-color: ") + (all().contains(i) ? "#2f6fd0; -fx-background-color: #dce8fa;" : "transparent; -fx-background-color: white;"));
                entry->setPickOnBounds(true);
                Tooltip::install(*entry, std::make_shared<Tooltip>(scene.description.empty() ? scene.name : scene.name + "\n" + scene.description));
                entry->setOnMouseClicked([this, i, entry = entry.get()](MouseEvent& event) {
                    const bool menu = event.getButton() == MouseButton::SECONDARY, twice = event.getButton() == MouseButton::PRIMARY && event.getClickCount() == 2;
                    if (menu)
                    {
                        if (!all().contains(i))
                            choose(i);
                        menu_ = std::make_shared<ContextMenu>();
                        fillMenu(*menu_);
                        menu_->show(*entry, event.getScreenX(), event.getScreenY());
                    }
                    else
                        application::Platform::runLater([this, i, twice, shift = event.isShiftDown(), more = event.isShortcutDown()] {
                            run([&] {
                                if (shift)
                                    for (std::size_t n = std::min(i, chosen_); n <= std::max(i, chosen_); ++n)
                                        others_.insert(n);
                                else if (more)
                                {
                                    others_ = all();
                                    if (others_.size() > 1 && others_.erase(i) > 0)
                                        chosen_ = *others_.begin();
                                    else
                                    {
                                        others_.insert(i);
                                        chosen_ = i;
                                    }
                                }
                                else
                                    choose(i);
                            });
                            if (twice)
                                context_.goToScene(i);
                        });
                    event.consume();
                });
                return entry;
            }
            void shift(int by)
            {
                const auto to = static_cast<std::ptrdiff_t>(chosen_) + by;
                if (to < 0 || to >= static_cast<std::ptrdiff_t>(model().scenes.size()))
                    return;
                run([&] {
                    context_.moveScene(chosen_, by > 0);
                    choose(static_cast<std::size_t>(to));
                });
            }
            /// Another scene is shown now, by a tab or a key: it is the chosen one here, too.
            void follow()
            {
                const std::size_t now = context_.currentScene();
                if (now != current_ && now < model().scenes.size())
                    choose(now);
                current_ = now;
            }
            std::size_t current_ = static_cast<std::size_t>(-1);
            std::size_t chosen_ = 0;
            std::size_t count_ = 0;
            std::set<std::size_t> others_; ///< that are chosen, too
            bool renames_ = false;         ///< the user wants to write the name
            int shows_ = std::clamp(std::atoi(settings::get("scene list", "2").c_str()), 0, 3); ///< small, large, details, list
            bool details_ = settings::get("scene details", "on") == "on";
            /// The pictures as CNAUI wants them, as long as the scenes have them.
            struct Pictures
            {
                std::shared_ptr<image::Image> of(const std::shared_ptr<const Bytes>& bytes)
                {
                    std::erase_if(known, [](const auto& one) { return one.first.expired(); });
                    for (const auto& [source, picture] : known)
                        if (source.lock() == bytes)
                            return picture;
                    return known.emplace_back(bytes, std::make_shared<image::Image>(std::span<const unsigned char>(*bytes))).second;
                }
                std::vector<std::pair<std::weak_ptr<const Bytes>, std::shared_ptr<image::Image>>> known;
            } pictures_;
        };

        // ---- Shadows -------------------------------------------------------------------------------

        class ShadowPanel final : public Panel
        {
        public:
            explicit ShadowPanel(Context& context) : Panel(context, "Shadows", 340, 450) {}

        protected:
            std::string state() const override
            {
                const Shadows& s = model().shadows;
                std::ostringstream text;
                text << s.shown << s.onFaces << s.onGround << s.fromEdges << s.useSunForShading << ' ' << s.month << ' ' << s.day << ' ' << s.minute << ' ' << s.latitude << ' ' << s.longitude << ' ' << s.zone << ' ' << s.north << ' ' << s.light << ' ' << s.dark;
                return text.str();
            }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                const Shadows& s = model().shadows;
                // Moving a slider makes no steps in the history.
                const auto change = [this](const std::function<void(Shadows&)>& how) { own([&] { document().adjust([&](Model& m) { how(m.shadows); }, true); }); };
                const auto flag = [&](const char* text, bool Shadows::*member) { return check(text, s.*member, [change, member](bool on) { change([&](Shadows& to) { to.*member = on; }); }); };
                box->getChildren().add(check("Show shadows", s.shown, [this](bool on) { run([&] { document().adjust([&](Model& m) { m.shadows.shown = on; }, true); }); }));
                std::vector<double> zones{-12, -11, -10, -9.5, -9, -8, -7, -6, -5, -4, -3.5, -3, -2, -1, 0, 1, 2, 3, 3.5, 4, 4.5, 5, 5.5, 5.75, 6, 6.5, 7, 8, 8.75, 9, 9.5, 10, 10.5, 11, 12, 12.75, 13, 14};
                if (std::ranges::find(zones, s.zone) == zones.end())
                    zones.insert(std::ranges::upper_bound(zones, s.zone), s.zone);
                std::vector<std::string> zoneNames;
                for (const double zone : zones)
                {
                    const int minutes = static_cast<int>(std::lround(std::abs(zone) * 60));
                    std::ostringstream name;
                    name << "UTC" << (zone < 0 ? "-" : "+") << minutes / 60 / 10 << minutes / 60 % 10 << ':' << minutes % 60 / 10 << minutes % 10;
                    zoneNames.push_back(name.str());
                }

                static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
                const auto change2 = [this](const std::function<void(Shadows&)>& how) { run([&] { document().adjust([&](Model& m) { how(m.shadows); }, true); }); };
                const auto small = [](const std::shared_ptr<TextField>& text, double width) {
                    text->setMinWidth(width);
                    text->setPrefWidth(width);
                    return text;
                };
                auto time = small(field(formatClock(s.minute), [change2](const std::string& text) {
                                      const auto to = parseClock(text);
                                      change2([&](Shadows& all) { all.minute = to.value_or(all.minute); });
                                      }), 66);
                auto date = small(field(formatDay(s.month, s.day), [change2](const std::string& text) {
                                      const auto to = parseDay(text);
                                      change2([&](Shadows& all) { std::tie(all.month, all.day) = to.value_or(std::pair{all.month, all.day}); });
                                      }), 66);
                time->setTooltip(std::make_shared<Tooltip>("For instance 13:30 or 1:30 pm"));
                date->setTooltip(std::make_shared<Tooltip>("For instance Nov 8 or 11/8"));
                // The slider goes from sunrise to sunset. A time in the night can be typed; then the slider stands at its end.
                const auto mark = [](const std::string& text) {
                    auto one = std::make_shared<Label>(text);
                    one->setStyle("-fx-text-fill: #666666; -fx-font-size: 10px;");
                    one->setMinWidth(Region::USE_PREF_SIZE);
                    return one;
                };
                const auto spring = [] {
                    auto one = std::make_shared<Region>();
                    HBox::setHgrow(one, Priority::ALWAYS);
                    return one;
                };
                auto rises = mark(""), sets = mark("");
                auto moving = std::make_shared<bool>(true);
                const auto daylight = [this] { return sunriseAndSunset(model().shadows).value_or(std::pair{0, 1439}); };
                const auto [first, last] = daylight();
                auto hours = std::static_pointer_cast<Slider>(slider(first, std::max(first + 1, last), s.minute, [change, moving, time = time.get()](double v) {
                    if (!*moving)
                        return;
                    change([&](Shadows& to) { to.minute = static_cast<int>(v); });
                    time->setText(formatClock(static_cast<int>(v)));
                }));
                const auto sunny = [this, daylight, moving, hours = hours.get(), rises = rises.get(), sets = sets.get()] {
                    const auto [from, to] = daylight();
                    rises->setText(formatClock(from));
                    sets->setText(formatClock(to));
                    *moving = false;
                    hours->setMin(0);
                    hours->setMax(std::max(from + 1, to));
                    hours->setMin(from);
                    hours->setValue(std::clamp(model().shadows.minute, from, std::max(from + 1, to)));
                    *moving = true;
                };
                sunny();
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
                    date->setText(formatDay(month, day));
                    sunny();
                });
                const auto wide = [](const std::shared_ptr<Node>& slider, const std::shared_ptr<Node>& label) {
                    HBox::setHgrow(slider, Priority::ALWAYS);
                    return line({slider, label});
                };
                auto dayMarks = std::make_shared<HBox>();
                dayMarks->getChildren().addAll(rises, spring(), mark("Noon"), spring(), sets);
                auto monthMarks = std::make_shared<HBox>();
                for (const char letter : std::string_view("JFMAMJJASOND"))
                {
                    if (!monthMarks->getChildren().isEmpty())
                        monthMarks->getChildren().add(spring());
                    monthMarks->getChildren().add(mark(std::string(1, letter)));
                }
                const auto marked = [](const std::shared_ptr<Node>& slider, const std::shared_ptr<HBox>& marks) {
                    marks->setPadding(Insets(0, 6, 0, 6));
                    auto both = std::make_shared<VBox>(0);
                    both->getChildren().addAll(slider, marks);
                    return both;
                };
                auto zone = choice(zoneNames, static_cast<int>(std::ranges::find(zones, s.zone) - zones.begin()), [change2, zones](int i) { change2([&](Shadows& to) { to.zone = zones[static_cast<std::size_t>(i)]; }); });
                box->getChildren().addAll(row("Time zone", zone), row("Time", wide(marked(hours, dayMarks), time)), row("Date", wide(marked(year, monthMarks), date)));
                for (const auto& [label, member] : {std::pair{"Light", &Shadows::light}, {"Dark", &Shadows::dark}})
                {
                    auto number = small(field(std::to_string(s.*member), [change2, member](const std::string& text) {
                                            const auto to = parseNumber(text);
                                            change2([&](Shadows& all) { all.*member = to ? static_cast<int>(std::clamp(*to, 0.0, 100.0)) : all.*member; });
                                            }), 66);
                    box->getChildren().add(row(label, wide(slider(0, 100, s.*member, [change, member, number = number.get()](double v) {
                                                               change([&](Shadows& to) { to.*member = static_cast<int>(v); });
                                                               number->setText(std::to_string(static_cast<int>(v)));
                                                           }), number)));
                }
                box->getChildren().add(flag("Use the sun for shading without shadows", &Shadows::useSunForShading));
                box->getChildren().add(heading("Show on"));
                for (const auto& [text, member] : {std::pair{"Faces", &Shadows::onFaces}, {"Ground", &Shadows::onGround}, {"Also from edges without faces", &Shadows::fromEdges}})
                {
                    auto one = flag(text, member);
                    one->setDisable(!s.shown);
                    box->getChildren().add(one);
                }
                box->getChildren().add(heading("Place"));
                const auto number = [&](const char* label, double Shadows::*member, double least, double most) {
                    box->getChildren().add(row(label, field(formatNumber(s.*member, 4), [change2, member, least, most](const std::string& text) {
                                                   if (const auto value = parseNumber(text); value && *value >= least && *value <= most)
                                                       change2([&](Shadows& to) { to.*member = *value; });
                                               })));
                };
                number("Latitude", &Shadows::latitude, -90, 90);
                number("Longitude", &Shadows::longitude, -180, 180);
                number("North angle", &Shadows::north, -360, 360);
                return box;
            }
        };

        // ---- Match Photo ---------------------------------------------------------------------------

        class PhotoPanel final : public Panel
        {
        public:
            explicit PhotoPanel(Context& context) : Panel(context, "Match Photo", 310, 320) {}

        protected:
            std::string state() const override
            {
                const auto scene = context_.editor.photoScene(context_.editor.camera());
                if (!scene)
                    return "none";
                const PhotoMatch& m = *model().scenes[*scene].photo;
                return std::to_string(*scene) + model().scenes[*scene].name + '|' + std::to_string(context_.editor.isMatchingPhoto()) + std::to_string(context_.editor.modelWhileMatching) + std::to_string(m.grid) + ' ' + std::to_string(m.cover) + ' ' + formatLength(m.spacing, model().units);
            }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                Editor& editor = context_.editor;
                const auto scene = editor.photoScene(editor.camera());
                auto fresh = button("New Photo...", [this] { application::Platform::runLater(context_.newPhoto); });
                if (!scene)
                {
                    auto text = std::make_shared<Label>(std::ranges::any_of(model().scenes, [](const Scene& one) { return one.photo.has_value(); }) ? "Show the scene of a photo to change how it is matched." : "A photo of a building or a box shows where it was taken from. Match the camera to it, and draw over it.");
                    text->setWrapText(true);
                    box->getChildren().addAll(line({fresh}), text);
                    return box;
                }
                const bool matching = editor.isMatchingPhoto();
                const std::size_t n = *scene;
                const PhotoMatch& m = *model().scenes[n].photo;
                auto edit = button(matching ? "Done" : "Edit Match", [this, matching, n] {
                    matching ? context_.editor.use(ToolKind::Line) : context_.editor.matchPhoto(n);
                });
                const auto change = [this, n](const std::function<void(PhotoMatch&)>& how) {
                    return [this, n, how](Model& to) {
                        if (n < to.scenes.size() && to.scenes[n].photo)
                            how(*to.scenes[n].photo);
                    };
                };
                box->getChildren().addAll(line({fresh, edit}), heading(model().scenes[n].name));
                box->getChildren().add(check("Show the model while matching", editor.modelWhileMatching, [this](bool on) {
                    context_.editor.modelWhileMatching = on;
                    context_.editor.changed();
                }));
                box->getChildren().add(row("Hide faces", slider(0, 100, m.cover, [this, change](double v) { live("Match Photo", change([v](PhotoMatch& to) { to.cover = static_cast<int>(v); })); })));
                box->getChildren().add(button("Project Textures From Photo", [this] { run([&] { context_.editor.projectPhoto(); }); }));
                box->getChildren().add(heading("Grid"));
                box->getChildren().add(check("Show it while matching", m.grid, [this, change](bool on) { own([&] { commands::change(document(), "Match Photo", change([on](PhotoMatch& to) { to.grid = on; })); }); }));
                box->getChildren().add(row("Spacing", field(formatLength(m.spacing, model().units), [this, change](const std::string& text) {
                                               if (const auto to = parseLength(text, model().units); to && *to >= 1)
                                                   run([&] { commands::change(document(), "Match Photo", change([to](PhotoMatch& one) { one.spacing = *to; })); });
                                           })));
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
                if (const Color b = model().style.background; f.useBackground)
                    text << ' ' << int{b.r} << ',' << int{b.g} << ',' << int{b.b};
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
                const auto recolor = [this](const std::function<void(Fog&)>& how) { run([&] { document().adjust([&](Model& m) { how(m.fog); }, true); }); };
                box->getChildren().add(check("Use the color of the background", f.useBackground, [recolor](bool on) { recolor([&](Fog& to) { to.useBackground = on; }); }));
                box->getChildren().add(row("Color", color(f.useBackground ? model().style.background : f.color, [recolor](Color c) {
                    recolor([&](Fog& to) {
                        to.color = c;
                        to.useBackground = false;
                    });
                })));
                return box;
            }
        };

        // ---- Instructor ----------------------------------------------------------------------------

        /// How to work with the tool in hand.
        class Instructor final : public Panel
        {
        public:
            explicit Instructor(Context& context) : Panel(context, "Instructor", 300, 440) {}

        protected:
            bool isLeft() const override { return true; }
            std::string state() const override { return std::to_string(static_cast<int>(context_.editor.toolKind())); }
            std::shared_ptr<Node> build() override
            {
                const ToolKind kind = context_.editor.toolKind();
                const Instructions& how = instructionsFor(kind);
                auto box = column();
                const auto text = [&box](const std::string& words) {
                    auto label = std::make_shared<Label>(words);
                    label->setWrapText(true);
                    label->setMinHeight(Region::USE_PREF_SIZE);
                    box->getChildren().add(label);
                };
                const auto pairs = [&](const std::string& title, const std::vector<std::pair<std::string, std::string>>& all) {
                    if (all.empty())
                        return;
                    box->getChildren().add(heading(title));
                    for (const auto& [what, meaning] : all)
                        text(what + " \u2013 " + meaning);
                };
                box->getChildren().add(heading(nameOf(kind)));
                text(how.what);
                box->getChildren().add(heading("Steps"));
                for (std::size_t i = 0; i < how.steps.size(); ++i)
                    text(std::to_string(i + 1) + ". " + how.steps[i]);
                pairs("Keys", how.keys);
                pairs("To type", how.typed);
                return scrolled(nameOf(kind), box);
            }
        };

        // ---- Soften Edges --------------------------------------------------------------------------

        class SoftenEdges final : public Panel
        {
        public:
            explicit SoftenEdges(Context& context) : Panel(context, "Soften Edges", 300, 170) {}

        protected:
            std::string state() const override { return document().selected(Entity::Kind::Edge).empty() && document().selected(Entity::Kind::Face).empty() && document().selected(Entity::Kind::Instance).empty() ? "none" : "some"; }
            std::shared_ptr<Node> build() override
            {
                auto box = column();
                if (state() == "none")
                {
                    box->getChildren().add(note("Select edges, faces or groups first."));
                    return box;
                }
                auto shown = std::make_shared<Label>(std::to_string(static_cast<int>(angle_)) + " deg");
                shown->setMinWidth(64);
                auto line1 = slider(0, 180, angle_, [this, shown = shown.get()](double v) {
                    angle_ = v;
                    shown->setText(std::to_string(static_cast<int>(v)) + " deg");
                    apply();
                });
                HBox::setHgrow(line1, Priority::ALWAYS);
                box->getChildren().add(row("Up to", line({line1, shown})));
                box->getChildren().add(check("Smooth normals", smooth_, [this](bool on) {
                    smooth_ = on;
                    apply();
                }));
                box->getChildren().add(check("Soften coplanar", coplanar_, [this](bool on) {
                    coplanar_ = on;
                    apply();
                }));
                return box;
            }

        private:
            /// Shows it at once. As long as nothing else happens it is all one step for Undo.
            void apply()
            {
                own([&] {
                    const Selection chosen = document().selection();
                    if (made_ == document().revision() && chosen == chosen_ && document().canUndo())
                    {
                        document().undo();
                        document().select(chosen);
                    }
                    commands::soften(document(), angle_ * std::numbers::pi / 180, smooth_, coplanar_);
                    made_ = document().revision();
                    chosen_ = document().selection();
                });
            }
            std::uint64_t made_ = 0;
            Selection chosen_;
            double angle_ = 20;
            bool smooth_ = true, coplanar_ = false;
        };

        // ---- Model Info ----------------------------------------------------------------------------

        /// What holds for the whole model, in pages with a list of them at the left.
        class ModelInfo final : public Panel
        {
        public:
            explicit ModelInfo(Context& context) : Panel(context, "Model Info", 520, 400) {}
            void showAnimation() override
            {
                page_ = Page::Animation;
                rebuildLater();
            }

        protected:
            std::string state() const override { return std::to_string(document().revision()) + ' ' + std::to_string(static_cast<int>(page_)) + (nested_ ? " all" : "") + (byComponent_ ? " by" : "") + context_.file().string() + (document().isModified() ? "*" : ""); }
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
            static Row row(const std::string& label, std::shared_ptr<Node> control) { return Panel::row(label, std::move(control), 130); }
            void animation(VBox& box)
            {
                box.getChildren().add(heading("From one scene to the next"));
                const bool moves = model().sceneSeconds > 0;
                box.getChildren().add(check("Move the camera there", moves, [this](bool on) { change("Animation", [&](Model& m) { m.sceneSeconds = on ? 2 : 0; }); }));
                auto time = seconds(&Model::sceneSeconds, 60);
                time->setDisable(!moves);
                box.getChildren().add(row("Seconds it takes", time));
                box.getChildren().add(heading("In an animation"));
                box.getChildren().add(row("Seconds at a scene", seconds(&Model::sceneDelay, 600)));
            }
            /// How pale something is while a group is open, and whether it is there at all.
            void paling(VBox& box, const char* label, double Surroundings::*fade, bool Surroundings::*hides)
            {
                Surroundings& around = context_.editor.surroundings;
                auto pale = slider(0, 0.95, around.*fade, [this, fade](double value) {
                    context_.editor.surroundings.*fade = value;
                    context_.editor.changed();
                });
                pale->setDisable(around.*hides);
                HBox::setHgrow(pale, Priority::ALWAYS);
                auto hide = check("Hide", around.*hides, [this, hides, pale = pale.get()](bool on) {
                    context_.editor.surroundings.*hides = on;
                    pale->setDisable(on);
                    context_.editor.changed();
                });
                hide->setMinWidth(60);
                box.getChildren().add(row(label, line({pale, hide})));
            }
            void components(VBox& box)
            {
                box.getChildren().add(heading("Paleness while a group or component is open"));
                paling(box, "Others of its kind", &Surroundings::fadeSimilar, &Surroundings::hideSimilar);
                paling(box, "Everything else", &Surroundings::fadeRest, &Surroundings::hideRest);
                box.getChildren().add(heading("Axes"));
                box.getChildren().add(check("Show the axes of components", context_.editor.surroundings.componentAxes, [this](bool on) {
                    context_.editor.surroundings.componentAxes = on;
                    context_.editor.changed();
                }));
            }
            void file(VBox& box)
            {
                box.getChildren().add(heading("General"));
                box.getChildren().add(row("Title", field(model().title, [this](const std::string& text) { change("Title", [&](Model& m) { m.title = text; }); })));
                box.getChildren().add(row("Description", about(model().description, [this](const std::string& text) { change("Description", [&](Model& m) { m.description = text; }); })));
                box.getChildren().add(heading("When it is put into another model"));
                alignment(box, Model::ROOT);
                const auto path = context_.file();
                std::error_code none;
                const auto size = path.empty() ? 0 : std::filesystem::file_size(path, none);
                const auto place = path.parent_path().u8string(), name = path.filename().u8string();
                const auto say = [&](const char* label, const std::string& text) {
                    auto shown = std::make_shared<Label>(text);
                    shown->setWrapText(true);
                    box.getChildren().add(row(label, shown));
                };
                box.getChildren().add(heading("File"));
                say("Name", path.empty() ? "Not saved yet" : std::string(name.begin(), name.end()));
                if (path.empty())
                    return;
                say("Folder", std::string(place.begin(), place.end()));
                if (!none)
                    say("Size", size < 1024 * 1024 ? formatNumber(static_cast<double>(size) / 1024, 1) + " KB" : formatNumber(static_cast<double>(size) / 1024 / 1024, 1) + " MB");
            }
            /// The font, the size and the color of some writing.
            void writing(VBox& box, std::string Notation::* font, int Notation::* size, std::optional<Color> Notation::* ink)
            {
                const Notation& now = model().notation;
                std::vector<std::string> fonts{"Usual"};
                std::ranges::copy(text::Font::getFamilies(), std::back_inserter(fonts));
                const auto known = std::ranges::find(fonts, now.*font);
                if (known == fonts.end() && !(now.*font).empty())
                    fonts.push_back(now.*font); // not on this computer
                const int at = (now.*font).empty() ? 0 : static_cast<int>(std::ranges::find(fonts, now.*font) - fonts.begin());
                box.getChildren().add(row("Font", choice(fonts, at, [this, font, fonts](int i) { change("Font of Texts", [&](Model& m) { m.notation.*font = i <= 0 ? "" : fonts[static_cast<std::size_t>(i)]; }); })));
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
                return choice(ENDINGS, static_cast<int>(model().notation.*which), [this, which](int i) { change("Ends of Lines", [&](Model& m) { m.notation.*which = static_cast<Notation::End>(i); }); });
            }
            void dimensions(VBox& box)
            {
                box.getChildren().add(heading("Numbers"));
                writing(box, &Notation::dimensionFont, &Notation::dimensionSize, &Notation::dimensionColor);
                box.getChildren().add(row("Place", choice(PLACES, static_cast<int>(model().notation.place), [this](int i) { change("Place of Numbers", [&](Model& m) { m.notation.place = static_cast<Notation::Place>(i); }); })));
                box.getChildren().add(heading("Lines"));
                box.getChildren().add(row("Ends", ends(&Notation::dimensionEnd)));
                box.getChildren().add(heading("Hide dimensions"));
                const auto least = [this](int Notation::* which, int most) {
                    auto one = field(std::to_string(model().notation.*which), [this, which, most](const std::string& text) {
                        if (const auto value = parseNumber(text); value && *value >= 0 && *value <= most)
                            change("Hide Dimensions", [&](Model& m) { m.notation.*which = static_cast<int>(std::lround(*value)); });
                        else
                            rebuildLater();
                    });
                    one->setPrefColumnCount(5);
                    return one;
                };
                box.getChildren().add(row("Shorter than", line({least(&Notation::shortest, 1000), std::make_shared<Label>("pixels")})));
                box.getChildren().add(row("Seen at less than", line({least(&Notation::flattest, 90), std::make_shared<Label>("degrees")})));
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
                writing(box, &Notation::screenFont, &Notation::screenSize, &Notation::screenColor);
                box.getChildren().add(selecting("Select All of Them", true));
                box.getChildren().add(heading("Texts with a line"));
                writing(box, &Notation::textFont, &Notation::textSize, &Notation::textColor);
                box.getChildren().add(row("End of the line", ends(&Notation::textEnd)));
                box.getChildren().add(selecting("Select All of Them", false));
            }
            void statistics(VBox& box)
            {
                auto what = choice({"The entire model", "Each component"}, byComponent_ ? 1 : 0, [this](int i) {
                    byComponent_ = i == 1;
                    rebuildLater();
                });
                auto inner = check("Count what is in groups, too", nested_, [this](bool on) {
                    nested_ = on;
                    rebuildLater();
                });
                inner->setDisable(byComponent_);
                box.getChildren().add(line({what, inner}));
                auto list = std::make_shared<VBox>(3);
                list->setPadding(Insets(6));
                const auto count = [&](const std::string& label, int n) { list->getChildren().add(Panel::row(label, std::make_shared<Label>(std::to_string(n)), 220)); };
                std::vector<std::pair<std::string, int>> components;
                for (const Id id : model().definitions.ids())
                    if (id != Model::ROOT && model().definition(id).kind == Definition::Kind::Component)
                        components.emplace_back(model().definition(id).name, model().uses(id));
                if (byComponent_)
                {
                    std::ranges::sort(components);
                    for (const auto& [name, uses] : components)
                        count(name, uses);
                    if (components.empty())
                        list->getChildren().add(note("There are no components in this model."));
                }
                else
                {
                    const commands::Statistics all = commands::statisticsOf(model(), Model::ROOT, nested_);
                    count("Edges", all.edges);
                    count("Faces", all.faces);
                    count("Arcs and other curves", all.curves);
                    count("Groups", all.groups);
                    count("Component instances", all.instances);
                    count("Component definitions", static_cast<int>(components.size()));
                    count("Guides", all.guides);
                    count("Guide points", all.guidePoints);
                    count("Section planes", all.sections);
                    count("Texts", all.texts);
                    count("Dimensions", all.dimensions);
                    count("Materials", static_cast<int>(model().materials.size()));
                    count("Layers", static_cast<int>(model().layers.size()));
                    count("Styles", static_cast<int>(model().styles.size()));
                    count("Scenes", static_cast<int>(model().scenes.size()));
                }
                auto shown = scrolled(byComponent_ ? "statistics by" : "statistics", list);
                VBox::setVgrow(shown, Priority::ALWAYS);
                box.getChildren().add(shown);
                const Vec3 size = model().bounds().size();
                const Units& units = model().units;
                box.getChildren().add(row("Size", std::make_shared<Label>(formatLength(size.x, units) + " x " + formatLength(size.y, units) + " x " + formatLength(size.z, units))));
                box.getChildren().add(line({button("Purge Unused", [this] { run([&] { commands::purge(document()); }); }), button("Check the Model", [this] {
                                                run([&] {
                                                    const int removed = commands::repair(document());
                                                    context_.editor.tell(removed == 0 ? "Nothing is wrong with the model." : "Damaged faces and edges that have been taken away: " + std::to_string(removed) + ".");
                                                });
                                            })}));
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
                                                  if (m.units.lengthStep > 0)
                                                      m.units.lengthStep = precisionOf(m.units);
                                              });
                                          })));
                const bool fractions = units.length == Units::Length::FeetAndInches;
                box.getChildren().add(row("Precision", choice(fractions ? std::vector<std::string>{"1\"", "1/2\"", "1/4\"", "1/8\"", "1/16\"", "1/32\"", "1/64\""} : std::vector<std::string>{"0", "0.0", "0.00", "0.000", "0.0000", "0.00000", "0.000000"}, units.decimals,
                                                              [this](int i) { change("Units", [&](Model& m) { m.units.decimals = i; }); })));
                if (!fractions)
                    box.getChildren().add(check("Show the unit", units.showsUnit, [this](bool on) { change("Units", [&](Model& m) { m.units.showsUnit = on; }); }));
                auto step = field(formatLength(units.lengthStep > 0 ? units.lengthStep : precisionOf(units), units), [this](const std::string& text) {
                    const auto to = parseLength(text, model().units);
                    if (to && *to > 0 && *to <= 1e6)
                        change("Units", [&](Model& m) { m.units.lengthStep = *to; });
                    else
                        rebuildLater();
                });
                step->setPrefColumnCount(7);
                step->setDisable(units.lengthStep <= 0);
                box.getChildren().add(line({check("Round drawn lengths to", units.lengthStep > 0, [this](bool on) { change("Units", [&](Model& m) { m.units.lengthStep = on ? precisionOf(m.units) : 0; }); }), step}));
                box.getChildren().add(heading("Angles"));
                box.getChildren().add(row("Precision", choice({"0", "0.0", "0.00", "0.000"}, units.angleDecimals, [this](int i) { change("Units", [&](Model& m) { m.units.angleDecimals = i; }); })));
                static constexpr std::array steps{0.0, 1.0, 5.0, 10.0, 15.0, 22.5, 30.0, 45.0};
                std::vector<std::string> catches{"None"};
                int now = 0;
                for (std::size_t i = 1; i < steps.size(); ++i)
                {
                    catches.push_back("Every " + formatNumber(steps[i], 1) + "°");
                    if (std::abs(steps[i] - units.angleStep) < 1e-6)
                        now = static_cast<int>(i);
                }
                box.getChildren().add(row("Snap at", choice(catches, now, [this](int i) { change("Units", [&](Model& m) { m.units.angleStep = steps[static_cast<std::size_t>(i)]; }); })));
            }
            Page page_ = Page::File;
            bool nested_ = true, byComponent_ = false;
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
        case PanelKind::MatchPhoto: return std::make_unique<PhotoPanel>(context);
        case PanelKind::Fog: return std::make_unique<FogPanel>(context);
        case PanelKind::SoftenEdges: return std::make_unique<SoftenEdges>(context);
        case PanelKind::Instructor: return std::make_unique<Instructor>(context);
        case PanelKind::ModelInfo: return std::make_unique<ModelInfo>(context);
        }
        return nullptr;
    }
}
