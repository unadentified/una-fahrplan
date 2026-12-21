// The hold-to-save timing, driven by an injected clock. The screen owns the LVGL timer
// and the widgets; this proves the rule those widgets follow: 3 s maturity fires once,
// an early release reports "not fired" so SELECT still opens the talk, and progress is
// linear in real elapsed time rather than in frame count.

#include "HoldTiming.hpp"
#include "TestHarness.hpp"

using fahrplan::TimedHold;

TEST(holdtiming, fires_exactly_once_at_the_duration) {
    TimedHold h;
    h.start(1000, 3000);
    EXPECT_TRUE(h.started());
    EXPECT_TRUE(!h.fired());
    EXPECT_TRUE(!h.tick(1000));
    EXPECT_TRUE(!h.tick(3999));
    EXPECT_TRUE(!h.fired());
    EXPECT_TRUE(h.tick(4000));
    EXPECT_TRUE(h.fired());
    EXPECT_TRUE(!h.tick(4001));   // one action per gesture
    EXPECT_TRUE(!h.tick(9000));
}

TEST(holdtiming, an_early_release_reports_not_fired_and_cancels) {
    TimedHold h;
    h.start(5000, 3000);
    EXPECT_TRUE(!h.tick(6500));
    EXPECT_TRUE(!h.release());
    EXPECT_TRUE(!h.started());
    EXPECT_TRUE(!h.tick(9000));   // a cancelled hold cannot mature later
}

TEST(holdtiming, a_release_after_maturity_reports_fired) {
    TimedHold h;
    h.start(0, 3000);
    EXPECT_TRUE(h.tick(3000));
    EXPECT_TRUE(h.release());
    EXPECT_TRUE(!h.started());
    EXPECT_TRUE(!h.fired());
}

TEST(holdtiming, progress_is_linear_in_elapsed_time) {
    TimedHold h;
    h.start(10000, 3000);
    EXPECT_EQ(h.progressDegrees(10000), 0);
    EXPECT_EQ(h.progressDegrees(10750), 90);
    EXPECT_EQ(h.progressDegrees(11500), 180);
    EXPECT_EQ(h.progressDegrees(12250), 270);
    EXPECT_EQ(h.progressDegrees(13000), 360);
    EXPECT_EQ(h.progressDegrees(15000), 360);
}

TEST(holdtiming, progress_does_not_divide_by_zero_or_lead_the_clock) {
    EXPECT_EQ(TimedHold::progressDegreesAt(100, 0), 0);
    // 1 ms into 3 s is below one degree at the floor, and the ring stays empty at 0 ms.
    EXPECT_EQ(TimedHold::progressDegreesAt(0, 3000), 0);
    EXPECT_EQ(TimedHold::progressDegreesAt(1, 3000), 0);
    EXPECT_EQ(TimedHold::progressDegreesAt(2999, 3000), 359);
    EXPECT_EQ(TimedHold::progressDegreesAt(3000, 3000), 360);
}

TEST(holdtiming, elapsed_survives_tick_wrap) {
    TimedHold h;
    h.start(0xFFFFFF00u, 1000);
    EXPECT_TRUE(!h.tick(0x000000FFu));   // wrapped, 255 + 256 = 511 ms held
    EXPECT_TRUE(h.tick(0x000002E8u));    // 744 + 256 = 1000 ms held
}
