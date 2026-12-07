/**
 ******************************************************************************
 * @file    Assets.hpp
 * @brief   Declarations of the generated fonts and images under assets/.
 *
 * The definitions are generated from assets/assets.json by
 * Utilities/Scripts/lvgl_assets/lvgl_assets.py (fonts) and by LVGL's own
 * LVGLImage.py (images) - see assets/mascots/README.md for the latter.
 *
 * The faces are the OFFICIAL 40C3 ones, per the congress style guide
 * (events.ccc.de/congress/2026/infos/styleguide, CC0 1.0):
 *
 *   Jersey 10  - headings. A pixel face drawn on a 10px grid, so it wants
 *                multiples of 10 to stay crisp. Retro, which is the point.
 *   Hack       - subheadings and body. A monospace family, which the guide
 *                picked partly because it covers syntax highlighting and
 *                "works well in terminals without patching" - and reads
 *                cleanly at the small sizes a watch needs.
 ****************************************************************************** */

#ifndef ASSETS_HPP
#define ASSETS_HPP

#include "lvgl.h"

// The generated definitions are C, so the names must not be mangled. GCC
// leaves global variables unmangled anyway; MSVC (the PC simulator) does not.
#ifdef __cplusplus
extern "C" {
#endif

LV_FONT_DECLARE(jersey10_40);      // the screen's heading
LV_FONT_DECLARE(jersey10_24);      // a smaller heading / badge
LV_FONT_DECLARE(hack_bold_20);     // a subheading
LV_FONT_DECLARE(hack_regular_16);  // body
LV_FONT_DECLARE(hack_bold_16);     // body, emphasised
LV_FONT_DECLARE(hack_italic_14);   // a hint line: the time under a title
LV_FONT_DECLARE(poppins_medium_18); // remaining from the pre-40C3 look

// The guide's "Citizens": the boot screen's mascot. Stored as an A8 mask
// (alpha only) and tinted at draw time - bip is one colour, so the colour
// comes from Palette rather than from the image. See assets/mascots/README.md.
LV_IMAGE_DECLARE(img_mascot_bip);

// The About screen's support link: the same A8-mask arrangement as the mascot
// (alpha only, tinted at draw time), because a QR is two colours by definition -
// white where the mask is opaque, the screen's black showing through where it is
// not. The payload is the owner's URL; see assets/support/README.md.
LV_IMAGE_DECLARE(img_support_qr);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // ASSETS_HPP
