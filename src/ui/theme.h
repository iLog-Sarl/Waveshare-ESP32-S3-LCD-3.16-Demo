// Thème graphique : couleurs, polices, styles communs.
#pragma once

#include <lvgl.h>

namespace ui {

// Écran logique en paysage
constexpr int32_t kScreenW = 820;
constexpr int32_t kScreenH = 320;
constexpr int32_t kHeaderH = 40;
constexpr int32_t kBodyH = kScreenH - kHeaderH;

namespace color {
inline lv_color_t bg() { return lv_color_hex(0x0B1120); }
inline lv_color_t bg2() { return lv_color_hex(0x111827); }
inline lv_color_t panel() { return lv_color_hex(0x1E293B); }
inline lv_color_t border() { return lv_color_hex(0x334155); }
inline lv_color_t text() { return lv_color_hex(0xF8FAFC); }
inline lv_color_t muted() { return lv_color_hex(0x94A3B8); }
inline lv_color_t accent() { return lv_color_hex(0x38BDF8); }
inline lv_color_t good() { return lv_color_hex(0x4ADE80); }
inline lv_color_t warn() { return lv_color_hex(0xFBBF24); }
inline lv_color_t bad() { return lv_color_hex(0xF87171); }
inline lv_color_t axis_x() { return lv_color_hex(0xF87171); }
inline lv_color_t axis_y() { return lv_color_hex(0x4ADE80); }
inline lv_color_t axis_z() { return lv_color_hex(0x60A5FA); }
}  // namespace color

// Polices TrueType rendues par TinyTTF (Montserrat, accents compris),
// avec repli sur les polices intégrées pour les symboles LV_SYMBOL_*.
struct Fonts {
    const lv_font_t *s14;
    const lv_font_t *s18;
    const lv_font_t *s24;
    const lv_font_t *s36;
    const lv_font_t *s96;
};

void theme_init();
const Fonts &fonts();

// Conteneur sans style ni défilement
lv_obj_t *make_box(lv_obj_t *parent);
// Panneau arrondi semi-transparent
lv_obj_t *make_panel(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h);
lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text = "");

}  // namespace ui
