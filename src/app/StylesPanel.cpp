// SPDX-License-Identifier: MIT
#include <algorithm>
#include <sstream>

#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "app/Browser.hpp"
#include "app/ColorEditor.hpp"
#include "core/Collections.hpp"
#include "core/Library.hpp"
#include "core/Preview.hpp"

namespace sketch::app
{
    namespace
    {
        std::string keyOf(const Style& s)
        {
            std::ostringstream key;
            key << static_cast<int>(s.faces) << s.xray << s.edges << s.backEdges << s.profiles << s.depthCue << s.extension << s.endpoints << s.jitter << s.showSky << s.showGround << s.groundFromBelow << s.showAxes << s.showGuides << s.showHidden << s.showSections << s.sectionCuts << s.colorByLayer
                << s.transparency << s.showWatermarks << static_cast<int>(s.edgeColors);
            for (const int n : {s.profileWidth, s.extensionLength, s.depthCueWidth, s.endpointLength, s.sectionCutWidth})
                key << ' ' << n;
            for (const Color c : {s.edge, s.front, s.back, s.background, s.sky, s.ground, s.selected, s.locked, s.guides, s.inactiveSection, s.activeSection, s.sectionCut})
                key << ' ' << int{c.r} << ',' << int{c.g} << ',' << int{c.b} << ',' << int{c.a};
            for (const Watermark& w : s.watermarks)
                key << '|' << w.name << '/' << w.texture << '/' << w.inFront << w.opacity << '/' << static_cast<int>(w.fit) << '/' << w.scale << '/' << w.x << '/' << w.y;
            return key.str();
        }

        class Styles final : public Browser
        {
        public:
            explicit Styles(Context& context) : Browser(context, "Styles", 300, 580, "Styles", ".csks", {"Select", "Edit", "Mix"}, false) {}

        protected:
            std::vector<std::string> groups() const override
            {
                std::vector<std::string> names;
                for (const auto& entry : library::styles())
                    if (std::ranges::find(names, entry.group) == names.end())
                        names.push_back(entry.group);
                return names;
            }

            std::string content() const override
            {
                std::ostringstream text;
                text << static_cast<int>(part_) << watermark_ << '/' << model().activeStyle << keyOf(model().style);
                for (const StylePart p : mixed_)
                    text << ' ' << static_cast<int>(p);
                for (const NamedStyle& one : model().styles)
                    text << '|' << one.name << '/' << one.description << keyOf(one.style);
                return text.str();
            }

            std::shared_ptr<Node> header() override
            {
                const bool changed = commands::isStyleChanged(model());
                const NamedStyle now = active();
                auto right = std::make_shared<VBox>(6);
                right->getChildren().add(field(now.name, [this](const std::string& text) { run([&] { commands::renameStyle(document(), model().activeStyle, text, active().description); }); }));
                right->getChildren().add(about(now.description, [this](const std::string& text) { run([&] { commands::renameStyle(document(), model().activeStyle, active().name, text); }); }));
                auto update = tool(Icon::Update, "Update the style with the changes", [this] { run([&] { commands::updateStyle(document()); }); }, changed);
                auto create = tool(Icon::Create, "Create a new style from what is shown", [this] { run([&] { commands::createStyle(document()); }); });
                auto state = std::make_shared<Label>(changed ? "Changed" : "");
                state->setStyle("-fx-text-fill: #a05010; -fx-font-size: 11px;");
                right->getChildren().add(line({create, update, state}));
                HBox::setHgrow(right, Priority::ALWAYS);
                auto row = line({framed(pictureOf(model().style, 84), 84), right});
                row->setAlignment(Pos::TOP_LEFT);
                return row;
            }

            std::vector<Item> itemsOf(const Collection& collection) override
            {
                std::vector<Item> items;
                if (collection.kind == Collection::Kind::InModel)
                {
                    for (std::size_t i = 0; i < model().styles.size(); ++i)
                    {
                        const NamedStyle one = model().styles[i];
                        items.push_back({one.name, one.description, [this, one](int size) { return pictureOf(one.style, size); }, i == model().activeStyle, i == model().activeStyle && !commands::isStyleChanged(model()),
                                         [this, i, one] {
                                             if (!mix(one.style, commands::picturesOf(model(), one.style)))
                                                 run([&] { commands::useStyle(document(), i); });
                                         },
                                         [this, i, one](ContextMenu& menu) {
                                             add(menu, "Edit", [this, i] {
                                                 run([&] { commands::useStyle(document(), i); });
                                                 showPage(1);
                                             });
                                             addSaving(menu, one.name, [this, one](const std::filesystem::path& path) { save(path, one, commands::picturesOf(model(), one.style)); });
                                             add(menu, "Delete", [this, i] { run([&] { commands::removeStyle(document(), i); }); }, model().styles.size() > 1);
                                         }});
                    }
                    return items;
                }
                const auto offer = [&](const NamedStyle& one, const commands::Pictures& pictures, std::function<void(ContextMenu&)> menu) {
                    items.push_back({one.name, one.description, [this, one](int size) { return pictureOf(one.style, size); }, false, active().name == one.name && model().style == one.style,
                                     [this, one, pictures] {
                                         if (!mix(one.style, pictures))
                                             run([&] { commands::addStyle(document(), one, pictures); });
                                     },
                                     std::move(menu)});
                };
                if (collection.kind == Collection::Kind::Library)
                {
                    for (const auto& entry : library::styles())
                        if (entry.group == collection.name)
                        {
                            const NamedStyle one{entry.name, entry.description, entry.style};
                            offer(one, {}, [this, one](ContextMenu& menu) { addSaving(menu, one.name, [one](const std::filesystem::path& path) { save(path, one, {}); }); });
                        }
                    return items;
                }
                for (const auto& path : collections::filesOf(collection.path, extension()))
                    try
                    {
                        const auto one = file::readStyle(file::readBytes(path));
                        offer(one.style, one.pictures, [this, path](ContextMenu& menu) { addDeleting(menu, path); });
                    }
                    catch (const std::exception&)
                    {
                        // One bad file does not spoil the others.
                    }
                return items;
            }

            void moreDetails(ContextMenu& menu) override
            {
                add(menu, "Purge Unused", [this] { run([&] { commands::purgeStyles(document()); }); }, model().styles.size() > 1);
            }

            void writeAll(const Collection& from, const std::filesystem::path& directory) override
            {
                const auto write = [&](const NamedStyle& one, const commands::Pictures& pictures) { save(collections::freePath(directory, one.name, extension()), one, pictures); };
                if (from.kind == Collection::Kind::InModel)
                    for (const NamedStyle& one : model().styles)
                        write(one, commands::picturesOf(model(), one.style));
                else if (from.kind == Collection::Kind::Library)
                {
                    for (const auto& entry : library::styles())
                        if (entry.group == from.name)
                            write({entry.name, entry.description, entry.style}, {});
                }
                else
                    for (const auto& path : collections::filesOf(from.path, extension()))
                        std::filesystem::copy_file(path, collections::freePath(directory, collections::nameOf(path), extension()));
            }

            std::shared_ptr<Node> page(int number) override { return number == 1 ? editing() : mixing(); }

        private:
            struct PartOf
            {
                StylePart part;
                Icon icon;
                const char* name;
            };
            static constexpr PartOf PARTS[] = {{StylePart::Edges, Icon::EdgePart, "Edges"},
                                               {StylePart::Faces, Icon::FacePart, "Faces"},
                                               {StylePart::Background, Icon::BackgroundPart, "Background"},
                                               {StylePart::Watermarks, Icon::WatermarkPart, "Watermarks"},
                                               {StylePart::Modeling, Icon::ModelingPart, "Modeling"}};

            [[nodiscard]] const NamedStyle& active() const { return model().styles[std::min(model().activeStyle, model().styles.size() - 1)]; }
            PicturePtr pictureOf(const Style& style, int size)
            {
                return kept(keyOf(style) + "@" + std::to_string(size), [&] { return previewOf(style, size); });
            }
            static void save(const std::filesystem::path& path, const NamedStyle& style, const commands::Pictures& pictures) { file::writeBytes(path, file::write(file::StyleFile{style, pictures})); }

            /// On the page for mixing a style that is clicked gives only the chosen parts. @return whether it did
            bool mix(const Style& from, const commands::Pictures& pictures)
            {
                if (pageShown() != 2)
                    return false;
                if (mixed_.empty())
                    context_.editor.tell("Choose first which parts to take from the style.");
                else
                    run([&] { commands::mixStyle(document(), from, pictures, {mixed_.begin(), mixed_.end()}); });
                return true;
            }

            std::shared_ptr<Node> mixing()
            {
                auto pane = std::make_shared<BorderPane>();
                auto box = std::make_shared<VBox>(4);
                box->getChildren().add(note("Choose parts, then click a style below: only these parts are taken from it."));
                auto parts = std::make_shared<HBox>(3);
                for (const PartOf& one : PARTS)
                {
                    auto toggle = std::make_shared<ToggleButton>();
                    toggle->setGraphic(iconFor(one.icon, 24));
                    toggle->setPadding(Insets(5));
                    toggle->setTooltip(std::make_shared<Tooltip>(one.name));
                    toggle->setSelected(mixed_.contains(one.part));
                    toggle->setOnAction([this, part = one.part] {
                        run([&] {
                            if (!mixed_.erase(part))
                                mixed_.insert(part);
                        });
                    });
                    parts->getChildren().add(toggle);
                }
                box->getChildren().add(parts);
                BorderPane::setMargin(box, Insets(0, 0, 6, 0));
                pane->setTop(box);
                pane->setCenter(shelf(0));
                return pane;
            }

            // ---- editing ---------------------------------------------------------------------------

            void change(const std::function<void(Style&)>& how)
            {
                commands::change(document(), "Style", [&](Model& m) { how(m.style); });
            }
            std::shared_ptr<CheckBox> flag(const char* text, bool Style::*member)
            {
                return check(text, model().style.*member, [this, member](bool on) { run([&] { change([&](Style& to) { to.*member = on; }); }); });
            }
            std::shared_ptr<Node> shade(const char* text, Color Style::*member)
            {
                return row(text, color(model().style.*member, [this, member](Color c) { run([&] { change([&](Style& to) { to.*member = c; }); }); }));
            }
            std::shared_ptr<Node> number(int Style::*member)
            {
                auto line = field(std::to_string(model().style.*member), [this, member](const std::string& text) {
                    run([&] {
                        if (const auto value = parseNumber(text); value && *value >= 1 && *value <= 50)
                            change([&](Style& to) { to.*member = static_cast<int>(*value); });
                    });
                });
                line->setPrefWidth(44);
                return line;
            }
            /// A box and the number that belongs to it at the right edge.
            /// What says nothing as long as the box is not checked cannot be changed then.
            static void needs(const std::shared_ptr<CheckBox>& box, const std::shared_ptr<Node>& what)
            {
                what->setDisable(!box->isSelected());
                box->selectedProperty().addListener([what](const auto&, const bool&, const bool& on) { what->setDisable(!on); });
            }

            std::shared_ptr<Node> flagged(const char* text, bool Style::*member, int Style::*value)
            {
                auto box = flag(text, member);
                HBox::setHgrow(box, Priority::ALWAYS);
                box->setMaxWidth(100000);
                auto width = number(value);
                needs(box, width);
                return line({box, width});
            }

            std::shared_ptr<Node> editing()
            {
                auto pages = std::make_shared<HBox>(3);
                auto group = std::make_shared<ToggleGroup>();
                for (const PartOf& one : PARTS)
                {
                    auto toggle = std::make_shared<ToggleButton>();
                    toggle->setGraphic(iconFor(one.icon, 24));
                    toggle->setPadding(Insets(5));
                    toggle->setTooltip(std::make_shared<Tooltip>(one.name));
                    toggle->setToggleGroup(group);
                    toggle->setSelected(part_ == one.part);
                    toggle->setOnAction([this, part = one.part] {
                        run([&] { part_ = part; });
                        rebuildLater();
                    });
                    pages->getChildren().add(toggle);
                }
                auto box = column();
                switch (part_)
                {
                case StylePart::Edges: fillEdges(*box); break;
                case StylePart::Faces: fillFaces(*box); break;
                case StylePart::Background: fillBackground(*box); break;
                case StylePart::Watermarks: fillWatermarks(*box); break;
                case StylePart::Modeling: fillModeling(*box); break;
                }
                auto pane = std::make_shared<BorderPane>();
                pane->setTop(pages);
                pane->setCenter(scrolled("edit" + std::to_string(static_cast<int>(part_)), box));
                return pane;
            }

            void fillEdges(VBox& box)
            {
                box.getChildren().add(heading("Edges"));
                box.getChildren().addAll(flag("Edges", &Style::edges), flag("Back edges", &Style::backEdges));
                box.getChildren().addAll(flagged("Profiles", &Style::profiles, &Style::profileWidth), flagged("Depth cue", &Style::depthCue, &Style::depthCueWidth), flagged("Extension", &Style::extension, &Style::extensionLength), flagged("Endpoints", &Style::endpoints, &Style::endpointLength));
                box.getChildren().add(flag("Jitter", &Style::jitter));
                box.getChildren().add(row("Color", choice({"All same", "By material", "By axis"}, static_cast<int>(model().style.edgeColors), [this](int i) { run([&] { change([&](Style& to) { to.edgeColors = static_cast<Style::EdgeColors>(i); }); }); })));
                box.getChildren().add(shade("Edges", &Style::edge));
            }

            void fillFaces(VBox& box)
            {
                box.getChildren().add(heading("Faces"));
                box.getChildren().addAll(shade("Front", &Style::front), shade("Back", &Style::back));
                box.getChildren().add(heading("Show as"));
                static constexpr const char* names[] = {"Wireframe", "Hidden line", "Shaded", "Shaded with textures", "Monochrome"};
                auto group = std::make_shared<ToggleGroup>();
                for (int i = 0; i < 5; ++i)
                {
                    auto one = std::make_shared<RadioButton>(names[i]);
                    one->setToggleGroup(group);
                    one->setSelected(static_cast<int>(model().style.faces) == i);
                    one->setOnAction([this, i] { run([&] { change([&](Style& to) { to.faces = static_cast<Style::Faces>(i); }); }); });
                    box.getChildren().add(one);
                }
                box.getChildren().addAll(flag("X-ray", &Style::xray), flag("Transparent materials", &Style::transparency));
            }

            void fillBackground(VBox& box)
            {
                box.getChildren().add(heading("Background"));
                auto sky = flag("Sky", &Style::showSky), ground = flag("Ground", &Style::showGround), below = flag("Ground also from below", &Style::groundFromBelow);
                auto skyShade = shade("Sky", &Style::sky), groundShade = shade("Ground", &Style::ground);
                box.getChildren().addAll(shade("Background", &Style::background), sky, skyShade, ground, groundShade);
                auto percent = std::make_shared<Label>(std::to_string(std::lround((255 - model().style.ground.a) / 2.55)) + " %");
                percent->setMinWidth(44);
                auto track = std::make_shared<Track>(
                    1 - model().style.ground.a / 255.0,
                    [g = model().style.ground](double v) {
                        const auto part = [&](std::uint8_t p) { return static_cast<std::uint8_t>(p * (1 - v) + 240 * v); };
                        return Color{part(g.r), part(g.g), part(g.b), 255};
                    },
                    [this, percent = percent.get()](double v) {
                        percent->setText(std::to_string(std::lround(v * 100)) + " %");
                        live("Style", [v](Model& m) { m.style.ground.a = static_cast<std::uint8_t>(std::lround((1 - v) * 255)); });
                    });
                HBox::setHgrow(track, Priority::ALWAYS);
                auto through = line({track, percent});
                box.getChildren().addAll(note("Transparency of the ground"), through, below);
                needs(sky, skyShade);
                for (const std::shared_ptr<Node>& one : {std::static_pointer_cast<Node>(groundShade), std::static_pointer_cast<Node>(through), std::static_pointer_cast<Node>(below)})
                    needs(ground, one);
            }

            void fillWatermarks(VBox& box)
            {
                const auto& marks = model().style.watermarks;
                const int many = static_cast<int>(marks.size());
                watermark_ = std::clamp(watermark_, 0, std::max(0, many - 1));
                box.getChildren().add(heading("Watermarks"));
                box.getChildren().add(flag("Display watermarks", &Style::showWatermarks));
                const auto put = [this](bool inFront) {
                    application::Platform::runLater([this, inFront] {
                        if (const auto picture = choosePicture(context_))
                            run([&] {
                                commands::addWatermark(document(), picture->first, picture->second, inFront);
                                const auto& all = model().style.watermarks;
                                for (std::size_t i = 0; i < all.size(); ++i)
                                    if (all[i].inFront == inFront)
                                        watermark_ = static_cast<int>(i);
                            });
                    });
                };
                const auto move = [this](int by) {
                    run([&] {
                        change([&](Style& to) {
                            const auto at = static_cast<std::size_t>(watermark_), other = static_cast<std::size_t>(watermark_ + by);
                            if (other < to.watermarks.size())
                            {
                                std::swap(to.watermarks[at], to.watermarks[other]);
                                std::swap(to.watermarks[at].inFront, to.watermarks[other].inFront);
                            }
                        });
                        watermark_ += by;
                    });
                };
                box.getChildren().add(line({tool(Icon::Add, "Add a picture behind the model...", [put] { put(false); }), tool(Icon::Create, "Add a picture in front of the model...", [put] { put(true); }),
                                            tool(Icon::Remove, "Remove the picture", [this] { run([&] { change([&](Style& to) { to.watermarks.erase(to.watermarks.begin() + watermark_); }); }); }, many > 0),
                                            tool(Icon::Up, "Nearer", [move] { move(1); }, watermark_ + 1 < many), tool(Icon::Down, "Farther", [move] { move(-1); }, watermark_ > 0)}));
                if (many == 0)
                {
                    box.getChildren().add(note("A watermark is a picture behind the model or in front of it."));
                    return;
                }
                // The nearest is at the top; the model is between them.
                auto group = std::make_shared<ToggleGroup>();
                bool model_ = false;
                const auto space = [&] {
                    auto label = std::make_shared<Label>("- Model Space -");
                    label->setStyle("-fx-text-fill: #606870;");
                    box.getChildren().add(label);
                    model_ = true;
                };
                for (int i = many - 1; i >= 0; --i)
                {
                    const Watermark& one = marks[static_cast<std::size_t>(i)];
                    if (!one.inFront && !model_)
                        space();
                    auto name = std::make_shared<RadioButton>(one.name);
                    name->setMnemonicParsing(false);
                    name->setToggleGroup(group);
                    name->setSelected(i == watermark_);
                    name->setOnAction([this, i] { run([&] { watermark_ = i; }); });
                    box.getChildren().add(name);
                }
                if (!model_)
                    space();

                const Watermark now = marks[static_cast<std::size_t>(watermark_)];
                const auto edit = [this](const std::function<void(Watermark&)>& how) {
                    run([&] { change([&](Style& to) { how(to.watermarks[static_cast<std::size_t>(watermark_)]); }); });
                };
                box.getChildren().add(heading("Picture"));
                box.getChildren().add(row("Name", field(now.name, [edit](const std::string& text) { edit([&](Watermark& w) { w.name = text; }); })));
                box.getChildren().add(row("Lies", choice({"Behind the model", "In front of it"}, now.inFront ? 1 : 0, [this](int i) {
                                              run([&] {
                                                  change([&](Style& to) {
                                                      // Those in front come last.
                                                      Watermark one = to.watermarks[static_cast<std::size_t>(watermark_)];
                                                      one.inFront = i == 1;
                                                      to.watermarks.erase(to.watermarks.begin() + watermark_);
                                                      const auto at = std::ranges::find_if(to.watermarks, &Watermark::inFront);
                                                      watermark_ = static_cast<int>(at - to.watermarks.begin());
                                                      to.watermarks.insert(at, one);
                                                  });
                                              });
                                          })));
                box.getChildren().add(row("Shown", choice({"Stretched over the view", "As large as fits", "Side by side", "At one place"}, static_cast<int>(now.fit), [edit](int i) { edit([&](Watermark& w) { w.fit = static_cast<Watermark::Fit>(i); }); })));
                const auto slider = [&](const char* name, double value, const std::function<void(Watermark&, double)>& set) {
                    auto track = std::make_shared<Track>(
                        value, [](double v) { const auto g = static_cast<std::uint8_t>(235 - v * 150); return Color{g, g, 235, 255}; }, [this, set, at = static_cast<std::size_t>(watermark_)](double v) {
                            live("Style", [&](Model& m) {
                                if (at < m.style.watermarks.size())
                                    set(m.style.watermarks[at], v);
                            });
                        });
                    box.getChildren().add(row(name, track));
                };
                slider("Opacity", now.opacity / 100.0, [](Watermark& w, double v) { w.opacity = static_cast<int>(std::lround(v * 100)); });
                if (now.fit == Watermark::Fit::Tile || now.fit == Watermark::Fit::Place)
                    slider("Size", now.scale, [](Watermark& w, double v) { w.scale = std::max(0.02, v); });
                if (now.fit == Watermark::Fit::Place)
                {
                    slider("Left to right", now.x, [](Watermark& w, double v) { w.x = v; });
                    slider("Top to bottom", now.y, [](Watermark& w, double v) { w.y = v; });
                }
            }

            void fillModeling(VBox& box)
            {
                box.getChildren().add(heading("Colors"));
                box.getChildren().addAll(shade("Selected", &Style::selected), shade("Locked", &Style::locked), shade("Guides", &Style::guides), shade("Inactive cut", &Style::inactiveSection), shade("Active cut", &Style::activeSection), shade("Section cuts", &Style::sectionCut));
                box.getChildren().add(row("Cut width", number(&Style::sectionCutWidth)));
                box.getChildren().add(heading("Show"));
                box.getChildren().addAll(flag("Hidden geometry", &Style::showHidden), flag("Color by layer", &Style::colorByLayer), flag("Guides", &Style::showGuides), flag("Section planes", &Style::showSections), flag("Section cuts", &Style::sectionCuts), flag("Model axes", &Style::showAxes));
            }

            StylePart part_ = StylePart::Edges;
            int watermark_ = 0;
            std::set<StylePart> mixed_;
        };
    }

    std::unique_ptr<Panel> makeStyles(Context& context) { return std::make_unique<Styles>(context); }
}
