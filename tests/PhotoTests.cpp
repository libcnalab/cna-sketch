// SPDX-License-Identifier: MIT
#include <cmath>

#include "Hand.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "tools/PhotoTool.hpp"

using namespace sketch;

namespace
{
    Bytes picture(int width, int height)
    {
        Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width * height * 4), 200)};
        return encodePng(image);
    }

    /// Whoever took the photograph, with a box of 2000 by 1500 by 1000 whose near corner is the origin.
    struct Photographer
    {
        Camera camera;
        Photographer()
        {
            camera.eye = {3000, -5000, 2600};
            camera.target = {-500, 400, 300};
            camera.fieldOfView = 40;
            camera.aspect = 1.25;
        }
        [[nodiscard]] Vec2 see(Vec3 p) const
        {
            const Projection photo(camera, 1250, 1000);
            return photo.toPhoto(photo.toPixel(p).value());
        }
        [[nodiscard]] PhotoMatch lines() const
        {
            PhotoMatch m = PhotoMatch::fresh("photo.png", 1.25);
            m.red = {PhotoMatch::Line{see({-2000, 0, 1000}), see({0, 0, 1000})}, PhotoMatch::Line{see({-2000, 0, 0}), see({0, 0, 0})}};
            m.green = {PhotoMatch::Line{see({0, 0, 1000}), see({0, 1500, 1000})}, PhotoMatch::Line{see({0, 0, 0}), see({0, 1500, 0})}};
            m.origin = see({});
            m.distance = length(camera.eye);
            return m;
        }
    };

    std::size_t addPhoto(Editor& editor)
    {
        return commands::addPhoto(editor.document, "photo.png", picture(50, 40), commands::sceneOf(editor.document, editor.camera(), ""));
    }
}

TEST(Photo, LinesSayWhereItWasTakenFrom)
{
    const Photographer who;
    const auto camera = who.lines().camera({});
    ASSERT_TRUE(camera);
    EXPECT_NEAR(distance(camera->eye, who.camera.eye), 0, 1e-3);
    EXPECT_NEAR(distance(camera->forward(), who.camera.forward()), 0, 1e-6);
    EXPECT_NEAR(distance(camera->upward(), who.camera.upward()), 0, 1e-6);
    EXPECT_NEAR(camera->fieldOfView, 40, 1e-6);
}

TEST(Photo, OneOfTheDirectionsMayRunAcrossThePicture)
{
    // Straight from the front: the red lines never meet, and nothing says how wide the lens was.
    PhotoMatch m = PhotoMatch::fresh("photo.png", 1.5);
    m.red = {PhotoMatch::Line{Vec2{-0.4, 0.2}, Vec2{0.4, 0.2}}, PhotoMatch::Line{Vec2{-0.4, -0.2}, Vec2{0.4, -0.2}}};
    m.green = {PhotoMatch::Line{Vec2{-0.4, 0.2}, Vec2{-0.2, 0.1}}, PhotoMatch::Line{Vec2{-0.4, -0.2}, Vec2{-0.2, -0.1}}};
    const auto camera = m.camera({});
    ASSERT_TRUE(camera);
    EXPECT_NEAR(distance(camera->forward(), Y_AXIS), 0, 1e-6);
    EXPECT_NEAR(distance(camera->right(), X_AXIS), 0, 1e-6);
}

TEST(Photo, WhatNoCameraCanSeeIsRefused)
{
    PhotoMatch m = PhotoMatch::fresh("photo.png", 1.5);
    ASSERT_TRUE(m.camera({}));
    m.green = {PhotoMatch::Line{Vec2{-0.4, 0.12}, Vec2{-0.07, 0.19}}, m.red[1]};
    EXPECT_FALSE(m.camera({})); // both to the same side
    m.green = {m.red[0], m.red[0]};
    EXPECT_FALSE(m.camera({}));
}

TEST(Photo, ItIsEnlargedAndMovedWithoutLeavingItsPlace)
{
    Hand hand;
    const std::size_t scene = addPhoto(hand.editor);
    const Camera camera = hand.editor.document.model().scenes[scene].camera;
    hand.editor.setCamera(camera);
    ASSERT_NE(hand.editor.photoOf(hand.editor.camera()), nullptr);
    const Vec2 pixel{300, 500}, place = hand.editor.projection().toPhoto(pixel);
    hand.editor.zoom(0.5, pixel);
    EXPECT_NEAR(length(hand.editor.projection().toPhoto(pixel) - place), 0, 1e-9);
    hand.editor.pan({100, 100}, {140, 90}, {});
    EXPECT_NEAR(length(hand.editor.projection().toPhoto(pixel + Vec2{40, -10}) - place), 0, 1e-9);
    EXPECT_NE(hand.editor.photoOf(hand.editor.camera()), nullptr);
    // A point is where the line of sight through its pixel goes.
    const Projection seen = hand.editor.projection();
    const Vec3 p{300, 200, 100};
    const Ray ray = seen.ray(seen.toPixel(p).value());
    EXPECT_NEAR(length(cross(p - ray.origin, ray.direction)), 0, 1e-6);
    // The matrices for drawing say the same as toPixel().
    const auto v = seen.viewMatrix(), m = seen.projectionMatrix(1, 1e5);
    const double in[] = {p.x, p.y, p.z, 1};
    double eye[4]{}, clip[4]{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            eye[i] += in[j] * v[static_cast<std::size_t>(j * 4 + i)];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            clip[i] += eye[j] * m[static_cast<std::size_t>(j * 4 + i)];
    EXPECT_NEAR((clip[0] / clip[3] + 1) / 2 * seen.width(), seen.toPixel(p)->x, 1e-6);
    EXPECT_NEAR((1 - clip[1] / clip[3]) / 2 * seen.height(), seen.toPixel(p)->y, 1e-6);
}

TEST(Photo, TurningTheViewLeavesIt)
{
    Hand hand;
    const std::size_t scene = addPhoto(hand.editor);
    hand.editor.setCamera(hand.editor.document.model().scenes[scene].camera);
    const Vec2 before = hand.at({0, 0, 0});
    hand.editor.orbit({500, 400}, {500.01, 400});
    EXPECT_EQ(hand.editor.photoOf(hand.editor.camera()), nullptr);
    EXPECT_EQ(hand.editor.camera().aspect, 0);
    EXPECT_NEAR(length(hand.at({0, 0, 0}) - before), 0, 1); // it does not jump
}

TEST(Photo, TheHandMatchesABox)
{
    Hand hand;
    Editor& editor = hand.editor;
    const std::size_t scene = addPhoto(editor);
    editor.matchPhoto(scene);
    ASSERT_TRUE(editor.isMatchingPhoto());
    const Photographer who;
    const PhotoMatch to = who.lines();
    const auto drag = [&](Vec2 from, Vec2 target) {
        const Vec2 a = editor.projection().fromPhoto(from), b = editor.projection().fromPhoto(target);
        editor.mouseMove(a, {});
        editor.mouseDown(a, {});
        for (int i = 1; i <= 5; ++i)
            editor.mouseMove(a + (b - a) * (i / 5.0), {});
        editor.mouseUp(b, {});
    };
    const PhotoMatch from = *editor.document.model().scenes[scene].photo;
    drag(from.origin, {0.55, -0.45}); // out of the way
    // The outer ends first: the inner ones meet at the corner.
    drag(from.red[0][0], to.red[0][0]);
    drag(from.red[1][0], to.red[1][0]);
    drag(from.green[0][1], to.green[0][1]);
    drag(from.green[1][1], to.green[1][1]);
    drag(from.red[0][1], to.red[0][1]);
    drag(from.red[1][1], to.red[1][1]);
    drag(from.green[0][0], to.green[0][0]);
    drag(from.green[1][0], to.green[1][0]);
    drag({0.55, -0.45}, to.origin);
    const Camera camera = editor.document.model().scenes[scene].camera;
    EXPECT_NEAR(distance(camera.forward(), who.camera.forward()), 0, 1e-4);
    EXPECT_NEAR(camera.fieldOfView, 40, 0.01);
    EXPECT_TRUE(editor.camera().seesLike(camera));
    // The upper corner of the box is 1000 high: click it on the blue axis and say so.
    const Vec2 corner = editor.projection().fromPhoto(who.see({0, 0, 600}));
    editor.mouseMove(corner, {});
    editor.mouseDown(corner, {});
    editor.mouseUp(corner, {});
    EXPECT_TRUE(hand.type("600mm"));
    EXPECT_NEAR(distance(editor.camera().eye, who.camera.eye), 0, 5);
    // Every drag is one step.
    editor.undo();
    EXPECT_NEAR(length(editor.document.model().scenes[scene].camera.eye), 8000, 1e-3);
    EXPECT_TRUE(editor.isMatchingPhoto());
    EXPECT_TRUE(editor.camera().seesLike(editor.document.model().scenes[scene].camera));
    hand.press(Key::Enter);
    EXPECT_FALSE(editor.isMatchingPhoto());
    EXPECT_NE(editor.photoOf(editor.camera()), nullptr);
}

TEST(Photo, DraggingAnAxisChangesTheScale)
{
    Hand hand;
    Editor& editor = hand.editor;
    const std::size_t scene = addPhoto(editor);
    editor.matchPhoto(scene);
    const Projection seen = editor.projection();
    const Vec2 from = seen.toPixel({0, 0, 1500}).value(), to = seen.toPixel({0, 0, 3000}).value();
    editor.mouseMove(from, {});
    editor.mouseDown(from, {});
    editor.mouseMove(to, {});
    editor.mouseUp(to, {});
    EXPECT_NEAR(length(editor.camera().eye), 4000, 1e-3); // what was 1500 high is twice as large in the picture
    EXPECT_NEAR(length(hand.at({0, 0, 1500}) - to), 0, 1e-3);
}

TEST(Photo, EscapeTakesADragBackAndUndoTheWholePhoto)
{
    Hand hand;
    Editor& editor = hand.editor;
    const std::size_t scene = addPhoto(editor);
    editor.matchPhoto(scene);
    const PhotoMatch before = *editor.document.model().scenes[scene].photo;
    const Vec2 at = editor.projection().fromPhoto(before.green[0][1]);
    editor.mouseMove(at, {});
    editor.mouseDown(at, {});
    editor.mouseMove(at + Vec2{20, 30}, {});
    EXPECT_NE(*editor.document.model().scenes[scene].photo, before);
    hand.press(Key::Escape);
    EXPECT_EQ(*editor.document.model().scenes[scene].photo, before);
    EXPECT_TRUE(editor.isMatchingPhoto());
    editor.undo();
    EXPECT_TRUE(editor.document.model().scenes.empty());
    EXPECT_FALSE(editor.isMatchingPhoto());
}

TEST(Photo, WhereTheLinesMeetIsMoved)
{
    PhotoMatch m = Photographer().lines();
    const PhotoMatch before = m;
    const Vec2 red = m.vanishing(false).value(), green = m.vanishing(true).value();
    EXPECT_LT(red.x, green.x);
    m.moveVanishing(false, red + Vec2{-0.2, 0.1});
    EXPECT_NEAR(length(m.vanishing(false).value() - (red + Vec2{-0.2, 0.1})), 0, 1e-9);
    EXPECT_EQ(m.green, before.green);
    for (std::size_t i = 0; i < 2; ++i)
    {
        EXPECT_EQ(m.red[i][1], before.red[i][1]) << "the end at the corner stays";
        EXPECT_NEAR(length(m.red[i][0] - m.red[i][1]), length(before.red[i][0] - before.red[i][1]), 1e-9);
    }
    m.red = {PhotoMatch::Line{Vec2{0, 0}, Vec2{1, 0}}, PhotoMatch::Line{Vec2{0, 0.1}, Vec2{1, 0.1}}};
    EXPECT_FALSE(m.vanishing(false));
}

TEST(Photo, TheAxesAreTurnedAllTheWayAround)
{
    const PhotoMatch before = Photographer().lines();
    const Camera from = before.camera({}).value();
    PhotoMatch m = before;
    for (int i = 1; i <= 4; ++i)
    {
        const Vec3 was = m.camera({})->eye;
        m.turn(true);
        const Camera now = m.camera({}).value();
        EXPECT_NEAR(distance(now.eye, {was.y, -was.x, was.z}), 0, 1e-3) << i;
        EXPECT_NEAR(now.fieldOfView, from.fieldOfView, 1e-6);
    }
    EXPECT_EQ(m, before);
    m.turn(false);
    EXPECT_NEAR(distance(m.camera({})->eye, {-from.eye.y, from.eye.x, from.eye.z}), 0, 1e-3);
    m.turn(true);
    EXPECT_EQ(m, before);
}

TEST(Photo, TheHorizonIsDraggedAndAClickBesideThePhotoEndsIt)
{
    Hand hand;
    Editor& editor = hand.editor;
    const std::size_t scene = addPhoto(editor);
    editor.matchPhoto(scene, true);
    const auto now = [&] { return *editor.document.model().scenes[scene].photo; };
    const auto drag = [&](Vec2 a, Vec2 b) {
        editor.mouseMove(a, {});
        editor.mouseDown(a, {});
        editor.mouseMove((a + b) * 0.5, {});
        editor.mouseMove(b, {});
        editor.mouseUp(b, {});
    };
    const PhotoMatch before = now();
    const Vec2 red = before.vanishing(false).value(), green = before.vanishing(true).value();
    const auto pixel = [&](Vec2 place) { return editor.projection().fromPhoto(place); };
    drag(pixel({0.25, red.y}), pixel({0.4, red.y + 0.1}));
    EXPECT_NEAR(length(now().vanishing(false).value() - (red + Vec2{0, 0.1})), 0, 1e-6);
    EXPECT_NEAR(length(now().vanishing(true).value() - (green + Vec2{0, 0.1})), 0, 1e-6);
    editor.undo();
    EXPECT_EQ(now(), before);
    auto& tool = dynamic_cast<PhotoTool&>(editor.tool());
    tool.zoomVanishing();
    for (const Vec2 p : {pixel(red), pixel(green)})
        EXPECT_TRUE(p.x > 0 && p.x < editor.projection().width() && p.y > 0 && p.y < editor.projection().height());
    drag(pixel(green), pixel(green + Vec2{0.3, 0}));
    EXPECT_NEAR(length(now().vanishing(true).value() - (green + Vec2{0.3, 0})), 0, 1e-6);
    ASSERT_TRUE(editor.isMatchingPhoto());
    const Vec2 beside = pixel({0.9, 0.9});
    editor.mouseMove(beside, {});
    editor.mouseDown(beside, {});
    editor.mouseUp(beside, {});
    EXPECT_FALSE(editor.isMatchingPhoto());
    EXPECT_NE(now(), before);
}

TEST(Photo, GivingUp)
{
    Hand hand;
    Editor& editor = hand.editor;
    const Camera from = editor.camera();
    const std::size_t scene = addPhoto(editor);
    editor.matchPhoto(scene);
    const PhotoMatch before = *editor.document.model().scenes[scene].photo;
    dynamic_cast<PhotoTool&>(editor.tool()).turn(true);
    EXPECT_NE(*editor.document.model().scenes[scene].photo, before);
    dynamic_cast<PhotoTool&>(editor.tool()).giveUp();
    EXPECT_FALSE(editor.isMatchingPhoto());
    EXPECT_EQ(*editor.document.model().scenes[scene].photo, before) << "it was there already";
    editor.setCamera(from);
    editor.matchPhoto(scene, true);
    dynamic_cast<PhotoTool&>(editor.tool()).giveUp();
    EXPECT_TRUE(editor.document.model().scenes.empty()) << "it was new";
    EXPECT_TRUE(editor.camera().seesLike(from));
    EXPECT_FALSE(editor.isMatchingPhoto());
}

TEST(Photo, FacesGetWhatIsInFrontOfThem)
{
    Hand hand;
    Editor& editor = hand.editor;
    const std::size_t scene = addPhoto(editor);
    const Photographer who;
    commands::change(editor.document, "Match Photo", [&](Model& m) {
        m.scenes[scene].photo = who.lines();
        m.scenes[scene].camera = m.scenes[scene].photo->camera({}).value();
    });
    // The box of the photograph, with its near corner in the origin.
    commands::change(editor.document, "Box", [&](Model&) {
        Mesh& mesh = editor.document.mesh();
        const auto wall = [&](std::vector<Vec3> corners) { mesh.addFace({mesh.addVertex(corners[0]), mesh.addVertex(corners[1]), mesh.addVertex(corners[2]), mesh.addVertex(corners[3])}, {}, {}); };
        wall({{-2000, 0, 0}, {0, 0, 0}, {0, 0, 1000}, {-2000, 0, 1000}});
        wall({{0, 0, 0}, {0, 1500, 0}, {0, 1500, 1000}, {0, 0, 1000}});
        wall({{-2000, 1400, 0}, {-100, 1400, 0}, {-100, 1400, 300}, {-2000, 1400, 300}});
    });
    editor.setCamera(editor.document.model().scenes[scene].camera);
    editor.projectPhoto();
    int painted = 0;
    const Mesh& mesh = editor.document.activeContent().mesh;
    for (const Id f : mesh.faces.ids())
    {
        const Face& face = mesh.faces[f];
        const bool back = face.look.back != NONE;
        if (!back && face.look.front == NONE)
            continue;
        ++painted;
        const Placement placement = mesh.shownPlacement(face, back);
        const PlaneFrame frame(face.plane);
        for (const Vec3 p : mesh.points(face.outer))
        {
            const Vec2 seen = who.see(p), shown = placement.at(onPlane(frame, p));
            EXPECT_NEAR(shown.x, (seen.x + 0.625) * 1000, 1e-3);
            EXPECT_NEAR(shown.y, (seen.y + 0.5) * 1000, 1e-3);
        }
    }
    EXPECT_EQ(painted, 2); // the wall behind is hidden
    EXPECT_EQ(editor.document.model().materials.size(), 1U);
}

TEST(Photo, ItIsKeptInTheFile)
{
    Hand hand;
    Editor& editor = hand.editor;
    const std::size_t scene = addPhoto(editor);
    commands::purge(editor.document);
    commands::change(editor.document, "Turn", [&](Model& m) {
        m.scenes[scene].photo->turned = true;
        m.scenes[scene].camera = m.scenes[scene].photo->camera(m.axes).value();
    });
    editor.setCamera(editor.document.model().scenes[scene].camera);
    editor.zoom(0.7, {200, 300});
    const file::Contents back = file::read(file::write({editor.document.model(), editor.camera(), {}}));
    ASSERT_EQ(back.model.scenes.size(), 1U);
    EXPECT_EQ(back.model.scenes[0].photo, editor.document.model().scenes[scene].photo);
    EXPECT_EQ(back.model.textures.size(), 1U);
    EXPECT_EQ(back.camera, editor.camera());
    EXPECT_TRUE(back.camera.seesLike(back.model.scenes[0].camera));
}
