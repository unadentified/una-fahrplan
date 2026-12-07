#include "gui/TextFit.hpp"

#include <cstdio>
#include <cstring>

namespace gui
{

void TextFit::init(lv_obj_t* parent, const lv_font_t* font)
{
    mProbe = lv_label_create(parent);
    // Transparent, NOT hidden: a hidden object is skipped by LVGL's layout pass, so
    // its self-width would never be recomputed and every measurement after the first
    // would be stale - which would show up as text that fits one title and not the
    // next for no visible reason.
    lv_obj_set_style_opa(mProbe, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_pad_all(mProbe, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(mProbe, 0, LV_PART_MAIN);
    // CLIP rather than WRAP: a wrapped label's self-width is constrained by its own
    // box, which is exactly the measurement we are trying to avoid depending on.
    lv_label_set_long_mode(mProbe, LV_LABEL_LONG_MODE_CLIP);
    setFont(font);
}

void TextFit::setFont(const lv_font_t* font)
{
    mFont = font;
    if (mProbe != nullptr && font != nullptr) {
        lv_obj_set_style_text_font(mProbe, font, LV_PART_MAIN);
    }
}

int32_t TextFit::widthOf(const char* s)
{
    if (mProbe == nullptr) {
        return 0;
    }
    lv_label_set_text(mProbe, (s != nullptr) ? s : "");
    return lv_obj_get_self_width(mProbe);
}

std::size_t TextFit::fit(char* buf, std::size_t cap, const char* src, int32_t maxWidth)
{
    if (cap == 0) {
        return 0;
    }
    if (src == nullptr) {
        buf[0] = '\0';
        return 0;
    }

    // Fast path: the common case is a title that already fits, and measuring once
    // beats measuring forty times on every redraw.
    if (widthOf(src) <= maxWidth) {
        std::snprintf(buf, cap, "%s", src);
        return std::strlen(buf);
    }

    // Walk the length down until it fits. Linear rather than binary because a title
    // is a few dozen characters and the loop exits on the first fit; the arithmetic
    // of a binary search is not worth the extra cases here.
    std::size_t n = std::strlen(src);
    while (n > 0) {
        std::snprintf(buf, cap, "%.*s...", static_cast<int>(n), src);
        if (widthOf(buf) <= maxWidth) {
            break;
        }
        --n;
    }

    if (n == 0) {
        // Not even one character plus the dots fits; showing dots alone is noise.
        buf[0] = '\0';
    }
    return std::strlen(buf);
}

}  // namespace gui
