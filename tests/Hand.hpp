// SPDX-License-Identifier: MIT
#pragma once

#include <gtest/gtest.h>

#include "tools/Editor.hpp"

/// An editor in the hands of a user: the tests point at places in the model and press what a user would press.
struct Hand
{
    sketch::Editor editor;
    std::vector<std::string> messages;

    Hand()
    {
        editor.resize(1000, 800);
        sketch::Camera camera;
        camera.eye = {600, -900, 700};
        camera.target = {50, 50, 20};
        editor.setCamera(camera);
        editor.onMessage = [this](const std::string& message) { messages.push_back(message); };
    }
    [[nodiscard]] sketch::Vec2 at(sketch::Vec3 p) const
    {
        const auto pixel = editor.projection().toPixel(p);
        EXPECT_TRUE(pixel);
        return pixel.value_or(sketch::Vec2{});
    }
    void move(sketch::Vec3 p, sketch::Modifiers m = {}) { editor.mouseMove(at(p), m); }
    void click(sketch::Vec3 p, sketch::Modifiers m = {})
    {
        editor.mouseMove(at(p), m);
        editor.mouseDown(at(p), m);
        editor.mouseUp(at(p), m);
    }
    void doubleClick(sketch::Vec3 p, int clicks = 2, sketch::Modifiers m = {})
    {
        for (int i = 1; i <= clicks; ++i)
        {
            click(p, m);
            if (i > 1)
                editor.multiClick(at(p), i, m);
        }
    }
    void drag(sketch::Vec3 from, sketch::Vec3 to, sketch::Modifiers m = {})
    {
        const sketch::Vec2 a = at(from), b = at(to);
        editor.mouseMove(a, m);
        editor.mouseDown(a, m);
        for (int i = 1; i <= 8; ++i)
            editor.mouseMove(a + (b - a) * (i / 8.0), m);
        editor.mouseUp(b, m);
    }
    void press(sketch::Key key, sketch::Modifiers m = {})
    {
        editor.key(key, true, m);
        editor.key(key, false, {});
    }
    void use(sketch::ToolKind kind) { editor.use(kind); }
    bool type(const std::string& text) { return editor.enter(text); }
    [[nodiscard]] const sketch::Mesh& mesh() const { return editor.document.activeContent().mesh; }
    [[nodiscard]] std::string tip() const
    {
        const auto overlay = editor.overlay();
        return overlay.tip ? overlay.tip->text : "";
    }
    /// A box from the origin, made as a user makes one.
    void box(double w, double d, double h)
    {
        use(sketch::ToolKind::Rectangle);
        click({0, 0, 0});
        move({w * 0.8, d * 0.6, 0});
        EXPECT_TRUE(type(std::to_string(w) + "," + std::to_string(d)));
        use(sketch::ToolKind::PushPull);
        click({w / 2, d / 2, 0});
        move({w / 2, d / 2, h / 3});
        EXPECT_TRUE(type(std::to_string(h)));
        EXPECT_TRUE(mesh().problems().empty());
    }
};
