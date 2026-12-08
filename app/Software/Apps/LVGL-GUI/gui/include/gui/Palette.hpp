/**
 ******************************************************************************
 * @file    Palette.hpp
 * @brief   The official 40C3 colours, quantised to what this panel can show.
 *
 * Source: the 40C3 style guide, events.ccc.de/congress/2026/infos/styleguide
 * (CC0 1.0, so it is free to use). The guide is explicit that the three key
 * colours this year are [0, A, B], and that its signature combination is
 * "Tricolore": A + B + one colour of your choice. The screens here follow that.
 *
 * WHY THE VALUES ARE NOT THE GUIDE'S HEX CODES
 * The panel is ABGR2222: two bits per channel, four levels per channel, 64
 * colours total. The SDK expresses that as channels at multiples of 0x40 -
 * 0x00, 0x40, 0x80, 0xC0 - which are exactly the four levels, so a value written
 * this way is shown as intended rather than being rounded on the way out.
 *
 * Every value below is the guide's colour snapped to its nearest level, with the
 * original in the comment so the mapping stays checkable.
 *
 * The snap is NOT lossless, and it is worth knowing which collisions happen:
 * periwinkle (#999FCD), lilac (#B78FBF) and dusty rose (#B69D93) all become the
 * same grey; pink (#EB5D9D) and rose (#EB6F83) both become one pink; orange
 * (#F28931) and amber (#FAB93E) both become one orange. That is why nine colours
 * appear here and not the guide's fourteen: the rest are unreachable on this
 * hardware, and listing them would suggest a distinction the panel cannot draw.
 ****************************************************************************** */

#ifndef PALETTE_HPP
#define PALETTE_HPP

#include <cstdint>

namespace Palette {

// --- The three key colours: [0, A, B] ---

/// 0, primary green. Guide: #75B54B. Snapped to (1,2,1).
inline constexpr uint32_t kPrimary = 0x408040;
/// A, neutral. Guide: #DFEED5. Snaps to (3,3,3) - the panel's brightest, and the
/// most legible thing on it. The guide's "less is more" and the hardware agree.
inline constexpr uint32_t kNeutral = 0xC0C0C0;
/// B, dark. Guide: #031202. Snaps to black, which is the panel's background.
inline constexpr uint32_t kDark = 0x000000;

// --- The subcolours that survive the panel ---

/// 1, teal. Guide: #13AEA3. Snapped to (0,2,2).
inline constexpr uint32_t kTeal = 0x008080;
/// 4 and 5 - pink and rose, indistinguishable here. Guide: #EB5D9D / #EB6F83.
inline constexpr uint32_t kPink = 0xC04080;
/// 6 and 7 - orange and amber, indistinguishable here. Guide: #F28931 / #FAB93E.
inline constexpr uint32_t kOrange = 0xC08040;
/// 8, sage. Guide: #7EAE83. Snapped to (2,2,1).
inline constexpr uint32_t kSage = 0x808040;
/// 2, 3 and 10 - periwinkle, lilac and dusty rose all land on this grey.
inline constexpr uint32_t kMuted = 0x808080;
/// 9 and 11 - dark green and warm brown, indistinguishable here.
inline constexpr uint32_t kShadow = 0x404040;

// --- Roles, so the screens say what a colour is FOR ---
//
// The guide's rule is "less is more": highlight what matters and leave the rest
// alone. Naming roles rather than hues is how that survives a palette change -
// and how a reader tells a decision from a hardcoded value.

/// The one thing the eye should land on.
///
/// Neutral, not the guide's primary green - and that is a Tricolore decision, not a
/// palette one. The guide's signature is A (neutral) + B (dark) + ONE colour of your
/// choice. With green here the screens carried two accents at once - green for state,
/// teal for "now" - and four of the six reviewed screens showed both. Teal survives
/// because it is the one carrying structure (the selection band, the "now" pill), and
/// because green's hue sits closer to the SDK's orange button arcs, which the app cannot
/// restyle: Buttons::set takes an enum, not a colour.
///
/// This also gets the guide's own de-emphasis device for free - a pill inverts rather
/// than greys, black type on a light fill.
inline constexpr uint32_t kHighlight = kNeutral;
/// Content rather than chrome.
inline constexpr uint32_t kText = kNeutral;
/// Secondary text: readable, but not competing.
inline constexpr uint32_t kTextDim = kMuted;
/// A thing that is happening right now. Teal, the guide's first subcolour.
inline constexpr uint32_t kNow = kTeal;
/// Warnings and failures.
inline constexpr uint32_t kAlert = kOrange;
/// Surfaces that recede: card fills, bar tracks.
inline constexpr uint32_t kSurface = kShadow;

}  // namespace Palette

#endif // PALETTE_HPP
