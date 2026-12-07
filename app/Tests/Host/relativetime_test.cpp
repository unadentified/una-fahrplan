// The relative-time ladder, which is what the Home screen prints for a talk that has not
// started. Pinned here because the failure it had was invisible from the code: raw minutes
// with no top rung read "in 28273 min" and nothing in a diff says that is wrong.

#include "TestHarness.hpp"

#include <string>

#include "RelativeTime.hpp"

using namespace fahrplan;

namespace {

std::string ahead(uint32_t m)
{
    char b[kRelativeTimeMax];
    formatAhead(b, sizeof b, m);
    return b;
}

std::string left(uint32_t m)
{
    char b[kRelativeTimeMax];
    formatLeft(b, sizeof b, m);
    return b;
}

}  // namespace

TEST(relativeTime, minutes_under_the_hour_rung)
{
    EXPECT_TRUE(ahead(0) == "in 0 min");
    EXPECT_TRUE(ahead(1) == "in 1 min");
    EXPECT_TRUE(ahead(45) == "in 45 min");
    EXPECT_TRUE(ahead(59) == "in 59 min");
}

TEST(relativeTime, hours_up_to_a_day)
{
    EXPECT_TRUE(ahead(60) == "in 1:00");
    EXPECT_TRUE(ahead(75) == "in 1:15");
    EXPECT_TRUE(ahead(100) == "in 1:40");
    EXPECT_TRUE(ahead(1439) == "in 23:59");
}

TEST(relativeTime, days_beyond_a_day)
{
    EXPECT_TRUE(ahead(1440) == "in 1 day");       // exactly 24 h, and singular
    EXPECT_TRUE(ahead(2160) == "in 2 days");
    EXPECT_TRUE(ahead(28273) == "in 20 days");    // the exact case the render showed
}

TEST(relativeTime, the_regression_itself)
{
    // The Home screen showed this before the ladder existed. Guard the specific shape,
    // not just the fix, so a future edit that drops the top rung fails here.
    const std::string s = ahead(28273);
    EXPECT_TRUE(s != "in 28273 min");
    EXPECT_TRUE(s.size() < 16);                   // fits the 160 px label at 16 px type
}

TEST(relativeTime, countdown_reads_the_same_ladder)
{
    EXPECT_TRUE(left(9) == "9 min left");
    EXPECT_TRUE(left(59) == "59 min left");
    EXPECT_TRUE(left(60) == "1:00 left");
    EXPECT_TRUE(left(100) == "1:40 left");
    EXPECT_TRUE(left(1440) == "1 day left");
    EXPECT_TRUE(left(2880) == "2 days left");
}
