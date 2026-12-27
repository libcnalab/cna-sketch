// SPDX-License-Identifier: MIT
#include <algorithm>
#include <sstream>

#include "CNAUI/scene/control/RadioButton.hpp"
#include "CNAUI/scene/control/ToggleGroup.hpp"
#include "CNAUI/scene/layout/GridPane.hpp"
#include "app/Browser.hpp"
#include "app/Configuration.hpp"
#include "app/Files.hpp"
#include "core/Collections.hpp"
#include "core/Library.hpp"
#include "core/Preview.hpp"

namespace sketch::app
{
    namespace
    {
        class Components final : public Browser
        {
        public:
            explicit Components(Context& context) : Browser(context, "Components", 300, 540, "Components", ".csk", {"Select", "Edit", "Statistics"}, true) {}

        protected:
            std::vector<std::string> groups() const override
            {
                std::vector<std::string> names;
                for (const auto& entry : library::components())
                    if (std::ranges::find(names, entry.group) == names.end())
                        names.push_back(entry.group);
                return names;
            }

            std::string content() const override
            {
                std::ostringstream text;
                text << chosen_ << nested_ << componentsOnly_ << expanded_ << title_ << '/';
                for (const Id d : model().definitions.ids())
                    if (const Definition& one = model().definition(d); one.kind == Definition::Kind::Component || expanded_)
                        text << '|' << d << one.name << '/' << one.description << one.facesCamera << one.shadowsFaceSun << static_cast<int>(one.glue) << one.cutsOpening << model().uses(d) << '/' << stampOf(d);
                return text.str();
            }

            std::shared_ptr<Node> header() override
            {
                const bool inModel = isInModel();
                const std::string name = inModel ? model().definition(chosen_).name : title_, description = inModel ? model().definition(chosen_).description : description_;
                PicturePtr picture = inModel ? pictureOf(chosen_, 76) : picture_ ? picture_ : kept("none", [] { return Image{1, 1, {255, 255, 255, 255}}; });
                auto right = std::make_shared<VBox>(6);
                auto title = field(name, [this](const std::string& typed) {
                    run([&] {
                        if (isInModel())
                            commands::rename(document(), chosen_, typed, model().definition(chosen_).description);
                    });
                });
                title->setPromptText("Name");
                title->setEditable(inModel);
                auto lines = about(description, [this](const std::string& typed) {
                    run([&] {
                        if (isInModel())
                            commands::rename(document(), chosen_, model().definition(chosen_).name, typed);
                    });
                });
                lines->setEditable(inModel);
                right->getChildren().addAll(title, lines);
                auto place = button("Place", [this] { place_(); });
                place->setDisable(!inModel && !again_);
                right->getChildren().add(place);
                HBox::setHgrow(right, Priority::ALWAYS);
                auto row = line({framed(picture, 76), right});
                row->setAlignment(Pos::TOP_LEFT);
                return row;
            }

            std::vector<Item> itemsOf(const Collection& collection) override
            {
                std::vector<Item> items;
                if (collection.kind == Collection::Kind::InModel)
                {
                    std::vector<Id> all;
                    for (const Id d : model().definitions.ids())
                        if (d != Model::ROOT && (model().definition(d).kind == Definition::Kind::Component || (expanded_ && model().definition(d).kind == Definition::Kind::Group)))
                            all.push_back(d);
                    std::ranges::sort(all, {}, [&](Id d) { return model().definition(d).name; });
                    for (const Id d : all)
                    {
                        const Definition& one = model().definition(d);
                        const int uses = model().uses(d);
                        items.push_back({one.name, one.description + (one.description.empty() ? "" : "\n") + std::to_string(uses) + " in the model", [this, d](int size) { return pictureOf(d, size); }, uses > 0, d == chosen_,
                                         [this, d] {
                                             run([&] { chosen_ = d; });
                                             place_();
                                         },
                                         [this, d](ContextMenu& menu) { fillMenu(menu, d); }});
                    }
                    return items;
                }
                if (collection.kind == Collection::Kind::Library)
                {
                    for (const auto& entry : library::components())
                        if (entry.group == collection.name)
                            offer(items, entry.name, entry.description, "library/" + entry.name, entry.build, [](ContextMenu&) {});
                    return items;
                }
                for (const auto& path : collections::filesOf(collection.path, extension()))
                    try
                    {
                        std::error_code error;
                        const auto time = std::filesystem::last_write_time(path, error).time_since_epoch().count();
                        const std::string key = utf8(path) + "@" + std::to_string(time);
                        offer(items, collections::nameOf(path), files_[key], key, [path] { return file::load(path).model; }, [this, path](ContextMenu& menu) { addDeleting(menu, path); });
                    }
                    catch (const std::exception&)
                    {
                        // One bad file does not spoil the others.
                    }
                return items;
            }

            void moreDetails(ContextMenu& menu) override
            {
                add(menu, "Load Component From File...", [this] { load(); });
                auto expand = std::make_shared<CheckMenuItem>("Show Groups, Too");
                expand->setSelected(expanded_);
                expand->setOnAction([this] { application::Platform::runLater([this] { run([&] { expanded_ = !expanded_; }); }); });
                menu.getItems().add(expand);
                add(menu, "Purge Unused", [this] { run([&] { commands::change(document(), "Purge Components", [](Model& m) { m.purge(true, false, false); }); }); });
            }

            void writeAll(const Collection& from, const std::filesystem::path& directory) override
            {
                const auto write = [&](const std::string& name, const Model& one) { file::save(collections::freePath(directory, name, extension()), {one, context_.editor.camera(), {}}); };
                if (from.kind == Collection::Kind::InModel)
                {
                    for (const Id d : model().definitions.ids())
                        if (model().definition(d).kind == Definition::Kind::Component)
                            write(model().definition(d).name, commands::modelOf(model(), d));
                }
                else if (from.kind == Collection::Kind::Library)
                {
                    for (const auto& entry : library::components())
                        if (entry.group == from.name)
                            write(entry.name, entry.build());
                }
                else
                    for (const auto& path : collections::filesOf(from.path, extension()))
                        std::filesystem::copy_file(path, collections::freePath(directory, collections::nameOf(path), extension()));
            }

            std::shared_ptr<Node> page(int number) override
            {
                auto box = column();
                auto pane = std::make_shared<BorderPane>();
                if (!isInModel())
                {
                    box->getChildren().add(note("Choose a component of the model first."));
                    if (number == 1)
                    {
                        pane->setCenter(box);
                        return pane;
                    }
                }
                number == 1 ? fillEdit(*box) : fillStatistics(*box);
                pane->setCenter(scrolled("page" + std::to_string(number), box));
                return pane;
            }

        private:
            [[nodiscard]] bool isInModel() const { return chosen_ != NONE && chosen_ != Model::ROOT && model().definitions.has(chosen_); }
            /// Another number when anything inside is another one.
            [[nodiscard]] std::uint64_t stampOf(Id definition) const
            {
                std::uint64_t hash = model().definition(definition).stamp;
                const auto& instances = model().definition(definition).instances;
                for (const Id i : instances.ids())
                    hash = hash * 1099511628211ULL + stampOf(instances[i].definition);
                return hash;
            }
            PicturePtr pictureOf(Id definition, int size)
            {
                return kept("model/" + std::to_string(definition) + "/" + std::to_string(stampOf(definition)) + "@" + std::to_string(size), [&] { return previewOf(model(), definition, size); });
            }

            void offer(std::vector<Item>& items, const std::string& name, const std::string& about, const std::string& key, const std::function<Model()>& build, std::function<void(ContextMenu&)> menu)
            {
                const auto picture = [this, key, build](int size) {
                    return kept(key + "@" + std::to_string(size), [&] {
                        const Model one = build();
                        files_[key] = one.description;
                        return previewOf(one, Model::ROOT, size);
                    });
                };
                const auto place = [this, name, build] { trying("\"" + name + "\" cannot be loaded.", [&] { context_.editor.place(commands::clipOf(build(), name), "Place Component"); }); };
                items.push_back({name, about, picture, false, !isInModel() && title_ == name,
                                 [this, name, about, picture, place] {
                                     run([&] {
                                         chosen_ = NONE;
                                         title_ = name;
                                         description_ = about;
                                         picture_ = picture(76);
                                         again_ = place;
                                     });
                                     place();
                                 },
                                 [this, name, build, menu = std::move(menu)](ContextMenu& to) {
                                     add(to, "Replace Selected", [this, name, build] { trying("\"" + name + "\" cannot be loaded.", [&] { run([&] { commands::replaceSelected(document(), commands::clipOf(build(), name)); }); }); }, !document().selected(Entity::Kind::Instance).empty());
                                     menu(to);
                                 }});
            }
            void place_()
            {
                if (isInModel())
                    context_.editor.place(chosen_);
                else if (again_)
                    again_();
            }

            void fillMenu(ContextMenu& menu, Id d)
            {
                add(menu, "Properties", [this, d] {
                    run([&] { chosen_ = d; });
                    showPage(1);
                });
                add(menu, "Select Instances", [this, d] {
                    context_.editor.use(ToolKind::Select);
                    document().select(commands::instancesOf(document(), d));
                });
                add(
                    menu, "Replace Selected",
                    [this, d] {
                        run([&] {
                            commands::Clip clip;
                            clip.model = model();
                            Instance instance;
                            instance.definition = d;
                            clip.content.instances.add(instance);
                            commands::replaceSelected(document(), clip);
                        });
                    },
                    !document().selected(Entity::Kind::Instance).empty());
                menu.getItems().add(std::make_shared<SeparatorMenuItem>());
                addSaving(menu, model().definition(d).name, [this, d](const std::filesystem::path& path) { file::save(path, {commands::modelOf(model(), d), context_.editor.camera(), {}}); });
                add(menu, "Delete", [this, d] {
                    const int uses = model().uses(d);
                    const auto remove = [this, d] { run([&] { commands::removeComponent(document(), d); }); };
                    if (uses == 0)
                        remove();
                    else
                        context_.editor.confirm("\"" + model().definition(d).name + "\" is in the model " + std::to_string(uses) + (uses == 1 ? " time" : " times") + ". Delete it everywhere?", remove);
                });
            }

            void fillEdit(VBox& box)
            {
                const Id d = chosen_;
                const Definition& one = model().definition(d);
                box.getChildren().add(heading("Alignment"));
                box.getChildren().add(row("Glue to", choice(GLUE_NAMES, static_cast<int>(one.glue), [this, d](int to) {
                    run([&] { commands::setGluing(document(), static_cast<Definition::Glue>(to), model().definition(d).cutsOpening, d); });
                })));
                auto cuts = check("Cut an opening into the face", one.cutsOpening, [this, d](bool on) { run([&] { commands::setGluing(document(), model().definition(d).glue, on, d); }); });
                cuts->setDisable(one.glue == Definition::Glue::None);
                box.getChildren().add(cuts);
                auto faces = check("Always face the camera", one.facesCamera, [this, d](bool on) {
                    run([&] {
                        document().begin("Edit Component");
                        document().edit(d).facesCamera = on;
                        document().commit();
                    });
                });
                faces->setDisable(one.glue != Definition::Glue::None);
                box.getChildren().add(faces);
                auto shadows = check("Its shadow faces the sun", one.facesCamera && one.shadowsFaceSun, [this, d](bool on) {
                    run([&] {
                        document().begin("Edit Component");
                        document().edit(d).shadowsFaceSun = on;
                        document().commit();
                    });
                });
                shadows->setDisable(!one.facesCamera);
                box.getChildren().add(shadows);
                box.getChildren().add(heading("Definition"));
                Vec3 size = model().bounds(d).isEmpty() ? Vec3{} : model().bounds(d).size();
                if (one.glue == Definition::Glue::Vertical)
                    std::swap(size.y, size.z); // it stands in the wall
                const auto say = [&](const char* label, const std::string& text) { box.getChildren().add(row(label, std::make_shared<Label>(text))); };
                say("Width", formatLength(size.x, model().units));
                say("Depth", formatLength(size.y, model().units));
                say("Height", formatLength(size.z, model().units));
                say("In the model", std::to_string(model().uses(d)));
                box.getChildren().add(heading("File"));
                box.getChildren().add(line({button("Replace Content From File...", [this, d] { application::Platform::runLater([this, d] { reload(d); }); })}));
            }

            void fillStatistics(VBox& box)
            {
                const Id d = isInModel() ? chosen_ : Model::ROOT;
                if (!isInModel())
                    box.getChildren().clear();
                box.getChildren().add(heading(isInModel() ? model().definition(d).name : "The whole model"));
                auto group = std::make_shared<ToggleGroup>();
                const auto option = [&](const char* text, bool components) {
                    auto one = std::make_shared<RadioButton>(text);
                    one->setToggleGroup(group);
                    one->setSelected(componentsOnly_ == components);
                    one->setOnAction([this, components] { run([&] { componentsOnly_ = components; }); });
                    return one;
                };
                box.getChildren().add(line({option("All geometry", false), option("Components", true)}));
                box.getChildren().add(check("Expand (count what is inside, too)", nested_, [this](bool on) { run([&] { nested_ = on; }); }));
                std::vector<std::pair<std::string, int>> rows;
                if (componentsOnly_)
                {
                    std::map<std::string, int> counts;
                    const auto visit = [&](const auto& self, Id id) -> void {
                        const auto& instances = model().definition(id).instances;
                        for (const Id i : instances.ids())
                        {
                            const Definition& inner = model().definition(instances[i].definition);
                            if (inner.kind == Definition::Kind::Component)
                                ++counts[inner.name];
                            if (nested_ || inner.kind == Definition::Kind::Group)
                                self(self, instances[i].definition);
                        }
                    };
                    visit(visit, d);
                    rows.assign(counts.begin(), counts.end());
                }
                else
                {
                    const auto s = commands::statisticsOf(model(), d, nested_);
                    rows = {{"Edges", s.edges}, {"Faces", s.faces}, {"Curves", s.curves}, {"Component Instances", s.instances}, {"Groups", s.groups}, {"Guides", s.guides}, {"Guide Points", s.guidePoints}, {"Texts", s.texts}, {"Dimensions", s.dimensions}, {"Section Planes", s.sections}};
                }
                if (rows.empty())
                    box.getChildren().add(note("There are no components in it."));
                auto table = std::make_shared<GridPane>();
                table->setHgap(16);
                table->setVgap(3);
                int at = 0;
                for (const auto& [name, count] : rows)
                {
                    auto label = std::make_shared<Label>(name), number = std::make_shared<Label>(std::to_string(count));
                    label->setMnemonicParsing(false);
                    label->setMinWidth(150);
                    table->add(label, 0, at);
                    table->add(number, 1, at++);
                }
                box.getChildren().add(table);
            }

            std::optional<std::filesystem::path> askFile()
            {
                return files::askOpen(context_.stage, "Load Component", files::models());
            }
            void load()
            {
                if (const auto path = askFile())
                    trying("\"" + utf8(path->filename()) + "\" cannot be loaded.", [&] { context_.editor.place(commands::clipOf(file::load(*path).model, utf8(path->stem())), "Place Component"); });
            }
            /// Every instance gets what is in the file.
            void reload(Id d)
            {
                const auto path = askFile();
                if (path && model().definitions.has(d))
                    trying("\"" + utf8(path->filename()) + "\" cannot be loaded.", [&] {
                        const auto clip = commands::clipOf(file::load(*path).model, model().definition(d).name);
                        run([&] { commands::replaceContent(document(), d, clip); });
                    });
            }

            Id chosen_ = NONE;
            bool nested_ = true, componentsOnly_ = false, expanded_ = false;
            std::string title_, description_;
            PicturePtr picture_;
            std::function<void()> again_;
            std::map<std::string, std::string> files_; ///< descriptions
        };
    }

    std::unique_ptr<Panel> makeComponents(Context& context) { return std::make_unique<Components>(context); }
}
