/**
 ******************************************************************************
 * @file    TextFit.hpp
 * @brief   Truncate text to a pixel width, measured with the font itself.
 *
 * Counting characters does not work on this display, and the failure is not subtle:
 * a 26-character limit at SemiBold 30 overflows a 200 px box, and LVGL then clips
 * mid-glyph - an 'm' cut in half reads as an 'n', so a correct title looks like a
 * typo and the next person hunts for a spelling bug that does not exist. Only the
 * font knows how wide its glyphs are, so the font is what gets asked.
 *
 * The measurement uses a transparent probe label and lv_obj_get_self_width(), which
 * reports the width of the virtually drawn content. LVGL's own text-width function
 * lives in a private header (misc/lv_text_private.h) and is not safe to depend on.
 ******************************************************************************
 */

#ifndef GUI_TEXT_FIT_HPP
#define GUI_TEXT_FIT_HPP

#include <cstddef>

#include "lvgl.h"

namespace gui
{

class TextFit
{
public:
    /// Create the probe. @p parent must outlive this object.
    void init(lv_obj_t* parent, const lv_font_t* font);
    void setFont(const lv_font_t* font);

    /**
     * @brief Write the longest prefix of @p src that fits @p maxWidth px.
     *
     * Appends "..." when it had to cut, and always NUL-terminates. Returns the
     * resulting length, so a caller can skip work when nothing was cut.
     */
    std::size_t fit(char* buf, std::size_t cap, const char* src, int32_t maxWidth);

    /// Width of @p s in pixels at the current font.
    int32_t widthOf(const char* s);

private:
    lv_obj_t*        mProbe = nullptr;
    const lv_font_t* mFont  = nullptr;
};

}  // namespace gui

#endif // GUI_TEXT_FIT_HPP
