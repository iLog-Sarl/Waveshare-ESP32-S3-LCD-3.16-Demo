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

// Change le texte d'un label seulement s'il diffère. LVGL redessine un label
// réécrit à l'identique, et le rendu TrueType sollicite la flash et la PSRAM,
// que l'écran lit en continu : les rafraîchissements à la seconde passent par ici.
void label_set(lv_obj_t *label, const char *text);
void label_printf(lv_obj_t *label, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

// Texte à chiffres de largeur fixe (heure) : un label par caractère, chaque
// chiffre centré dans une case de la largeur du plus large, pour que le texte
// ne bouge pas quand les chiffres changent. `pattern` donne la longueur et les
// séparateurs, ex. "--:--:--". Seules les cases modifiées sont redessinées.
lv_obj_t *make_fixed_text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *pattern);
void fixed_text_set(lv_obj_t *box, const char *text);

// Barre de temps restant (3 px de haut, w de large) : piste discrète, remplissage
// bleu. Retourne le remplissage, à animer avec progress_run().
lv_obj_t *make_progress(lv_obj_t *parent, int32_t x, int32_t y, int32_t w);
// Remplit la barre de 0 à 100 % en `ms`. `done` (facultatif) est appelé à la
// fin, `user` en donnée de l'animation ; pas s'il y a eu progress_stop() avant.
void progress_run(lv_obj_t *fill, uint32_t ms, lv_anim_completed_cb_t done = nullptr, void *user = nullptr);
void progress_stop(lv_obj_t *fill);
// Arrête et vide la barre (affichage figé)
void progress_reset(lv_obj_t *fill);

}  // namespace ui
