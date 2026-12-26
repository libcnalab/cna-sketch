// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <algorithm>

#include "core/Lettering.hpp"

using namespace sketch;

namespace
{
    std::optional<lettering::Style> anyFont()
    {
        for (const char* wanted : {"DejaVu Sans", "Liberation Sans", "Arial", "Helvetica"})
            for (const auto& family : lettering::families())
                if (family.name == wanted)
                    return family.styles.front();
        return std::nullopt;
    }
}

TEST(Lettering, BodiesOfAllLetters)
{
    const auto font = anyFont();
    if (!font)
        GTEST_SKIP() << "There is none of the usual fonts here.";
    lettering::Options options;
    options.font = *font;
    options.height = 100;
    options.depth = 20;
    for (const char* text : {"H", "O", "B8%&@", "Příliš žluťoučký kůň", "úpěl ďábelské ódy", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "abcdefghijklmnopqrstuvwxyz", "0123456789?!§ß"})
    {
        SCOPED_TRACE(text);
        options.text = text;
        const Model model = lettering::make(options);
        const Mesh& mesh = model.root().mesh;
        EXPECT_TRUE(mesh.problems().empty()) << mesh.problems().front();
        EXPECT_TRUE(mesh.isSolid());
        for (const auto& part : mesh.parts())
            EXPECT_EQ(part.depth, 0) << "a letter in a letter";
        EXPECT_NEAR(mesh.bounds().high.z, 20, 1e-9);
    }
    options.text = "H";
    const Box box = lettering::make(options).root().mesh.bounds();
    EXPECT_NEAR(box.high.y - box.low.y, 100, 0.01);
    // An O has a hole and is round.
    options.text = "O";
    const Mesh ring = lettering::make(options).root().mesh;
    int holes = 0, soft = 0;
    for (const Id f : ring.faces.ids())
        holes += static_cast<int>(ring.faces[f].holes.size());
    for (const Id e : ring.edges.ids())
        soft += ring.edges[e].soft ? 1 : 0;
    EXPECT_EQ(holes, 2);
    EXPECT_GT(soft, 20);
}

TEST(Lettering, FlatAndOutlinesAndLines)
{
    const auto font = anyFont();
    if (!font)
        GTEST_SKIP() << "There is none of the usual fonts here.";
    lettering::Options options{"I\nHHH", *font, lettering::Options::Align::Right, 100, true, 0};
    const Model model = lettering::make(options);
    const Mesh& flat = model.root().mesh;
    EXPECT_EQ(model.title, "I");
    EXPECT_EQ(flat.faces.size(), 4U);
    for (const Id f : flat.faces.ids())
        EXPECT_GT(flat.faces[f].plane.normal.z, 0.99);
    const std::vector<Id> all = flat.faces.ids().list();
    const Id upper = std::ranges::max(all, {}, [&](Id f) { return flat.faceBounds(f).low.y; });
    EXPECT_GT(flat.faceBounds(upper).low.x, 150) << "the short line is at the right";
    options.filled = false;
    EXPECT_EQ(lettering::make(options).root().mesh.faces.size(), 0U);
    options.text = "  \n ";
    EXPECT_THROW((void)lettering::make(options), std::runtime_error);
    options.text = "a";
    options.font.file = "/there/is/no/such.ttf";
    EXPECT_THROW((void)lettering::make(options), std::runtime_error);
}
