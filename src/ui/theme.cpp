#include "theme.h"

extern "C" {
extern const uint8_t font_montserrat_ttf[];
extern const size_t font_montserrat_ttf_size;
}

namespace ui {
namespace {

Fonts s_fonts = {};

using GlyphDscFn = bool (*)(const lv_font_t *, lv_font_glyph_dsc_t *, uint32_t, uint32_t);
GlyphDscFn s_ttf_glyph_dsc = nullptr;

// Les symboles LVGL (LV_SYMBOL_*, zone privée U+F000–U+F8FF) ne sont pas dans
// Montserrat : on passe directement à la police de repli, sans la recherche
// TinyTTF qui échouerait en journalisant « cache not allocated ».
bool glyph_dsc_skip_symbols(const lv_font_t *font, lv_font_glyph_dsc_t *dsc, uint32_t letter, uint32_t next) {
    if (letter >= 0xF000 && letter <= 0xF8FF) return false;
    return s_ttf_glyph_dsc(font, dsc, letter, next);
}

const lv_font_t *make_font(int32_t px, size_t cache_glyphs, const lv_font_t *symbols) {
    lv_font_t *f = lv_tiny_ttf_create_data_ex(font_montserrat_ttf, font_montserrat_ttf_size, px,
                                              LV_FONT_KERNING_NORMAL, cache_glyphs);
    if (!f) return symbols;  // repli : police intégrée (sans accents)
    s_ttf_glyph_dsc = f->get_glyph_dsc;
    f->get_glyph_dsc = glyph_dsc_skip_symbols;
    f->fallback = symbols;
    return f;
}

}  // namespace

void theme_init() {
    s_fonts.s14 = make_font(14, 160, &lv_font_montserrat_14);
    s_fonts.s18 = make_font(18, 160, &lv_font_montserrat_16);
    s_fonts.s24 = make_font(24, 128, &lv_font_montserrat_24);
    s_fonts.s36 = make_font(36, 96, &lv_font_montserrat_28);
    s_fonts.s96 = make_font(96, 24, &lv_font_montserrat_28);
}

const Fonts &fonts() { return s_fonts; }

lv_obj_t *make_box(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    return o;
}

lv_obj_t *make_panel(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h) {
    lv_obj_t *p = make_box(parent);
    lv_obj_set_pos(p, x, y);
    lv_obj_set_size(p, w, h);
    lv_obj_set_style_bg_color(p, color::panel(), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_70, 0);
    lv_obj_set_style_radius(p, 16, 0);
    lv_obj_set_style_border_color(p, color::border(), 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_pad_all(p, 12, 0);
    return p;
}

lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, const char *text) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, col, 0);
    lv_label_set_text(l, text);
    return l;
}

}  // namespace ui
