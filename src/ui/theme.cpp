#include "theme.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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

// Sans crénage : TinyTTF ne le met pas en cache et relit les tables de la police
// (en flash) pour chaque paire de lettres, à chaque dessin. Or la flash partage
// le bus de la PSRAM que l'écran lit en continu : mesuré, la page Wi-Fi passait
// de 58–68 % à 18 % du cœur 1 sans crénage, et les changements de page de
// ~280 à ~200 ms.
// Caches assez grands pour garder tous les glyphes de l'interface : un glyphe
// absent est tracé par stb_truetype (lectures flash), ce qui faisait décaler
// l'image à la première visite d'un tableau (voir ui_init, préchauffage).
const lv_font_t *make_font(int32_t px, size_t cache_glyphs, const lv_font_t *symbols) {
    lv_font_t *f = lv_tiny_ttf_create_data_ex(font_montserrat_ttf, font_montserrat_ttf_size, px,
                                              LV_FONT_KERNING_NONE, cache_glyphs);
    if (!f) return symbols;  // repli : police intégrée (sans accents)
    s_ttf_glyph_dsc = f->get_glyph_dsc;
    f->get_glyph_dsc = glyph_dsc_skip_symbols;
    f->fallback = symbols;
    return f;
}

}  // namespace

void theme_init() {
    s_fonts.s14 = make_font(14, 256, &lv_font_montserrat_14);
    s_fonts.s18 = make_font(18, 256, &lv_font_montserrat_16);
    s_fonts.s24 = make_font(24, 256, &lv_font_montserrat_24);
    s_fonts.s36 = make_font(36, 128, &lv_font_montserrat_28);
    s_fonts.s96 = make_font(96, 32, &lv_font_montserrat_28);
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

void label_set(lv_obj_t *label, const char *text) {
    const char *cur = lv_label_get_text(label);
    if (cur && strcmp(cur, text) == 0) return;
    lv_label_set_text(label, text);
}

void label_printf(lv_obj_t *label, const char *fmt, ...) {
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    label_set(label, buf);
}

lv_obj_t *make_fixed_text(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, const char *pattern) {
    int32_t digit_w = 0;
    for (char c = '0'; c <= '9'; ++c) {
        const char s[2] = {c, '\0'};
        lv_point_t sz;
        lv_text_get_size(&sz, s, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        digit_w = LV_MAX(digit_w, sz.x);
    }
    lv_obj_t *box = make_box(parent);
    int32_t x = 0;
    for (const char *p = pattern; *p; ++p) {
        const char s[2] = {*p, '\0'};
        int32_t w = digit_w;  // case de chiffre (ou de « - » en attendant l'heure)
        if (*p != '-' && (*p < '0' || *p > '9')) {
            lv_point_t sz;
            lv_text_get_size(&sz, s, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            w = sz.x;  // séparateur : sa propre largeur
        }
        lv_obj_t *l = make_label(box, font, col, s);
        lv_obj_set_pos(l, x, 0);
        lv_obj_set_width(l, w);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        x += w;
    }
    lv_obj_set_size(box, x, lv_font_get_line_height(font));
    return box;
}

void fixed_text_set(lv_obj_t *box, const char *text) {
    const uint32_t n = lv_obj_get_child_count(box);
    for (uint32_t i = 0; i < n && text[i]; ++i) {
        const char s[2] = {text[i], '\0'};
        label_set(lv_obj_get_child(box, static_cast<int32_t>(i)), s);
    }
}

lv_obj_t *make_progress(lv_obj_t *parent, int32_t x, int32_t y, int32_t w) {
    lv_obj_t *track = make_box(parent);
    lv_obj_set_pos(track, x, y);
    lv_obj_set_size(track, w, 3);
    lv_obj_set_style_bg_color(track, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_10, 0);
    lv_obj_set_style_radius(track, 2, 0);
    lv_obj_t *fill = make_box(track);
    lv_obj_set_size(fill, 0, 3);
    lv_obj_set_style_bg_color(fill, color::accent(), 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(fill, 2, 0);
    return fill;
}

void progress_run(lv_obj_t *fill, uint32_t ms, lv_anim_completed_cb_t done, void *user) {
    // Largeur de la piste lue dans son style : valable avant tout calcul de mise en page
    const int32_t full = lv_obj_get_style_width(lv_obj_get_parent(fill), LV_PART_MAIN);
    lv_anim_delete(fill, nullptr);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, fill);
    lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_width(static_cast<lv_obj_t *>(o), v); });
    lv_anim_set_values(&a, 0, full);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_user_data(&a, user);
    if (done) lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

void progress_stop(lv_obj_t *fill) { lv_anim_delete(fill, nullptr); }

void progress_reset(lv_obj_t *fill) {
    lv_anim_delete(fill, nullptr);
    lv_obj_set_width(fill, 0);
}

}  // namespace ui
