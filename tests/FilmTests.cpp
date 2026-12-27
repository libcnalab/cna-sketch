// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include "core/Camera.hpp"
#include "core/File.hpp"
#include "core/Film.hpp"
#include "core/Image.hpp"

using namespace sketch;

TEST(Film, FramesFollowTheTimesOfTheModel)
{
    Model model;
    model.sceneSeconds = 2;
    model.sceneDelay = 1;
    model.scenes.resize(4);
    EXPECT_TRUE(film::frames(Model{}, 10, true).empty());
    model.scenes[1].inAnimation = false;
    const auto once = film::frames(model, 10, false);
    // three scenes of a second, two ways whose last picture is the scene itself
    ASSERT_EQ(once.size(), 3U * 10 + 2U * 19);
    EXPECT_EQ(once.front(), (film::Frame{0, 1}));
    EXPECT_EQ(once[10], (film::Frame{2, 0.05}));
    EXPECT_EQ(once[29], (film::Frame{2, 1}));
    EXPECT_EQ(once.back(), (film::Frame{3, 1}));
    const auto again = film::frames(model, 10, true);
    ASSERT_EQ(again.size(), once.size() + 19);
    EXPECT_EQ(again.back(), (film::Frame{0, 0.95}));
    model.sceneSeconds = model.sceneDelay = 0;
    EXPECT_EQ(film::frames(model, 10, true).size(), 3U) << "each scene is seen at least once";
    model.scenes[2].inAnimation = model.scenes[3].inAnimation = false;
    EXPECT_TRUE(film::frames(model, 10, true).empty());
}

TEST(Film, AnAviHasItsPicturesWhereTheIndexSays)
{
    const auto path = std::filesystem::path(testing::TempDir()) / "sketch-film.avi";
    std::filesystem::remove(path);
    const auto number = [](const Bytes& b, std::size_t at) { return static_cast<std::size_t>(b.at(at)) | static_cast<std::size_t>(b.at(at + 1)) << 8U | static_cast<std::size_t>(b.at(at + 2)) << 16U | static_cast<std::size_t>(b.at(at + 3)) << 24U; };
    const auto name = [](const Bytes& b, std::size_t at) { return std::string(b.begin() + static_cast<std::ptrdiff_t>(at), b.begin() + static_cast<std::ptrdiff_t>(at) + 4); };
    {
        film::Avi given(path, 32, 16, 25);
        given.add(Bytes(3, 1));
    }
    EXPECT_FALSE(std::filesystem::exists(path)) << "it was given up";
    EXPECT_FALSE(std::filesystem::exists(path.string() + ".saving"));

    std::vector<Bytes> pictures;
    film::Avi avi(path, 32, 16, 25);
    for (int i = 0; i < 5; ++i)
    {
        Image image{32, 16, std::vector<std::uint8_t>(32UL * 16 * 4, static_cast<std::uint8_t>(40 * i))};
        pictures.push_back(encodeJpeg(image, 90));
        avi.add(pictures.back());
    }
    avi.finish();
    const Bytes file = file::readBytes(path);
    std::filesystem::remove(path);
    EXPECT_EQ(name(file, 0), "RIFF");
    EXPECT_EQ(number(file, 4), file.size() - 8);
    EXPECT_EQ(number(file, 32), 40000U) << "microseconds for a picture";
    EXPECT_EQ(number(file, 48), 5U);
    const std::size_t list = 12 + 8 + number(file, 16);
    ASSERT_EQ(name(file, list), "LIST");
    const std::size_t movi = list + 8;
    ASSERT_EQ(name(file, movi), "movi");
    const std::size_t index = movi + number(file, list + 4);
    ASSERT_EQ(name(file, index), "idx1");
    ASSERT_EQ(number(file, index + 4), 16U * 5);
    for (std::size_t i = 0; i < 5; ++i)
    {
        const std::size_t entry = index + 8 + 16 * i, at = movi + number(file, entry + 8);
        EXPECT_EQ(name(file, at), "00dc");
        ASSERT_EQ(number(file, at + 4), pictures[i].size());
        const Bytes one(file.begin() + static_cast<std::ptrdiff_t>(at) + 8, file.begin() + static_cast<std::ptrdiff_t>(at + 8 + pictures[i].size()));
        const auto seen = decodeImage(one);
        ASSERT_TRUE(seen);
        EXPECT_EQ(seen->width, 32);
        EXPECT_NEAR(seen->rgba[0], 40 * static_cast<int>(i), 2);
    }
}

TEST(Camera, TheHorizonStaysLevelOnTheWay)
{
    Camera a, b, top;
    a.eye = {-5000, -8000, 5000};
    b.eye = {6000, 4000, 300};
    b.target = {500, 0, 800};
    top.eye = {0, 0, 9000};
    top.up = Y_AXIS;
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}, std::pair{a, top}, std::pair{top, b}})
        for (int i = 0; i <= 20; ++i)
        {
            const Camera now = between(from, to, i / 20.0);
            EXPECT_NEAR(now.right().z, 0, 1e-6);
            EXPECT_GT(now.upward().z, -1e-6);
        }
    // It comes to where it goes without a jump, the shorter way around.
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{a, top}, std::pair{top, b}})
    {
        const Camera first = between(from, to, 1e-6), last = between(from, to, 1 - 1e-6);
        EXPECT_LT(distance(first.eye, from.eye), 1);
        EXPECT_LT(distance(last.eye, to.eye), 1);
        EXPECT_LT(distance(first.right(), from.right()), 1e-3);
        EXPECT_LT(distance(last.right(), to.right()), 1e-3);
        EXPECT_GE(dot(between(from, to, 0.5).right(), from.right()), 0);
    }
    // One that is tilted already is turned as a whole.
    a.up = normalized(Vec3{0.3, 0, 1});
    EXPECT_LT(distance(between(a, b, 1 - 1e-6).upward(), b.upward()), 1e-3);
}
