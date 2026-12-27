// SPDX-License-Identifier: MIT
#include <filesystem>
#include <fstream>
#include <numbers>

#include "Hand.hpp"
#include "core/Collections.hpp"
#include "core/Colors.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Library.hpp"
#include "core/Preview.hpp"
#include "tools/TextureTool.hpp"

using namespace sketch;

namespace
{
    const Material& libraryMaterial(std::string_view name) { return std::ranges::find_if(library::materials(), [&](const auto& e) { return e.material.name == name; })->material; }

    /// A box of 400 with a brick front, whose face looks to the user.
    struct Bricks : Hand
    {
        Id material = NONE;
        commands::Side side;
        Bricks()
        {
            box(400, 400, 400);
            const Material& brick = libraryMaterial("Red Brick");
            material = commands::addMaterial(editor.document, brick, library::pictureOf(brick));
            editor.choosePaint(material);
            use(ToolKind::PaintBucket);
            click({200, 0, 200});
            const auto found = editor.sideAt(at({200, 0, 200}));
            EXPECT_TRUE(found);
            side = found.value_or(commands::Side{});
            EXPECT_EQ(commands::texturedMaterial(editor.document, side), material);
        }
        [[nodiscard]] TexturePins pins() const { return commands::pinsOf(editor.document, side); }
    };
    void expectNear(Vec3 a, Vec3 b, double by = 1e-6) { EXPECT_LT(distance(a, b), by) << a.x << ' ' << a.y << ' ' << a.z << " / " << b.x << ' ' << b.y << ' ' << b.z; }
}

TEST(Colors, GoThereAndBack)
{
    for (int r = 0; r < 256; r += 15)
        for (int g = 0; g < 256; g += 15)
            for (int b = 0; b < 256; b += 15)
            {
                const Color c{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b), 77};
                ASSERT_EQ(fromHls(toHls(c), 77), c);
                ASSERT_EQ(fromHsb(toHsb(c), 77), c);
            }
}

TEST(Colors, ATintedTextureHasTheColorThatWasChosen)
{
    Material brick = libraryMaterial("Red Brick");
    Image image = *decodeImage(library::pictureOf(brick));
    const Image before = image;
    commands::recolor(brick, {60, 90, 170, 255});
    ASSERT_TRUE(brick.isTinted());
    tint(image, brick);
    const Color mean = image.mean();
    EXPECT_GT(mean.b, mean.r + 40);
    for (const auto& [got, wanted] : {std::pair{mean.r, 60}, std::pair{mean.g, 90}, std::pair{mean.b, 170}})
        EXPECT_NEAR(got, wanted, 28);
    commands::resetColor(brick);
    EXPECT_FALSE(brick.isTinted());
    EXPECT_EQ(brick, libraryMaterial("Red Brick"));
    // With one hue there is one hue.
    commands::recolor(brick, {60, 90, 170, 255});
    brick.colorize = true;
    image = before;
    tint(image, brick);
    for (std::size_t i = 0; i < image.rgba.size(); i += 4004)
        if (const Hsb c = toHsb({image.rgba[i], image.rgba[i + 1], image.rgba[i + 2], 255}); c.s > 0.2 && c.b > 0.2)
        {
            EXPECT_NEAR(c.h, toHsb({60, 90, 170, 255}).h, 6);
        }
}

TEST(Texture, PinsAndPlacementsAgree)
{
    const Plane plane = Plane::through({10, 20, 30}, {1, 2, 0.5});
    const PlaneFrame frame(plane);
    const TexturePins pins{frame.to3D({5, 7}), frame.to3D({900, 300}), frame.to3D({-200, 1100})};
    for (const bool back : {false, true})
    {
        const auto placement = placementOf(plane, pins, back);
        ASSERT_TRUE(placement);
        const TexturePins again = pinsOf(plane, placement, back);
        expectNear(again.origin, pins.origin);
        expectNear(again.right, pins.right);
        expectNear(again.up, pins.up);
    }
    EXPECT_FALSE(placementOf(plane, {pins.origin, pins.right, pins.right}, false));
}

TEST(Texture, StaysOnAFaceThatIsMovedTurnedOrReversed)
{
    Bricks hand;
    Document& document = hand.editor.document;
    commands::turnTexture(document, hand.side, 30);
    const TexturePins before = hand.pins();
    commands::reverseFaces(document); // nothing is selected
    document.select({{Entity::Kind::Face, hand.side.face}});
    commands::reverseFaces(document);
    hand.side.back = !hand.side.back;
    expectNear(hand.pins().origin, before.origin);
    expectNear(hand.pins().right, before.right);

    const Transform turn = Transform::translation({50, 60, 70}) * Transform::rotation({}, Z_AXIS, 1);
    document.begin("Test");
    std::map<Id, Vec3> to;
    for (const Id v : document.activeContent().mesh.vertices.ids())
        to[v] = turn.point(document.activeContent().mesh.position(v));
    document.mesh().moveVertices(to);
    document.commit();
    ASSERT_TRUE(document.activeContent().mesh.faces.has(hand.side.face));
    expectNear(hand.pins().origin, turn.point(before.origin));
    expectNear(hand.pins().up, turn.point(before.up));

    document.begin("Test");
    document.mesh().transform(Transform::scaling({}, {2, 2, 2}));
    document.commit();
    expectNear(hand.pins().right, turn.point(before.right) * 2);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(Texture, IsTurnedFlippedFittedAndReset)
{
    Bricks hand;
    Document& document = hand.editor.document;
    const TexturePins usual = hand.pins();
    for (int i = 0; i < 4; ++i)
        commands::turnTexture(document, hand.side, 90);
    expectNear(hand.pins().origin, usual.origin);
    commands::flipTexture(document, hand.side, false);
    EXPECT_LT(dot(hand.pins().right - hand.pins().origin, usual.right - usual.origin), 0);
    commands::flipTexture(document, hand.side, false);
    expectNear(hand.pins().right, usual.right);
    commands::fitTexture(document, hand.side);
    // The tile is 1000 wide and is as large as the wall now.
    EXPECT_NEAR(distance(hand.pins().origin, hand.pins().right), 400, 1e-6);
    commands::resetTexture(document, hand.side);
    EXPECT_FALSE(document.activeContent().mesh.faces[hand.side.face].look.frontPlacement);
    EXPECT_FALSE(document.activeContent().mesh.faces[hand.side.face].look.backPlacement);
}

TEST(Texture, AUniqueOneShowsWhatWasThere)
{
    Bricks hand;
    Document& document = hand.editor.document;
    commands::turnTexture(document, hand.side, 20);
    const Id made = commands::makeUniqueTexture(document, hand.side);
    ASSERT_NE(made, NONE);
    ASSERT_NE(made, hand.material);
    const Material& unique = document.model().materials[made];
    EXPECT_EQ(commands::texturedMaterial(document, hand.side), made);
    // A square of 400, seen at a slant of 20 degrees.
    const double wide = 400 * (std::cos(20 * std::numbers::pi / 180) + std::sin(20 * std::numbers::pi / 180));
    EXPECT_NEAR(unique.width, wide, 1e-6);
    EXPECT_NEAR(unique.height, wide, 1e-6);
    const auto picture = decodeImage(*document.model().textures.at(unique.texture));
    ASSERT_TRUE(picture);
    EXPECT_NEAR(picture->width, 256 * wide / 1000, 1);
    const Color a = unique.color, b = document.model().materials[hand.material].color;
    EXPECT_NEAR(a.r, b.r, 20);
    document.undo();
    EXPECT_FALSE(document.model().materials.has(made));
}

TEST(TextureTool, ATileInTheMiddleHasThePins)
{
    Bricks hand;
    Document& document = hand.editor.document;
    // On a wall of many tiles a tile in its middle has the pins, not the first one, which may lie beside it.
    const auto resize = [&](double size) {
        document.begin("Size");
        document.change().materials[hand.material].width = document.change().materials[hand.material].height = size;
        document.commit();
    };
    resize(50);
    hand.editor.positionTexture(hand.side);
    const Vec3 red = hand.editor.overlay().dots.front().at;
    EXPECT_LE(std::abs(red.x - 200), 60);
    EXPECT_LE(std::abs(red.z - 200), 60);
    const TexturePins before = hand.pins();
    hand.drag(red, red + Vec3{20, 0, 10});
    expectNear(hand.pins().origin, before.origin + Vec3{20, 0, 10}, 0.5);
    expectNear(hand.editor.overlay().dots.front().at, red + Vec3{20, 0, 10}, 0.5);
    // Turning about a pin in the middle leaves the texture where the pin is.
    const Vec3 fixed = hand.editor.overlay().dots.front().at, green = hand.editor.overlay().dots[1].at;
    hand.drag(green, fixed + Vec3{0, 0, 50});
    expectNear(hand.editor.overlay().dots.front().at, fixed, 0.5);
    // Laid anew by a command, it has them in the middle again.
    resize(1000);
    commands::fitTexture(document, hand.side);
    EXPECT_LE(distance(hand.editor.overlay().dots.front().at, hand.pins().origin), 1e-6);
}

TEST(TextureTool, PinsAreDraggedAndEveryDragIsOneStep)
{
    Bricks hand;
    Document& document = hand.editor.document;
    hand.editor.positionTexture(hand.side);
    ASSERT_NE(dynamic_cast<TextureTool*>(&hand.editor.tool()), nullptr);
    EXPECT_EQ(hand.editor.overlay().dots.size(), 4U);
    TexturePins before = hand.pins();
    hand.drag({200, 0, 200}, {260, 0, 230});
    expectNear(hand.pins().origin, before.origin + Vec3{60, 0, 30}, 0.5);
    EXPECT_EQ(document.undoName(), "Position Texture");
    commands::fitTexture(document, hand.side);
    before = hand.pins(); // from corner to corner of the wall
    hand.drag(before.right, {200, 0, 200});
    EXPECT_NEAR(distance(hand.pins().origin, hand.pins().right), 200 * std::numbers::sqrt2, 0.5);
    EXPECT_NEAR(dot(hand.pins().right - hand.pins().origin, hand.pins().up - hand.pins().origin), 0, 1);
    hand.editor.undo();
    expectNear(hand.pins().right, before.right);
    ASSERT_NE(dynamic_cast<TextureTool*>(&hand.editor.tool()), nullptr);
    hand.drag(before.up, {100, 0, 200});
    EXPECT_NEAR(distance(hand.pins().origin, hand.pins().up), std::hypot(100, 200), 0.5);
    // Shift turns without scaling.
    hand.editor.undo();
    hand.drag(before.right, {200, 0, 200}, {true, false, false});
    EXPECT_NEAR(distance(hand.pins().origin, hand.pins().right), 400, 1e-3);
    hand.press(Key::Enter);
    EXPECT_EQ(dynamic_cast<TextureTool*>(&hand.editor.tool()), nullptr);
}

namespace
{
    /// What of the texture a point of a face shows, seen from the side.
    Vec2 shownAt(const Mesh& mesh, commands::Side side, Vec3 p)
    {
        const Vec2 at = mesh.shownPlacement(mesh.faces[side.face], side.back).at(onPlane(PlaneFrame(mesh.faces[side.face].plane), p));
        return {side.back ? -at.x : at.x, at.y};
    }
}

TEST(Placement, BetweenFourPoints)
{
    const std::array<Vec2, 4> corners{Vec2{10, 20}, Vec2{310, 40}, Vec2{250, 200}, Vec2{40, 280}};
    const auto placement = Placement::between(corners, {1000, 500}, {2000, 1500});
    ASSERT_TRUE(placement);
    EXPECT_TRUE(placement->isBent());
    const std::array<Vec2, 4> places{Vec2{1000, 500}, Vec2{2000, 500}, Vec2{2000, 1500}, Vec2{1000, 1500}};
    for (std::size_t i = 0; i < 4; ++i)
    {
        EXPECT_LT(length(placement->at(corners[i]) - places[i]), 1e-6);
        const auto back = placement->whereIs(places[i]);
        ASSERT_TRUE(back);
        EXPECT_LT(length(*back - corners[i]), 1e-6);
    }
    const Vec2 p{120, 130}, near = p + Vec2{0.01, -0.02};
    EXPECT_LT(length(placement->straight(p).at(p) - placement->at(p)), 1e-6);
    EXPECT_LT(length(placement->straight(p).at(near) - placement->at(near)), 1e-3);
    EXPECT_FALSE(placement->straight(p).isBent());
    // Without perspective, and what cannot be.
    const auto plain = Placement::between({Vec2{0, 0}, Vec2{200, 0}, Vec2{250, 100}, Vec2{50, 100}}, {0, 0}, {1000, 1000});
    ASSERT_TRUE(plain);
    EXPECT_FALSE(plain->isBent());
    EXPECT_FALSE(Placement::between({Vec2{0, 0}, Vec2{200, 0}, Vec2{50, 40}, Vec2{0, 200}}, {0, 0}, {1000, 1000}));
    EXPECT_FALSE(Placement::between({Vec2{0, 0}, Vec2{200, 0}, Vec2{100, 0}, Vec2{0, 200}}, {0, 0}, {1000, 1000}));
}

TEST(TextureTool, TheFourthPinLaysTheTextureInPerspective)
{
    Bricks hand;
    Document& document = hand.editor.document;
    commands::fitTexture(document, hand.side);
    hand.editor.positionTexture(hand.side);
    const auto dots = hand.editor.overlay().dots;
    ASSERT_EQ(dots.size(), 4U);
    const Vec3 origin = dots[0].at, right = dots[1].at, across = dots[3].at;
    hand.drag(across, {300, 0, 250});
    const auto show = [&](Vec3 p) { return shownAt(hand.mesh(), hand.side, p); };
    const Vec2 zero = show(origin);
    const Material& brick = document.model().materials[hand.material];
    EXPECT_NEAR(show(right).x - zero.x, brick.width, 1e-3);
    EXPECT_NEAR(show({300, 0, 250}).x - zero.x, brick.width, 5);
    EXPECT_NEAR(show({300, 0, 250}).y - zero.y, brick.height, 5);
    expectNear(hand.editor.overlay().dots[3].at, {300, 0, 250}, 0.5);
    // One whose horizon would cross the wall is not taken.
    const Vec2 was = show({200, 0, 100});
    hand.drag({300, 0, 250}, {50, 0, 50});
    ASSERT_LT(length(show({200, 0, 100}) - was), 1e-6);
    // It stays with the face, whatever happens to that, and in the file.
    const auto sides = [&] {
        const FaceLook& look = document.activeContent().mesh.faces[hand.side.face].look;
        return hand.side.back ? look.backPlacement : look.frontPlacement;
    };
    ASSERT_TRUE(sides()->isBent());
    const Bytes saved = file::write({document.model(), {}, {}});
    const Model back = file::read(saved).model;
    int bent = 0;
    for (const Id f : back.root().mesh.faces.ids())
        for (const auto& one : {back.root().mesh.faces[f].look.frontPlacement, back.root().mesh.faces[f].look.backPlacement})
            if (one && one->isBent())
            {
                ++bent;
                for (std::size_t i = 0; i < 9; ++i)
                    EXPECT_DOUBLE_EQ(one->m[i], sides()->m[i]);
            }
    EXPECT_EQ(bent, 1);
    document.select({{Entity::Kind::Face, hand.side.face}});
    commands::reverseFaces(document);
    hand.side.back = !hand.side.back;
    EXPECT_LT(length(show({200, 0, 100}) - was), 1e-6);
    document.begin("Test");
    document.mesh().transform(Transform::translation({30, 40, 50}) * Transform::rotation({}, Z_AXIS, 0.7));
    document.commit();
    EXPECT_LT(length(show((Transform::translation({30, 40, 50}) * Transform::rotation({}, Z_AXIS, 0.7)).point({200, 0, 100})) - was), 1e-6);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(PaintTool, AProjectedTextureIsThrownOntoOtherFaces)
{
    Bricks hand;
    Document& document = hand.editor.document;
    commands::turnTexture(document, hand.side, 25);
    commands::setProjected(document, hand.side, true);
    EXPECT_TRUE(commands::isProjected(document, hand.side));
    // A face at a slant in front of the wall.
    document.begin("Test");
    const Id leaning = document.mesh().addFace({document.mesh().addVertex({500, 0, 0}), document.mesh().addVertex({900, 0, 0}), document.mesh().addVertex({900, 300, 400}), document.mesh().addVertex({500, 300, 400})}, {}, {});
    document.commit();
    hand.click({200, 0, 200}, {false, false, true});
    ASSERT_TRUE(hand.editor.paintSample);
    hand.click({700, 150, 200});
    const auto side = hand.editor.sideAt(hand.at({700, 150, 200}));
    ASSERT_TRUE(side);
    ASSERT_EQ(side->face, leaning);
    EXPECT_TRUE(commands::isProjected(document, *side));
    for (const Vec3 p : {Vec3{500, 0, 0}, Vec3{900, 300, 400}, Vec3{620, 75, 100}})
        EXPECT_LT(length(shownAt(hand.mesh(), *side, p) - shownAt(hand.mesh(), hand.side, {p.x, 0, p.z})), 1e-6) << "what is in front of it on the wall";
    commands::setProjected(document, hand.side, false);
    EXPECT_FALSE(commands::isProjected(document, hand.side));
}

TEST(PaintTool, TakesAMaterialAsItLies)
{
    Bricks hand;
    commands::turnTexture(hand.editor.document, hand.side, 45);
    hand.editor.choosePaint(NONE);
    hand.click({200, 0, 200}, {false, false, true});
    EXPECT_EQ(hand.editor.paint, hand.material);
    ASSERT_TRUE(hand.editor.paintSample);
    hand.click({200, 200, 400});
    const auto top = hand.editor.sideAt(hand.at({200, 200, 400}));
    ASSERT_TRUE(top);
    const FaceLook& look = hand.mesh().faces[top->face].look;
    EXPECT_EQ(top->back ? look.backPlacement : look.frontPlacement, hand.editor.paintSample->placement);
    // Another material begins anew.
    hand.editor.choosePaint(commands::addMaterial(hand.editor.document, {"Plain", {1, 2, 3, 255}, "", 1000, 1000}));
    hand.click({200, 200, 400});
    const FaceLook& now = hand.mesh().faces[top->face].look;
    EXPECT_FALSE(top->back ? now.backPlacement : now.frontPlacement);
}

TEST(Editor, APickedPlaceIsNotForTheTool)
{
    Bricks hand;
    int asked = 0;
    const auto steps = hand.editor.document.undoName();
    hand.editor.pick("Click something.", [&](Vec2 at) {
        ++asked;
        EXPECT_EQ(hand.editor.materialAt(at)->material, hand.material);
    });
    hand.click({200, 0, 200});
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(hand.editor.document.undoName(), steps);
    hand.editor.pick("Click something.", [&](Vec2) { ++asked; });
    hand.press(Key::Escape);
    EXPECT_FALSE(hand.editor.isPicking());
    EXPECT_EQ(asked, 1);
}

TEST(Commands, AreaAndSelectionByMaterial)
{
    Bricks hand;
    Document& document = hand.editor.document;
    EXPECT_NEAR(commands::areaOf(document.model(), hand.material), 400.0 * 400, 1e-3);
    EXPECT_EQ(commands::havingMaterial(document, hand.material).size(), 1U);
    // Twice as large in a group that is scaled.
    hand.editor.selectAll();
    const Id group = commands::makeInstance(document, Definition::Kind::Group);
    document.begin("Test");
    document.active().instances[group].at = Transform::scaling({}, {1, 1, 2});
    document.commit();
    EXPECT_NEAR(commands::areaOf(document.model(), hand.material), 400.0 * 800, 1e-3);
}

TEST(Commands, StatisticsReplaceAndRemove)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.box(100, 100, 100);
    hand.editor.selectAll();
    const Id one = commands::makeInstance(document, Definition::Kind::Component, "Cube");
    const Id cube = document.activeContent().instances[one].definition;
    document.begin("Copy");
    Instance copy = document.active().instances[one];
    copy.at.t = {300, 0, 0};
    document.active().instances.add(copy);
    document.commit();
    EXPECT_EQ(commands::instancesOf(document, cube).size(), 2U);
    const auto all = commands::statisticsOf(document.model(), Model::ROOT, true), top = commands::statisticsOf(document.model(), Model::ROOT, false);
    EXPECT_EQ(all.faces, 12);
    EXPECT_EQ(all.edges, 24);
    EXPECT_EQ(all.instances, 2);
    EXPECT_EQ(top.faces, 0);

    const auto& chair = *std::ranges::find(library::components(), "Chair", &library::ComponentEntry::name);
    document.select({{Entity::Kind::Instance, one}});
    commands::replaceSelected(document, commands::clipOf(chair.build(), chair.name));
    EXPECT_EQ(document.model().definition(document.activeContent().instances[one].definition).name, "Chair");
    commands::removeComponent(document, cube);
    EXPECT_FALSE(document.model().definitions.has(cube));
    EXPECT_EQ(document.activeContent().instances.size(), 1U);
}

TEST(Commands, AComponentIsAModelOfItsOwn)
{
    const auto& bed = *std::ranges::find(library::components(), "Double Bed", &library::ComponentEntry::name);
    Hand hand;
    hand.editor.place(commands::clipOf(bed.build(), bed.name), "Place Component");
    hand.click({100, 100, 0});
    const Id definition = hand.editor.document.activeContent().instances[*hand.editor.document.activeContent().instances.ids().begin()].definition;
    const Model alone = commands::modelOf(hand.editor.document.model(), definition);
    EXPECT_EQ(alone.title, "Double Bed");
    EXPECT_EQ(alone.root().instances.size(), bed.build().root().instances.size());
    EXPECT_FALSE(alone.textures.empty());
    EXPECT_NO_THROW((void)file::read(file::write({alone, {}, {}})));
}

TEST(Styles, AreTakenChangedKeptAndMixed)
{
    Document document;
    const auto& blueprint = *std::ranges::find(library::styles(), "Blueprint", &library::StyleEntry::name);
    commands::addStyle(document, {blueprint.name, blueprint.description, blueprint.style});
    EXPECT_EQ(document.model().styles.size(), 2U);
    EXPECT_EQ(document.model().style, blueprint.style);
    EXPECT_FALSE(commands::isStyleChanged(document.model()));
    // It is taken once.
    commands::useStyle(document, 0);
    commands::addStyle(document, {blueprint.name, blueprint.description, blueprint.style});
    EXPECT_EQ(document.model().styles.size(), 2U);

    commands::change(document, "Test", [](Model& m) { m.style.jitter = true; });
    EXPECT_TRUE(commands::isStyleChanged(document.model()));
    commands::createStyle(document);
    EXPECT_EQ(document.model().styles.back().name, "Blueprint 1");
    EXPECT_FALSE(commands::isStyleChanged(document.model()));
    commands::removeStyle(document, 2);
    EXPECT_EQ(document.model().activeStyle, 0U);

    const auto& ocean = *std::ranges::find(library::styles(), "Ocean", &library::StyleEntry::name);
    const Style before = document.model().style;
    commands::mixStyle(document, ocean.style, {}, {StylePart::Background});
    EXPECT_EQ(document.model().style.sky, ocean.style.sky);
    EXPECT_EQ(document.model().style.front, before.front);
    commands::purgeStyles(document);
    EXPECT_EQ(document.model().styles.size(), 1U);
}

TEST(Styles, AllPartsTogetherAreTheWholeStyle)
{
    Style into, from;
    for (const auto& one : library::styles())
    {
        into = {};
        from = one.style;
        from.watermarks.push_back({"Mark", "mark.png"});
        from.selected = {1, 2, 3, 255};
        from.sectionCutWidth = 7;
        from.transparency = false;
        for (const StylePart part : {StylePart::Edges, StylePart::Faces, StylePart::Background, StylePart::Watermarks, StylePart::Modeling})
            mix(into, from, part);
        EXPECT_EQ(into, from) << one.name;
    }
}

TEST(File, KeepsColorsStylesAndWatermarks)
{
    Bricks hand;
    Document& document = hand.editor.document;
    commands::change(document, "Test", [&](Model& m) {
        commands::recolor(m.materials[hand.material], {60, 90, 170, 255});
        m.materials[hand.material].colorize = true;
        m.style.sectionCut = {9, 8, 7, 255};
        m.style.transparency = false;
        m.style.endpointLength = 21;
    });
    const Bytes picture = encodePng({2, 2, Bytes(16, 200)});
    commands::addWatermark(document, "logo.png", picture, true);
    commands::change(document, "Test", [&](Model& m) {
        Watermark& mark = m.style.watermarks.front();
        mark.fit = Watermark::Fit::Place;
        mark.x = 0.25;
        mark.opacity = 33;
    });
    commands::createStyle(document);
    // Purging leaves what a style needs.
    commands::purge(document);
    const Model back = file::read(file::write({document.model(), {}, {}})).model;
    EXPECT_EQ(back.style, document.model().style);
    EXPECT_EQ(back.styles, document.model().styles);
    EXPECT_EQ(back.activeStyle, 1U);
    EXPECT_EQ(back.materials[0], document.model().materials[hand.material]);
    EXPECT_EQ(*back.textures.at("logo.png"), picture);
}

TEST(File, MaterialsAndStylesByThemselves)
{
    const Material& brick = libraryMaterial("Red Brick");
    const auto material = file::readMaterial(file::write(file::MaterialFile{brick, library::pictureOf(brick)}));
    EXPECT_EQ(material.material, brick);
    EXPECT_EQ(material.picture, library::pictureOf(brick));
    file::StyleFile style{{"Mine", "With a logo", {}}, {{"logo.png", std::make_shared<const Bytes>(encodePng({1, 1, Bytes(4, 255)}))}}};
    style.style.style.watermarks.push_back({"Logo", "logo.png"});
    const auto back = file::readStyle(file::write(style));
    EXPECT_EQ(back.style, style.style);
    EXPECT_EQ(back.pictures.size(), 1U);
    EXPECT_THROW((void)file::readStyle(file::write(file::MaterialFile{brick, library::pictureOf(brick)})), std::runtime_error);
    style.pictures.clear();
    EXPECT_THROW((void)file::readStyle(file::write(style)), std::runtime_error);
}

TEST(Collections, NamesAreMadeFitForFiles)
{
    const auto directory = std::filesystem::temp_directory_path() / ("cna-sketch-test-" + std::to_string(::testing::UnitTest::GetInstance()->random_seed()) + "-" + std::to_string(Definition::freshStamp()) + "-collections");
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "Sub");
    const auto path = collections::freePath(directory, "Red / Brick?", ".cskm");
    EXPECT_EQ(path.filename(), "Red _ Brick_.cskm");
    file::writeBytes(path, {1});
    EXPECT_EQ(collections::freePath(directory, "Red / Brick?", ".cskm").filename(), "Red _ Brick_ 2.cskm");
    EXPECT_EQ(collections::freePath(directory, "..", ".cskm").filename(), "Unnamed.cskm");
    file::writeBytes(directory / "other.txt", {1});
    EXPECT_EQ(collections::filesOf(directory, ".cskm"), std::vector{path});
    EXPECT_EQ(collections::directoriesOf(directory), std::vector{directory / "Sub"});
    EXPECT_TRUE(collections::filesOf(directory / "nowhere", ".cskm").empty());
    collections::writeList(directory / "list", {path, "/tmp/ž"});
    EXPECT_EQ(collections::readList(directory / "list"), (std::vector<std::filesystem::path>{path, "/tmp/ž"}));
    std::filesystem::remove_all(directory);
}

TEST(Library, ComponentsAreSoundAndCanBeSeen)
{
    std::set<std::string> names;
    for (const auto& entry : library::components())
    {
        const Model model = entry.build();
        EXPECT_TRUE(names.insert(entry.name).second);
        for (const Id d : model.definitions.ids())
        {
            const auto problems = model.definition(d).mesh.problems();
            EXPECT_TRUE(problems.empty()) << entry.name << ": " << (problems.empty() ? "" : problems.front());
        }
        EXPECT_LT(std::abs(commands::clipOf(model, entry.name).box.low.z), 100) << entry.name << " does not stand on the ground";
        const Image picture = previewOf(model, Model::ROOT, 32);
        EXPECT_GT(std::ranges::count_if(picture.rgba, [](std::uint8_t b) { return b != 0; }), 60) << entry.name;
    }
}

TEST(Library, TilesFitTogether)
{
    // What is beyond one border is what is inside the other one, so the step between them is like any other step.
    for (const auto& entry : library::materials())
    {
        if (entry.material.texture.empty())
            continue;
        const Image image = *decodeImage(library::pictureOf(entry.material));
        const auto step = [&](int x0, int y0, int x1, int y1) {
            const auto at = [&](int x, int y) { return &image.rgba[static_cast<std::size_t>(y * image.width + x) * 4]; };
            const auto *a = at(x0, y0), *b = at(x1, y1);
            return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
        };
        const int n = image.width;
        std::vector<double> across(static_cast<std::size_t>(n)), down(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i)
            for (int k = 0; k < n; ++k)
            {
                across[static_cast<std::size_t>(i)] += step(i, k, (i + 1) % n, k);
                down[static_cast<std::size_t>(i)] += step(k, i, k, (i + 1) % n);
            }
        EXPECT_LE(across.back(), 1.3 * *std::max_element(across.begin(), across.end() - 1) + n) << entry.material.name << " from left to right";
        EXPECT_LE(down.back(), 1.3 * *std::max_element(down.begin(), down.end() - 1) + n) << entry.material.name << " from top to bottom";
    }
}

TEST(Paint, ANewMaterialComesWithWhatIsPainted)
{
    Hand hand;
    hand.box(400, 400, 400);
    Document& document = hand.editor.document;
    const Material& brick = libraryMaterial("Red Brick");
    hand.editor.choosePaint(commands::NewMaterial{brick, library::pictureOf(brick)});
    EXPECT_TRUE(document.model().materials.empty());
    EXPECT_TRUE(hand.editor.hasPaint());
    hand.use(ToolKind::PaintBucket);
    hand.click({200, 0, 200});
    ASSERT_TRUE(document.model().materials.has(hand.editor.paint));
    EXPECT_FALSE(hand.editor.newPaint);
    EXPECT_EQ(document.undoName(), "Paint");
    hand.click({400, 200, 200});
    EXPECT_EQ(document.model().materials.size(), 1U);
    hand.editor.undo();
    hand.editor.undo();
    EXPECT_TRUE(document.model().materials.empty());
}

TEST(Components, ContentIsReplacedForEveryInstance)
{
    Hand hand;
    Document& document = hand.editor.document;
    const auto& all = library::components();
    const auto clip = commands::clipOf(all[0].build(), "First");
    document.begin("Place");
    (void)commands::insert(document, clip, {});
    const auto placed = commands::insert(document, clip, Transform::translation({5000, 0, 0}));
    document.commit();
    const Id definition = document.activeContent().instances[placed.begin()->id].definition;
    ASSERT_EQ(document.model().uses(definition), 2);
    const auto other = commands::clipOf(all[2].build(), "Other");
    commands::replaceContent(document, definition, other);
    EXPECT_EQ(document.model().definition(definition).name, "First");
    EXPECT_EQ(document.model().uses(definition), 2);
    EXPECT_NEAR(document.model().bounds(definition).size().x, other.model.bounds().size().x, 1e-6);
    document.undo();
    EXPECT_NEAR(document.model().bounds(definition).size().x, clip.model.bounds().size().x, 1e-6);
}

TEST(Materials, OnlyTheSelectedFacesChange)
{
    Hand hand;
    hand.box(100, 100, 100);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    commands::change(document, "Paint", [&](Model& m) {
        const Id glass = m.materials.add(Material{"Glass", {100, 150, 200, 255}, ""});
        for (const Id f : document.mesh().faces.ids())
            document.mesh().faces[f].look.front = glass;
    });
    const Id glass = document.model().findMaterial("Glass");
    EXPECT_FALSE(commands::isShared(document, glass)) << "everything that has it is selected";
    EXPECT_EQ(commands::makeUniqueMaterial(document, glass), NONE);
    const Id face = *hand.mesh().faces.ids().begin();
    document.select({{Entity::Kind::Face, face}});
    ASSERT_TRUE(commands::isShared(document, glass));
    const Id own = commands::makeUniqueMaterial(document, glass);
    ASSERT_NE(own, NONE);
    Material clear = document.model().materials[own];
    clear.color.a = 100;
    commands::changeMaterial(document, own, clear);
    for (const Id f : hand.mesh().faces.ids())
        EXPECT_EQ(document.model().materials[hand.mesh().faces[f].look.front].color.a, f == face ? 100 : 255);
    EXPECT_NE(document.model().materials[own].name, "Glass");
    document.undo();
    document.undo();
    EXPECT_EQ(hand.mesh().faces[face].look.front, glass);
}
