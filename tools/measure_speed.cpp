// SPDX-License-Identifier: MIT
// Measures how long things take in a large model, without a window: measure_speed [boxes in a row]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>

#include "core/Commands.hpp"
#include "core/File.hpp"
#include "tools/Editor.hpp"

using namespace sketch;

namespace
{
    /// The user's hand on the mouse.
    struct Hand
    {
        Editor editor;
        Hand() { editor.resize(1000, 800); }
        [[nodiscard]] Vec2 at(Vec3 p) const { return editor.projection().toPixel(p).value_or(Vec2{}); }
        void move(Vec3 p) { editor.mouseMove(at(p), {}); }
        void click(Vec3 p)
        {
            move(p);
            editor.mouseDown(at(p), {});
            editor.mouseUp(at(p), {});
        }
        void escape() { (void)editor.key(Key::Escape, true, {}); }
        void use(ToolKind kind) { editor.use(kind); }
    };

    void timed(const char* what, const std::function<void()>& work, int times = 1)
    {
        const auto begin = std::chrono::steady_clock::now();
        for (int i = 0; i < times; ++i)
            work();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() / times;
        std::printf("%-46s %10.2f ms\n", what, ms);
    }

    void addBox(Mesh& mesh, Vec3 at, double size)
    {
        Id v[8];
        for (int i = 0; i < 8; ++i)
            v[i] = mesh.addVertex(at + Vec3{(i & 1) * size, ((i >> 1) & 1) * size, ((i >> 2) & 1) * size});
        for (const auto& s : {std::array{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}})
        {
            for (int i = 0; i < 4; ++i)
                (void)mesh.addEdge(v[s[i]], v[s[(i + 1) % 4]]);
            (void)mesh.addFace({v[s[0]], v[s[1]], v[s[2]], v[s[3]]}, {});
        }
    }
}

int main(int argc, char** argv)
{
    const int side = argc > 1 ? std::max(1, std::atoi(argv[1])) : 60;
    for (const bool grouped : {false, true})
    {
        std::printf("%d boxes, %s\n", side * side, grouped ? "each a copy of one component" : "all in one mesh");
        Hand hand;
        Document& document = hand.editor.document;
        timed("making the model", [&] {
            commands::change(document, "Boxes", [&](Model& model) {
                Definition root = model.root();
                Definition box;
                box.kind = Definition::Kind::Component;
                box.name = "Box";
                addBox(box.mesh, {}, 50);
                const Id one = grouped ? model.definitions.add(std::make_shared<const Definition>(box)) : NONE;
                for (int x = 0; x < side; ++x)
                    for (int y = 0; y < side; ++y)
                        if (const Vec3 at{x * 100.0, y * 100.0, 0}; grouped)
                        {
                            Instance instance;
                            instance.definition = one;
                            instance.at = Transform::translation(at);
                            root.instances.add(instance);
                        }
                        else
                            addBox(root.mesh, at, 50);
                root.touch();
                model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
            });
        });
        Camera camera;
        camera.eye = {-600, -900, 700};
        camera.target = {250, 250, 20};
        hand.editor.setCamera(camera);
        Bytes file;
        timed("writing the file", [&] { file = file::write({document.model(), camera, {}}); });
        timed("reading the file", [&] { (void)file::read(file); });
        hand.use(ToolKind::Line);
        timed("the first movement of the mouse", [&] { hand.move({20, 20, 50}); });
        int n = 0;
        timed("each further one", [&] { hand.move({20.0 + n++ % 300, 20, 50}); }, 50);
        timed("drawing a line beside", [&] { hand.click({-300, -200, 0}); hand.click({-200, -220, 0}); hand.escape(); });
        if (!grouped)
        {
            hand.use(ToolKind::PushPull);
            hand.click({25, 25, 50});
            timed("pulling a face, each movement", [&] { hand.move({25, 25, 60.0 + n++ % 40}); }, 10);
            timed("letting it go", [&] { hand.click({25, 25, 90}); });
        }
        hand.use(ToolKind::Select);
        timed("clicking to select", [&] { hand.click({25, 25, 50}); });
        hand.use(ToolKind::Move);
        hand.click({0, 0, 50});
        timed("moving what is selected, each movement", [&] { hand.move({-10.0 - n++ % 40, 0, 50}); }, 10);
        hand.escape();
        timed("selecting everything", [&] { hand.editor.selectAll(); });
        timed("undo", [&] { hand.editor.undo(); });
        timed("hiding a layer's worth: Hide", [&] { hand.editor.selectAll(); commands::setHidden(document, true); });
    }
    return 0;
}
