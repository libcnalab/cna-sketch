// SPDX-License-Identifier: MIT
#include <set>

#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Library.hpp"

using namespace sketch;

TEST(Library, MaterialsHavePicturesThatCanBeRead)
{
    std::set<std::string> names;
    for (const auto& entry : library::materials())
    {
        EXPECT_TRUE(names.insert(entry.material.name).second) << entry.material.name;
        EXPECT_FALSE(entry.group.empty());
        const Bytes& picture = library::pictureOf(entry.material);
        EXPECT_EQ(picture.empty(), entry.material.texture.empty()) << entry.material.name;
        if (!picture.empty())
        {
            const auto image = decodeImage(picture);
            ASSERT_TRUE(image) << entry.material.name;
            const Color mean = image->mean(), said = entry.material.color;
            EXPECT_LT(std::abs(mean.r - said.r) + std::abs(mean.g - said.g) + std::abs(mean.b - said.b), 24) << entry.material.name;
        }
    }
}

TEST(Library, MaterialsComeIntoAFileAndBack)
{
    Hand hand;
    Document& document = hand.editor.document;
    const auto& all = library::materials();
    const auto brick = std::ranges::find_if(all, [](const auto& entry) { return !entry.material.texture.empty(); });
    const Id id = commands::addMaterial(document, brick->material, library::pictureOf(brick->material));
    const file::Contents back = file::read(file::write({document.model(), {}, {}}));
    ASSERT_EQ(back.model.materials.size(), 1U);
    EXPECT_EQ(back.model.materials[0], document.model().materials[id]);
    EXPECT_EQ(*back.model.textures.at(brick->material.texture), library::pictureOf(brick->material));
}

TEST(Library, StylesSurviveAFile)
{
    for (const auto& one : library::styles())
    {
        Model model;
        model.style = one.style;
        EXPECT_EQ(file::read(file::write({model, {}, {}})).model.style, one.style) << one.name;
    }
}

TEST(Library, InkCanBeReadOnEveryStyle)
{
    EXPECT_EQ(inkOn({255, 255, 255, 255}), (Color{0, 0, 0, 255}));
    EXPECT_GT(inkOn({24, 62, 122, 255}).r, 200);
}

TEST(Document, LookingIsNoStepButMayBeWorthSaving)
{
    Document document;
    document.adjust([](Model& m) { m.shadows.shown = true; });
    EXPECT_FALSE(document.isModified());
    document.adjust([](Model& m) { m.shadows.minute = 600; }, true);
    EXPECT_TRUE(document.isModified());
    EXPECT_FALSE(document.canUndo());
    EXPECT_EQ(document.model().shadows.minute, 600);
}

TEST(ScaleTool, ShowsItsGripsBeforeTheMouseMoves)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.editor.selectAll();
    hand.editor.use(ToolKind::Scale);
    EXPECT_EQ(hand.editor.overlay().cubes.size(), 19U) << "those that are not behind the box";
}

TEST(File, OddNumbersAreBroughtIntoTheirRange)
{
    Model model;
    model.shadows.minute = 5000;
    model.shadows.light = 900;
    model.style.profileWidth = -3;
    const Model back = file::read(file::write({model, {}, {}})).model;
    EXPECT_EQ(back.shadows.minute, 24 * 60 - 1);
    EXPECT_EQ(back.shadows.light, 100);
    EXPECT_EQ(back.style.profileWidth, 1);
}

TEST(Library, ANewDrawingBeginsWithSomebody)
{
    const Model model = library::startModel();
    ASSERT_EQ(model.root().instances.size(), 1U);
    const Instance& one = model.root().instances[*model.root().instances.ids().begin()];
    EXPECT_TRUE(model.definition(one.definition).facesCamera);
    EXPECT_EQ(model.definition(one.definition).kind, Definition::Kind::Component);
    EXPECT_NEAR(model.bounds().low.z, 0, 1);
    EXPECT_GT(model.bounds().high.z, 1600);
    EXPECT_TRUE(model.style.showSky);
    EXPECT_FALSE(commands::isStyleChanged(model)) << "nobody has changed anything yet";
    EXPECT_TRUE(model.root().mesh.empty()) << "nothing is in the way of what is drawn";
}
