// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include "core/Sun.hpp"

using namespace sketch;

namespace
{
    Shadows prague(int month, int day, int hour, int minute)
    {
        Shadows shadows;
        shadows.latitude = 50.08;
        shadows.longitude = 14.43;
        shadows.zone = 1;
        shadows.month = month;
        shadows.day = day;
        shadows.minute = hour * 60 + minute;
        return shadows;
    }
    double degrees(double radians) { return radians * 180 / 3.14159265358979; }
}

TEST(Sun, StandsHighInTheSouthAtNoonInSummer)
{
    const Vec3 sun = sunDirection(prague(6, 21, 12, 4));
    EXPECT_NEAR(length(sun), 1, 1e-9);
    EXPECT_NEAR(degrees(std::asin(sun.z)), 63.4, 0.5);
    EXPECT_LT(sun.y, 0);
    EXPECT_NEAR(sun.x, 0, 0.02);
}

TEST(Sun, ComesFromTheEast)
{
    EXPECT_GT(sunDirection(prague(3, 20, 8, 0)).x, 0.5);
    EXPECT_LT(sunDirection(prague(3, 20, 16, 0)).x, -0.5);
    EXPECT_LT(sunDirection(prague(3, 20, 1, 0)).z, 0);
}

TEST(Sun, TurnsWithNorth)
{
    Shadows shadows = prague(6, 21, 12, 4);
    shadows.north = 90; // north is where the red axis points, so the sun at noon is on the other side
    EXPECT_LT(sunDirection(shadows).x, -0.3);
    EXPECT_NEAR(sunDirection(shadows).y, 0, 0.02);
}

TEST(Sun, RisesAndSets)
{
    const auto summer = sunriseAndSunset(prague(6, 21, 0, 0)), winter = sunriseAndSunset(prague(12, 21, 0, 0));
    ASSERT_TRUE(summer && winter);
    EXPECT_NEAR(summer->first, 3 * 60 + 52, 6);
    EXPECT_NEAR(summer->second, 20 * 60 + 16, 6);
    EXPECT_NEAR(winter->first, 7 * 60 + 59, 6);
    EXPECT_NEAR(winter->second, 16 * 60 + 1, 6);
    Shadows north = prague(6, 21, 0, 0);
    north.latitude = 75;
    EXPECT_FALSE(sunriseAndSunset(north)) << "the sun stays above the horizon";
}

TEST(Sun, TimesAndDaysAreRead)
{
    EXPECT_EQ(formatClock(13 * 60 + 5), "13:05");
    for (const char* text : {"13:30", "1:30 pm", "1.30PM", "1330"})
        EXPECT_EQ(parseClock(text), 13 * 60 + 30) << text;
    EXPECT_EQ(parseClock("12:15 am"), 15);
    EXPECT_EQ(parseClock("7"), 7 * 60);
    for (const char* text : {"", "25:00", "12:60", "13 pm", "noon", "1:2:3"})
        EXPECT_FALSE(parseClock(text)) << text;
    EXPECT_EQ(formatDay(11, 8), "Nov 8");
    for (const char* text : {"Nov 8", "8 november", "11/8", "8. 11."})
        EXPECT_EQ(parseDay(text), (std::pair{11, 8})) << text;
    for (const char* text : {"", "Feb 30", "13/1", "Foo 3", "8"})
        EXPECT_FALSE(parseDay(text)) << text;
}
