#include "RelativeTime.hpp"

#include <cstdio>

namespace fahrplan
{
namespace
{

/// One ladder, so the two directions cannot drift apart.
///
/// WHY A LADDER AT ALL: the app is opened DAYS before a conference, not minutes before a
/// talk. The Home screen printed the next talk's start as raw minutes, so a programme
/// three weeks out read "in 28273 min" - a five-digit number that is unreadable, wider
/// than the label it sits in, and tells the wearer less than "in 20 days". The app already
/// scaled a talk IN PROGRESS at 100 minutes ("H:MM left"), so the ladder was half there;
/// only the top rung was missing.
///
/// Rungs: under an hour is minutes, under a day is hours and minutes, beyond that is days
/// rounded to the nearest. Minutes and hours are exact; a conference programme is not a
/// stopwatch, and "in 20 days" is the honest reading of three weeks.
std::size_t span(char* dst, std::size_t cap, uint32_t minutes, const char* prefix,
                 const char* suffix)
{
    if (minutes < 60) {
        return static_cast<std::size_t>(std::snprintf(
            dst, cap, "%s%u min%s", prefix, static_cast<unsigned>(minutes), suffix));
    }

    if (minutes < 1440) {
        return static_cast<std::size_t>(std::snprintf(
            dst, cap, "%s%u:%02u%s", prefix, static_cast<unsigned>(minutes / 60),
            static_cast<unsigned>(minutes % 60), suffix));
    }

    // Rounded to the nearest day, and never 0: 23 hours is already "1 day" by the rung
    // above, so the first value this can produce is 1.
    const unsigned days = static_cast<unsigned>((minutes + 720u) / 1440u);
    return static_cast<std::size_t>(std::snprintf(
        dst, cap, "%s%u day%s%s", prefix, days, (days == 1) ? "" : "s", suffix));
}

}  // namespace

std::size_t formatAhead(char* dst, std::size_t cap, uint32_t minutes)
{
    return span(dst, cap, minutes, "in ", "");
}

std::size_t formatLeft(char* dst, std::size_t cap, uint32_t minutes)
{
    return span(dst, cap, minutes, "", " left");
}

}  // namespace fahrplan
