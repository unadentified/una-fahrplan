/**
 ******************************************************************************
 * @file    RelativeTime.hpp
 * @brief   "in 3 days", "1:20 left" - a relative time a wearer can read.
 *
 * Pure logic, deliberately SDK-free: this is arithmetic that looks right and is not, so
 * it earns a host test that runs in milliseconds (app/Tests/Host/relativetime_test.cpp)
 * rather than only ever being seen through a 240 px round panel.
 ******************************************************************************
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace fahrplan
{

/// Longest string either function writes, including the terminator.
inline constexpr std::size_t kRelativeTimeMax = 24;

/**
 * @brief Write how far ahead @p minutes is, in the largest unit that stays honest.
 *
 * @return characters written, excluding the terminator.
 */
std::size_t formatAhead(char* dst, std::size_t cap, uint32_t minutes);

/// The same ladder, read as a countdown ("42 min left" / "1:20 left" / "3 days left").
std::size_t formatLeft(char* dst, std::size_t cap, uint32_t minutes);

}  // namespace fahrplan
