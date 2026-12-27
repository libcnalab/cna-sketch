// SPDX-License-Identifier: MIT
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>

#include "CNAUI/application/HostServices.hpp"
#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"
#include "app/Browser.hpp"
#include "app/ColorEditor.hpp"
#include "app/Configuration.hpp"
#include "app/Files.hpp"
#include "app/Programs.hpp"
#include "core/Collections.hpp"
#include "core/Colors.hpp"
#include "core/Library.hpp"

namespace sketch::app
{
    namespace
    {
        std::string keyOf(const Material& m)
        {
            std::ostringstream key;
            const Color b = m.base.value_or(Color{});
            key << m.texture << '/' << int{m.color.r} << ',' << int{m.color.g} << ',' << int{m.color.b} << ',' << int{m.color.a} << '/' << (m.isTinted() ? 1 : 0) << int{b.r} << ',' << int{b.g} << ',' << int{b.b} << m.colorize;
            return key.str();
        }
        /// What one sees through is shown over squares.
        void overSquares(Image& picture, std::uint8_t alpha)
        {
            const int part = std::max(4, picture.width / 8);
            for (int y = 0; y < picture.height; ++y)
                for (int x = 0; x < picture.width; ++x)
                {
                    std::uint8_t* p = &picture.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x)) * 4];
                    const int a = p[3] * alpha / 255, under = (x / part + y / part) % 2 != 0 ? 190 : 245;
                    for (int c = 0; c < 3; ++c)
                        p[c] = static_cast<std::uint8_t>((p[c] * a + under * (255 - a)) / 255);
                    p[3] = 255;
                }
        }

        /// A picture that is open in another program: tells whenever it was saved there.
        class OpenPicture
        {
        public:
            OpenPicture(std::filesystem::path path, std::function<void()> saved)
                : path_(std::move(path)), watch_([path = path_, saved = std::move(saved)](const std::stop_token& stop) {
                      std::mutex mutex;
                      std::condition_variable_any sleeping;
                      std::error_code error;
                      auto known = std::filesystem::last_write_time(path, error);
                      bool waiting = false;
                      for (auto last = known; !stop.stop_requested();)
                      {
                          std::unique_lock lock(mutex);
                          sleeping.wait_for(lock, stop, std::chrono::milliseconds(700), [] { return false; });
                          const auto now = std::filesystem::last_write_time(path, error);
                          if (error)
                              continue; // some programs put a new file in the place of the old one
                          // Not while it is still being written.
                          waiting = waiting || now != known;
                          if (waiting && now == last && !stop.stop_requested())
                          {
                              known = now;
                              waiting = false;
                              application::Platform::runLater(saved);
                          }
                          last = now;
                      }
                  })
            {
            }
            ~OpenPicture()
            {
                watch_.request_stop();
                watch_.join();
                std::error_code error;
                std::filesystem::remove(path_, error);
                std::filesystem::remove(path_.parent_path(), error); // only if it is empty
            }
            OpenPicture(const OpenPicture&) = delete;
            OpenPicture& operator=(const OpenPicture&) = delete;
            [[nodiscard]] const std::filesystem::path& path() const { return path_; }
            /// The pictures that it has given to the material, and the first one.
            std::vector<std::shared_ptr<const Bytes>> versions;

        private:
            std::filesystem::path path_;
            std::jthread watch_;
        };

        class Materials final : public Browser
        {
        public:
            explicit Materials(Context& context) : Browser(context, "Materials", 312, 640, "Materials", ".cskm", {"Select", "Edit"}, false) {}

        protected:
            std::vector<std::string> groups() const override { return library::materialGroups(); }

            std::string content() const override
            {
                std::ostringstream text;
                text << chosen() << context_.editor.newPaint.has_value() << (context_.editor.newPaint ? context_.editor.newPaint->material.name : "") << static_cast<int>(mode_) << linked_ << context_.editor.isPicking() << commands::isShared(document(), chosen());
                const Color d = model().style.front;
                text << int{d.r} << ',' << int{d.g} << ',' << int{d.b};
                for (const Id m : model().materials.ids())
                    text << '|' << m << model().materials[m].name << keyOf(model().materials[m]) << model().materials[m].width << 'x' << model().materials[m].height;
                for (const Id m : used())
                    text << ' ' << m;
                return text.str();
            }

            std::shared_ptr<Node> header() override
            {
                const Id id = chosen();
                const Material now = shown();
                preview_ = std::make_shared<image::ImageView>(shownPicture(76));
                preview_->setFitWidth(76);
                preview_->setFitHeight(76);
                auto frame = std::make_shared<StackPane>();
                frame->getChildren().add(preview_);
                frame->setStyle("-fx-border-color: #8c949c;");
                frame->setMinSize(78, 78);
                frame->setMaxSize(78, 78);

                std::shared_ptr<Node> name;
                if (id != NONE)
                    name = field(now.name, [this, id](const std::string& text) { run([&] { edit(id, [&](Material& m) { m.name = text; }); }); });
                else
                {
                    auto fixed = std::make_shared<TextField>(now.name);
                    fixed->setEditable(false);
                    name = fixed;
                }
                auto create = tool(Icon::Create, "Create a new material like this one", [this] { create_(); });
                auto usual = tool(Icon::Default, "Take the default material", [this] { run([&] { take(NONE); }); });
                auto sample = tool(Icon::Eyedropper, "Take a material from the model: click it there", [this] {
                    pick("Click what has the material.", [this](Vec2 at) {
                        if (const auto shown = context_.editor.materialAt(at))
                        {
                            context_.editor.choosePaint(shown->material, shown->sample);
                            bucket();
                        }
                    });
                });
                auto right = std::make_shared<VBox>(6);
                auto about = std::make_shared<Label>(context_.editor.newPaint ? "Not in the model yet" : now.texture.empty() ? (id == NONE ? "" : "Color") : formatLength(now.width, model().units) + " x " + formatLength(now.height, model().units));
                about->setStyle("-fx-text-fill: #606870; -fx-font-size: 11px;");
                right->getChildren().addAll(name, line({create, usual, sample}), about);
                HBox::setHgrow(right, Priority::ALWAYS);
                auto row = line({frame, right});
                row->setAlignment(Pos::TOP_LEFT);
                return row;
            }

            std::vector<Item> itemsOf(const Collection& collection) override
            {
                std::vector<Item> items;
                if (collection.kind == Collection::Kind::InModel)
                {
                    const auto inUse = used();
                    const Material usual = defaultMaterial();
                    items.push_back({usual.name, "", [this](int size) { return defaultPicture(size); }, false, chosen() == NONE && !context_.editor.newPaint, [this] { run([&] { take(NONE); }); }, {}});
                    std::vector<Id> all = model().materials.ids().list();
                    std::ranges::sort(all, {}, [&](Id m) { return model().materials[m].name; });
                    for (const Id m : all)
                    {
                        const Material material = model().materials[m];
                        items.push_back({material.name, "", [this, material](int size) { return pictureOf(material, size); }, inUse.contains(m), m == chosen(), [this, m] { run([&] { take(m); }); }, [this, m](ContextMenu& menu) { fillMenu(menu, m); }});
                    }
                    return items;
                }
                const auto offer = [&](const Material& material, const Bytes* picture, std::function<void(ContextMenu&)> menu) {
                    const auto& waiting = context_.editor.newPaint;
                    items.push_back({material.name, "", [this, material, picture = picture == nullptr ? Bytes{} : *picture](int size) { return pictureOf(material, size, picture.empty() ? nullptr : &picture); }, false,
                                     waiting && waiting->material == material,
                                     [this, material, picture = picture == nullptr ? Bytes{} : *picture] {
                                         run([&] {
                                             // What is in the model already is not taken a second time.
                                             const Id known = model().findMaterial(material.name);
                                             if (known != NONE && keyOf(model().materials[known]) == keyOf(material))
                                                 take(known);
                                             else
                                             {
                                                 context_.editor.choosePaint(commands::NewMaterial{material, picture.empty() ? library::pictureOf(material) : picture});
                                                 bucket();
                                             }
                                         });
                                     },
                                     std::move(menu)});
                };
                if (collection.kind == Collection::Kind::Library)
                {
                    for (const auto& entry : library::materials())
                        if (entry.group == collection.name)
                            offer(entry.material, nullptr, [this, material = entry.material](ContextMenu& menu) {
                                add(menu, "Add to Model", [this, material] { run([&] { take(commands::addMaterial(document(), material, library::pictureOf(material))); }); });
                                addSaving(menu, material.name, [material](const std::filesystem::path& path) { file::writeBytes(path, file::write(file::MaterialFile{material, library::pictureOf(material)})); });
                            });
                    return items;
                }
                for (const auto& path : collections::filesOf(collection.path, extension()))
                    try
                    {
                        const auto one = file::readMaterial(file::readBytes(path));
                        offer(one.material, &one.picture, [this, path, one](ContextMenu& menu) {
                            add(menu, "Add to Model", [this, one] { run([&] { take(commands::addMaterial(document(), one.material, one.picture)); }); });
                            addDeleting(menu, path);
                        });
                    }
                    catch (const std::exception&)
                    {
                        // One bad file does not spoil the others.
                    }
                return items;
            }

            void moreDetails(ContextMenu& menu) override
            {
                add(menu, "Purge Unused", [this] { run([&] { commands::change(document(), "Purge Materials", [](Model& m) { m.purge(false, true, false); }); }); });
            }

            void writeAll(const Collection& from, const std::filesystem::path& directory) override
            {
                const auto write = [&](const Material& material, const Bytes& picture) { file::writeBytes(collections::freePath(directory, material.name, extension()), file::write(file::MaterialFile{material, picture})); };
                if (from.kind == Collection::Kind::InModel)
                    for (const Id m : model().materials.ids())
                        write(model().materials[m], bytesOf(model().materials[m]));
                else if (from.kind == Collection::Kind::Library)
                {
                    for (const auto& entry : library::materials())
                        if (entry.group == from.name)
                            write(entry.material, library::pictureOf(entry.material));
                }
                else
                    for (const auto& path : collections::filesOf(from.path, extension()))
                        std::filesystem::copy_file(path, collections::freePath(directory, collections::nameOf(path), extension()));
            }

            void changedLive() override
            {
                if (preview_)
                    preview_->setImage(shownPicture(76));
            }

            std::shared_ptr<Node> page(int) override
            {
                auto box = column();
                const Id id = chosen();
                if (id == NONE)
                {
                    if (context_.editor.newPaint)
                        box->getChildren().addAll(note("This material comes into the model when something is painted with it. To change it, add it now."), button("Add to Model", [this] { run([&] { adopt(); }); }));
                    else
                        box->getChildren().add(note("The default material is no material: its color belongs to the style. Choose another one, or create one."));
                    return box;
                }
                const Material now = model().materials[id];
                if (id != edited_)
                {
                    edited_ = id;
                    before_ = now.color;
                    hue_ = toHsb(now.color).h;
                }
                if (commands::isShared(document(), id))
                    box->getChildren().addAll(note("Other faces have this material, too: a change shows on all of them."), button("Change Only What Is Selected", [this, id] {
                                                  run([&] {
                                                      if (const Id own = commands::makeUniqueMaterial(document(), id); own != NONE)
                                                          context_.editor.choosePaint(own);
                                                  });
                                              }));
                box->getChildren().add(row("Picker", choice(ColorEditor::modeNames(), static_cast<int>(mode_), [this](int i) { run([&] { mode_ = static_cast<ColorEditor::Mode>(i); }); })));
                box->getChildren().add(std::make_shared<ColorEditor>(mode_, now.color, hue_, [this, id](Color c, double hue) {
                    hue_ = hue;
                    liveEdit(id, [c](Material& m) { commands::recolor(m, c); });
                }));

                auto undo = std::make_shared<shape::Rectangle>(26, 20);
                undo->setFill(toUi(Color{before_.r, before_.g, before_.b, 255}));
                undo->setStroke(paint::Color::rgb(90, 90, 90));
                auto back = button("", [this, id] { run([&] { edit(id, [&](Material& m) { commands::recolor(m, before_); }); }); });
                back->setGraphic(undo);
                back->setPadding(Insets(2));
                back->setTooltip(std::make_shared<Tooltip>("The color as it was when the material was chosen"));
                auto ofObject = tool(Icon::Eyedropper, "Match the color of a material in the model", [this, id] {
                    pick("Click what has the color.", [this, id](Vec2 at) {
                        if (const auto shown = context_.editor.materialAt(at); shown && model().materials.has(shown->material))
                            edit(id, [c = model().materials[shown->material].color](Material& m) { commands::recolor(m, c); });
                    });
                });
                auto ofScreen = tool(Icon::Screen, "Match a color as it is seen in the view", [this, id] {
                    pick("Click the color.", [this, id](Vec2 at) {
                        context_.colorAt(at, [this, id](Color c) { edit(id, [c](Material& m) { commands::recolor(m, c); }); });
                    });
                });
                std::vector<std::shared_ptr<Node>> colors{back, ofObject, ofScreen};
                if (!now.texture.empty())
                {
                    auto reset = button("Reset Color", [this, id] { run([&] { edit(id, commands::resetColor); }); });
                    reset->setDisable(!now.isTinted() && !now.colorize);
                    colors.push_back(reset);
                }
                box->getChildren().add(line(colors));
                if (!now.texture.empty())
                {
                    auto colorize = check("Colorize (one hue for all of it)", now.colorize, [this, id](bool on) {
                        run([&] {
                            edit(id, [on](Material& m) {
                                commands::recolor(m, m.color); // from now on the picture has a colour to differ from
                                m.colorize = on;
                            });
                        });
                    });
                    box->getChildren().add(colorize);
                }

                box->getChildren().add(heading("Texture"));
                box->getChildren().add(check("Use texture image", !now.texture.empty(), [this, id](bool on) {
                    if (on)
                        application::Platform::runLater([this, id] {
                            choosePictureFor(id);
                            rebuildLater(); // the box is not checked if nothing was chosen
                        });
                    else
                        run([&] {
                            Material to = model().materials[id];
                            to.base.reset();
                            to.colorize = false;
                            commands::changeMaterial(document(), id, to, Bytes{});
                        });
                }));
                if (!now.texture.empty())
                {
                    auto name = std::make_shared<TextField>(now.texture);
                    name->setEditable(false);
                    HBox::setHgrow(name, Priority::ALWAYS);
                    box->getChildren().add(line({name, tool(Icon::Open, "Another picture...", [this, id] { application::Platform::runLater([this, id] { choosePictureFor(id); }); }),
                                                 tool(Icon::Save, "Export the picture...", [this, id] { application::Platform::runLater([this, id] { exportPicture(id); }); }),
                                                 tool(Icon::Edit, "Edit the picture in another program", [this, id] { editElsewhere(id); })}));
                    const auto size = [&](const char* tip, double Material::*member, double Material::*other) {
                        auto text = field(formatLength(now.*member, model().units), [this, id, member, other](const std::string& typed) {
                            run([&] {
                                if (const auto value = parseLength(typed, model().units); value && *value > 0)
                                    edit(id, [&](Material& m) {
                                        if (linked_)
                                            m.*other *= *value / m.*member;
                                        m.*member = *value;
                                    });
                            });
                        });
                        text->setTooltip(std::make_shared<Tooltip>(tip));
                        text->setPrefWidth(90);
                        return text;
                    };
                    auto link = std::make_shared<ToggleButton>();
                    link->setGraphic(iconFor(Icon::Link, 18));
                    link->setPadding(Insets(3));
                    link->setTooltip(std::make_shared<Tooltip>("Keep the proportions"));
                    link->setSelected(linked_);
                    link->setOnAction([this] { run([&] { linked_ = !linked_; }); });
                    box->getChildren().add(line({size("Width of one tile", &Material::width, &Material::height), std::make_shared<Label>("x"), size("Height of one tile", &Material::height, &Material::width), link}));
                }

                box->getChildren().add(heading("Opacity"));
                auto percent = field(std::to_string(std::lround(now.color.a / 2.55)), [this, id](const std::string& typed) {
                    run([&] {
                        if (const auto value = parseNumber(typed))
                            edit(id, [&](Material& m) { m.color.a = static_cast<std::uint8_t>(std::lround(std::clamp(*value, 0.0, 100.0) * 2.55)); });
                    });
                });
                percent->setPrefWidth(48);
                percent->setMinWidth(48);
                auto track = std::make_shared<Track>(
                    now.color.a / 255.0,
                    [c = now.color](double v) {
                        const auto part = [&](std::uint8_t p) { return static_cast<std::uint8_t>(p * v + 235 * (1 - v)); };
                        return Color{part(c.r), part(c.g), part(c.b), 255};
                    },
                    [this, id, percent = percent.get()](double v) {
                        percent->setText(std::to_string(std::lround(v * 100)));
                        liveEdit(id, [v](Material& m) { m.color.a = static_cast<std::uint8_t>(std::lround(v * 255)); });
                    });
                HBox::setHgrow(track, Priority::ALWAYS);
                track->setMaxWidth(100000);
                box->getChildren().add(line({track, percent}));
                auto pane = std::make_shared<BorderPane>();
                pane->setCenter(scrolled("edit", box));
                return pane;
            }

        private:
            [[nodiscard]] Id chosen() const { return model().materials.has(context_.editor.paint) ? context_.editor.paint : NONE; }
            [[nodiscard]] Material defaultMaterial() const { return {"Default", model().style.front, "", 1000, 1000}; }
            [[nodiscard]] Material shown() const { return context_.editor.newPaint ? context_.editor.newPaint->material : chosen() == NONE ? defaultMaterial() : model().materials[chosen()]; }
            [[nodiscard]] Bytes bytesOf(const Material& material) const
            {
                const auto at = model().textures.find(material.texture);
                return at == model().textures.end() ? Bytes{} : *at->second;
            }
            /// Materials that something in the model has.
            [[nodiscard]] const std::set<Id>& used() const
            {
                if (usedAt_ == document().revision())
                    return used_;
                usedAt_ = document().revision();
                used_.clear();
                for (const Id id : model().definitions.ids())
                {
                    const Definition& d = model().definition(id);
                    for (const Id f : d.mesh.faces.ids())
                        used_.insert({d.mesh.faces[f].look.front, d.mesh.faces[f].look.back});
                    for (const Id e : d.mesh.edges.ids())
                        used_.insert(d.mesh.edges[e].material);
                    for (const Id i : d.instances.ids())
                        used_.insert(d.instances[i].material);
                }
                return used_;
            }

            /// What has no material shows its front and its back.
            PicturePtr defaultPicture(int size)
            {
                const Color front = model().style.front, back = model().style.back;
                std::ostringstream key;
                for (const Color c : {front, back})
                    key << "default" << int{c.r} << ',' << int{c.g} << ',' << int{c.b} << ' ';
                key << size;
                return kept(key.str(), [&] {
                    Image image{size, size, {}};
                    for (int y = 0; y < size; ++y)
                        for (int x = 0; x < size; ++x)
                        {
                            const Color c = x >= y ? front : back;
                            image.rgba.insert(image.rgba.end(), {c.r, c.g, c.b, 255});
                        }
                    return image;
                });
            }
            PicturePtr shownPicture(int size) { return chosen() == NONE && !context_.editor.newPaint ? defaultPicture(size) : pictureOf(shown(), size); }
            PicturePtr pictureOf(const Material& material, int size, const Bytes* picture = nullptr)
            {
                const auto known = model().textures.find(material.texture);
                const void* source = picture != nullptr ? nullptr : known != model().textures.end() ? known->second.get() : nullptr;
                std::ostringstream key;
                key << keyOf(material) << '@' << size << '/' << source << '/' << (picture == nullptr ? 0 : picture->size());
                return kept(key.str(), [&] {
                    Image image;
                    if (material.texture.empty())
                        image = library::thumbnailOf(material, 32);
                    else if (picture != nullptr || known != model().textures.end())
                    {
                        const auto whole = decodeImage(picture != nullptr ? *picture : *known->second);
                        image = whole ? resized(*whole, size, std::max(1, size * whole->height / std::max(1, whole->width))) : Image{1, 1, {128, 128, 128, 255}};
                        // Pictures that are not square are repeated, as they are on faces.
                        Image square{size, size, {}};
                        for (int y = 0; y < size; ++y)
                            for (int x = 0; x < size; ++x)
                            {
                                const std::uint8_t* p = &image.rgba[(static_cast<std::size_t>(y % image.height) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x % image.width)) * 4];
                                square.rgba.insert(square.rgba.end(), p, p + 4);
                            }
                        image = std::move(square);
                        tint(image, material);
                    }
                    else
                        image = library::thumbnailOf(material, size);
                    overSquares(image, material.color.a);
                    return image;
                });
            }

            void bucket()
            {
                if (context_.editor.toolKind() != ToolKind::PaintBucket)
                    context_.editor.use(ToolKind::PaintBucket);
            }
            /// Takes a material, and the bucket with it.
            void take(Id material)
            {
                context_.editor.choosePaint(material);
                bucket();
            }
            Id adopt()
            {
                const commands::NewMaterial waiting = *context_.editor.newPaint;
                const Id made = commands::addMaterial(document(), waiting.material, waiting.picture);
                take(made);
                return made;
            }
            void create_()
            {
                run([&] {
                    if (context_.editor.newPaint)
                        adopt();
                    else
                    {
                        Material made = shown();
                        if (chosen() == NONE)
                            made = {"Material", {178, 178, 178, 255}, "", 1000, 1000};
                        take(commands::addMaterial(document(), made));
                    }
                });
                showPage(1);
            }
            void pick(const std::string& message, std::function<void(Vec2)> done)
            {
                context_.editor.pick(message, std::move(done));
                context_.stage.requestFocus();
            }
            void edit(Id id, const std::function<void(Material&)>& change)
            {
                if (!model().materials.has(id))
                    return;
                Material to = model().materials[id];
                change(to);
                commands::changeMaterial(document(), id, to);
            }
            void liveEdit(Id id, const std::function<void(Material&)>& change)
            {
                live("Edit Material", [&](Model& m) {
                    if (m.materials.has(id))
                        change(m.materials[id]);
                });
            }

            void fillMenu(ContextMenu& menu, Id m)
            {
                add(menu, "Edit", [this, m] {
                    run([&] { take(m); });
                    showPage(1);
                });
                add(menu, "Duplicate", [this, m] { run([&] { take(commands::addMaterial(document(), model().materials[m])); }); });
                add(menu, "Delete", [this, m] {
                    run([&] {
                        commands::removeMaterial(document(), m);
                        if (context_.editor.paint == m)
                            context_.editor.choosePaint(NONE);
                    });
                });
                menu.getItems().add(std::make_shared<SeparatorMenuItem>());
                addSaving(menu, model().materials[m].name, [this, m](const std::filesystem::path& path) { file::writeBytes(path, file::write(file::MaterialFile{model().materials[m], bytesOf(model().materials[m])})); });
                add(menu, "Export Texture Image...", [this, m] { exportPicture(m); }, !model().materials[m].texture.empty());
                menu.getItems().add(std::make_shared<SeparatorMenuItem>());
                add(menu, "Area", [this, m] {
                    // In square units of what lengths are shown in.
                    const double area = commands::areaOf(model(), m);
                    Alert alert(Alert::AlertType::INFORMATION, formatArea(area, model().units), ButtonType::OK);
                    alert.initOwner(window());
                    alert.setTitle(APP_NAME);
                    alert.setHeaderText("Area of \"" + model().materials[m].name + "\"");
                    alert.showAndWait();
                });
                add(menu, "Select", [this, m] {
                    context_.editor.use(ToolKind::Select);
                    document().select(commands::havingMaterial(document(), m));
                });
            }
            void choosePictureFor(Id id)
            {
                const auto picture = choosePicture(context_);
                if (!picture || !model().materials.has(id))
                    return;
                const auto image = decodeImage(picture->second);
                run([&] {
                    Material to = model().materials[id];
                    const auto a = to.color.a;
                    to.texture = picture->first;
                    to.base.reset();
                    to.colorize = false;
                    to.color = image->mean();
                    to.color.a = a;
                    to.height = to.width * image->height / image->width;
                    edited_ = NONE;
                    commands::changeMaterial(document(), id, to, picture->second);
                });
            }
            /// Opens the picture with the program of the system for it. What is saved there comes into the model.
            void editElsewhere(Id id)
            {
                const auto source = model().textures.find(model().materials[id].texture);
                if (source == model().textures.end())
                    return;
                const auto isOf = [&](const std::shared_ptr<OpenPicture>& one) { return std::ranges::find(one->versions, source->second) != one->versions.end(); };
                auto open = std::ranges::find_if(open_, isOf);
                if (open == open_.end())
                    trying("The picture cannot be opened.", [&] {
                        const std::string& name = source->first;
                        const auto folder = std::filesystem::temp_directory_path() / ("cna-sketch-" + std::to_string(std::random_device{}()));
                        std::filesystem::create_directory(folder);
                        std::filesystem::permissions(folder, std::filesystem::perms::owner_all);
                        const auto path = folder / std::filesystem::path(std::u8string(name.begin(), name.end())).filename();
                        file::writeBytes(path, *source->second);
                        const auto index = opened_++;
                        const auto one = std::make_shared<OpenPicture>(path, [this, alive = std::weak_ptr(alive_), id, index] {
                            if (!alive.expired())
                                takeBack(id, index);
                        });
                        one->versions.push_back(source->second);
                        numbers_.push_back(index);
                        open = open_.insert(open_.end(), one);
                    });
                if (open == open_.end())
                    return;
                if (const std::string program = settings::get("picture editor"); program.empty())
                    application::HostServices{}.showDocument(utf8((*open)->path()));
                else if (!programs::start({program, (*open)->path().string()}))
                {
                    context_.editor.tell("\"" + program + "\" cannot be started. Window > Preferences says which program opens pictures.");
                    return;
                }
                context_.editor.tell("The picture opens in another program. Save it there, and the material shows it.");
            }
            void takeBack(Id id, std::size_t index)
            {
                const auto number = std::ranges::find(numbers_, index);
                if (number == numbers_.end() || !model().materials.has(id))
                    return;
                OpenPicture& open = *open_[static_cast<std::size_t>(number - numbers_.begin())];
                // Another drawing may be open by now, or the material has got another picture.
                const auto source = model().textures.find(model().materials[id].texture);
                if (source == model().textures.end() || std::ranges::find(open.versions, source->second) == open.versions.end())
                    return;
                trying("The picture cannot be read.", [&] {
                    const Bytes picture = file::readBytes(open.path());
                    const auto image = decodeImage(picture), before = decodeImage(*source->second);
                    if (!image)
                        throw std::runtime_error("This is not a picture in a format that is known here (PNG, JPEG, BMP, GIF, TGA).");
                    if (picture == *source->second)
                        return;
                    context_.editor.tool().cancel();
                    run([&] {
                        Material to = model().materials[id];
                        if (!to.isTinted() && !to.colorize)
                        {
                            const auto a = to.color.a;
                            to.color = image->mean();
                            to.color.a = a;
                        }
                        if (before && before->width * image->height != before->height * image->width)
                            to.height = to.width * image->height / image->width;
                        edited_ = NONE;
                        commands::changeMaterial(document(), id, to, picture);
                    });
                    if (const auto now = model().textures.find(model().materials[id].texture); now != model().textures.end())
                        open.versions.push_back(now->second);
                });
            }
            void exportPicture(Id id)
            {
                if (!model().materials.has(id))
                    return;
                const std::filesystem::path name = std::u8string(model().materials[id].texture.begin(), model().materials[id].texture.end());
                std::string extension = utf8(name.extension());
                std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (const auto path = files::askSave(context_.stage, "Export Texture Image", {"Pictures", {extension.empty() ? ".png" : extension}, "pictures"}, model().materials[id].texture))
                    trying("\"" + utf8(path->filename()) + "\" cannot be saved.", [&] { file::writeBytes(*path, bytesOf(model().materials[id])); });
            }

            std::vector<std::shared_ptr<OpenPicture>> open_;
            std::vector<std::size_t> numbers_; ///< of these
            std::size_t opened_ = 0;
            std::shared_ptr<int> alive_ = std::make_shared<int>(0);
            ColorEditor::Mode mode_ = ColorEditor::Mode::Wheel;
            bool linked_ = true;
            Id edited_ = NONE;
            Color before_;
            double hue_ = 0;
            std::shared_ptr<image::ImageView> preview_;
            mutable std::set<Id> used_;
            mutable std::uint64_t usedAt_ = 0;
        };
    }

    std::unique_ptr<Panel> makeMaterials(Context& context) { return std::make_unique<Materials>(context); }
}
