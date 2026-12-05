#include "ui.h"

#include <Arduino.h>
#include <time.h>

#include <WsLcd316Display.h>
#include "input/button_reader.h"
#include "net/network.h"
#include "theme.h"

namespace ui {
namespace {

constexpr int kScreenCount = 3;
constexpr uint32_t kScreenAnimMs = 450;
// Sans action sur le bouton pendant ce délai, le tableau suivant s'affiche
constexpr uint32_t kIdleNextScreenMs = 30 * 1000;

Screen *s_screens[kScreenCount] = {};
int s_current = 0;
lv_obj_t *s_toast = nullptr;
uint32_t s_last_activity_ms = 0;  // dernière action sur le bouton ou dernier changement de tableau
bool s_paused = false;            // appui long : affichage figé, plus de changement automatique
// Trait jaune vertical au bord droit : sa hauteur est le temps restant avant le
// tableau suivant
lv_obj_t *s_idle_line = nullptr;
int32_t s_idle_line_h = -1;

void style_screen(lv_obj_t *scr) {
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, color::bg(), 0);
    lv_obj_set_style_bg_grad_color(scr, color::bg2(), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
}

void set_dots(Screen *s, int active, bool animate) {
    for (int i = 0; i < kScreenCount; ++i) {
        const int32_t w = i == active ? 26 : 8;
        lv_obj_set_style_bg_color(s->dots[i], i == active ? color::accent() : color::border(), 0);
        if (animate) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, s->dots[i]);
            lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_width(static_cast<lv_obj_t *>(o), v); });
            lv_anim_set_values(&a, lv_obj_get_width(s->dots[i]), w);
            lv_anim_set_duration(&a, 300);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
            lv_anim_start(&a);
        } else {
            lv_obj_set_width(s->dots[i], w);
        }
    }
}

void build_header(Screen *s, int index) {
    const Fonts &f = fonts();
    lv_obj_t *hdr = make_box(s->screen);
    lv_obj_set_size(hdr, kScreenW, kHeaderH);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_color(hdr, color::border(), 0);
    lv_obj_set_style_border_opa(hdr, LV_OPA_60, 0);

    lv_obj_t *title = make_label(hdr, f.s18, color::text());
    lv_label_set_text_fmt(title, "%s  %s", s->symbol(), s->title());
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 16, 0);

    lv_obj_t *dots = make_box(hdr);
    lv_obj_set_size(dots, LV_SIZE_CONTENT, 8);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, 6, 0);
    lv_obj_align(dots, LV_ALIGN_CENTER, 0, 0);
    for (int i = 0; i < kScreenCount; ++i) {
        s->dots[i] = make_box(dots);
        lv_obj_set_size(s->dots[i], 8, 8);
        lv_obj_set_style_radius(s->dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s->dots[i], LV_OPA_COVER, 0);
    }
    set_dots(s, index, false);

    // À droite : heure puis logo Wi-Fi, tous deux calés sur le bord droit de
    // l'en-tête. L'heure a des chiffres de largeur fixe : elle ne bouge pas.
    // (Une rangée flex à taille automatique coupait l'heure à l'écran.)
    s->wifi_label = make_label(hdr, f.s18, color::muted(), LV_SYMBOL_WIFI);
    lv_obj_align(s->wifi_label, LV_ALIGN_RIGHT_MID, -16, 0);
    lv_point_t wifi;
    lv_text_get_size(&wifi, LV_SYMBOL_WIFI, f.s18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    s->clock_label = make_fixed_text(hdr, f.s18, color::text(), "--:--:--");
    lv_obj_align(s->clock_label, LV_ALIGN_RIGHT_MID, -(16 + wifi.x + 14), 0);
}

void refresh_header(Screen *s) {
    const time_t now = time(nullptr);
    if (now > 1700000000) {
        struct tm t;
        localtime_r(&now, &t);
        char buf[12];
        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
        fixed_text_set(s->clock_label, buf);
    }
    const net::Status st = net::status();
    lv_color_t c = color::muted();
    lv_opa_t opa = LV_OPA_COVER;
    switch (st.state) {
        case net::State::Connected:
            c = st.rssi > -67 ? color::good() : st.rssi > -80 ? color::warn() : color::bad();
            break;
        case net::State::Connecting:
            opa = (lv_tick_get() / 1000) % 2 ? LV_OPA_COVER : LV_OPA_30;  // clignote
            break;
        case net::State::AccessPoint:
            c = color::accent();  // point d'accès ouvert : bleu fixe
            break;
    }
    lv_obj_set_style_text_color(s->wifi_label, c, 0);
    lv_obj_set_style_text_opa(s->wifi_label, opa, 0);
}

// Annonce l'ouverture et la fermeture du point d'accès
void announce_access_point() {
    static net::State prev = net::State::Connecting;
    const net::Status st = net::status();
    if (st.state == prev) return;
    char buf[96];
    if (st.state == net::State::AccessPoint) {
        snprintf(buf, sizeof(buf), LV_SYMBOL_WIFI "  Point d'accès %s : http://%s", st.ap_ssid, st.ip);
        toast(buf);
    } else if (prev == net::State::AccessPoint && st.state == net::State::Connected) {
        snprintf(buf, sizeof(buf), LV_SYMBOL_WIFI "  WiFi retrouvé : %s", st.ssid);
        toast(buf);
    }
    prev = st.state;
}

void next_screen(bool automatic);

uint32_t idle_ms_left() {
    const uint32_t elapsed = lv_tick_elaps(s_last_activity_ms);
    return elapsed >= kIdleNextScreenMs ? 0 : kIdleNextScreenMs - elapsed;
}

void timer_1s(lv_timer_t *) {
    Screen *s = s_screens[s_current];
    refresh_header(s);
    announce_access_point();
    s->tick_1s();
}

// Le trait descend avec le temps ; après une action il remonte en ~200 ms
// (un quart de l'écart toutes les 10 ms) plutôt que d'un bond.
void update_idle_line() {
    if (s_paused) return;
    const int32_t target = static_cast<int32_t>(idle_ms_left() * kScreenH / kIdleNextScreenMs);
    int32_t h = target;
    if (s_idle_line_h >= 0 && target > s_idle_line_h) h = s_idle_line_h + LV_MAX(1, (target - s_idle_line_h) / 4);
    if (h != s_idle_line_h) {
        s_idle_line_h = h;
        lv_obj_set_height(s_idle_line, h);
    }
}

// Vide la file de la tâche du bouton (échantillonnage indépendant du rendu), puis
// passe au tableau suivant après kIdleNextScreenMs sans action (à 10 ms près :
// les barres de temps des tableaux finissent pile au changement).
void timer_button(lv_timer_t *) {
    input::ButtonEvent ev;
    while (input::button_poll(ev)) ui_handle(ev);
    if (!s_paused && idle_ms_left() == 0) next_screen(true);
    update_idle_line();
}

void next_screen(bool automatic) {
    s_last_activity_ms = lv_tick_get();  // chaque tableau reste au moins kIdleNextScreenMs
    Screen *from = s_screens[s_current];
    const int prev = s_current;
    s_current = (s_current + 1) % kScreenCount;
    Screen *to = s_screens[s_current];
    from->on_hide();
    set_dots(to, prev, false);       // l'indicateur glisse de l'ancien au nouveau tableau
    set_dots(to, s_current, true);
    refresh_header(to);
    lv_screen_load_anim(to->screen, LV_SCR_LOAD_ANIM_MOVE_TOP, kScreenAnimMs, 0, false);
    to->on_show();
    Serial.printf("[ui] tableau : %s%s\n", to->title(), automatic ? " (aucune action depuis 30 s)" : "");
}

// Appui long : fige l'affichage (plus de changement automatique de tableau, de
// ville ni de page ; les valeurs continuent d'être mises à jour), ou le relance.
void toggle_pause() {
    s_paused = !s_paused;
    if (s_paused) {
        lv_obj_add_flag(s_idle_line, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(s_idle_line, LV_OBJ_FLAG_HIDDEN);
        s_idle_line_h = -1;  // réapparaît à pleine hauteur, sans remonter
    }
    s_screens[s_current]->on_pause_changed();
    toast(s_paused ? LV_SYMBOL_PAUSE "  Affichage figé" : LV_SYMBOL_PLAY "  Défilement automatique");
    Serial.printf("[ui] %s\n", s_paused ? "affichage figé" : "défilement automatique");
}

}  // namespace

void ui_init() {
    theme_init();
    input::button_reader_start(ws316::board::kButtonBoot);  // GPIO0 libéré par l'init du ST7701

    s_screens[0] = create_weather_screen();
    s_screens[1] = create_motion_screen();
    s_screens[2] = create_system_screen();

    for (int i = 0; i < kScreenCount; ++i) {
        Screen *s = s_screens[i];
        s->screen = lv_obj_create(nullptr);
        style_screen(s->screen);
        build_header(s, i);
        lv_obj_t *body = make_box(s->screen);
        lv_obj_set_pos(body, 0, kHeaderH);
        lv_obj_set_size(body, kScreenW, kBodyH);
        s->build(body);
    }

    // Bandeau éphémère, au-dessus de tous les écrans
    s_toast = make_label(lv_layer_top(), fonts().s18, color::text());
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x020617), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_80, 0);
    lv_obj_set_style_radius(s_toast, 18, 0);
    lv_obj_set_style_pad_hor(s_toast, 20, 0);
    lv_obj_set_style_pad_ver(s_toast, 8, 0);
    lv_obj_set_style_border_color(s_toast, color::accent(), 0);
    lv_obj_set_style_border_width(s_toast, 1, 0);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);

    s_idle_line = make_box(lv_layer_top());
    lv_obj_set_size(s_idle_line, 1, kScreenH);
    lv_obj_set_style_bg_color(s_idle_line, lv_color_hex(0xFACC15), 0);
    lv_obj_set_style_bg_opa(s_idle_line, LV_OPA_COVER, 0);
    lv_obj_align(s_idle_line, LV_ALIGN_BOTTOM_RIGHT, 0, 0);

    // Préchauffage, rétroéclairage encore éteint : chaque tableau est dessiné une
    // fois, pour que ses glyphes TrueType soient en cache. Tracer un glyphe absent
    // (stb_truetype, lectures en flash) au milieu d'un changement de tableau
    // retardait l'interruption de l'écran : image décalée.
    const uint32_t t0 = lv_tick_get();
    for (int i = kScreenCount - 1; i >= 0; --i) {
        lv_screen_load(s_screens[i]->screen);
        s_screens[i]->prewarm();
    }
    Serial.printf("[ui] préchauffage des tableaux : %lu ms\n", static_cast<unsigned long>(lv_tick_elaps(t0)));

    lv_screen_load(s_screens[0]->screen);
    s_screens[0]->on_show();
    refresh_header(s_screens[0]);

    s_last_activity_ms = lv_tick_get();
    lv_timer_create(timer_1s, 1000, nullptr);
    lv_timer_create(timer_button, 10, nullptr);
}

bool screen_change_imminent() { return !s_paused && idle_ms_left() < 500; }

bool auto_paused() { return s_paused; }

void ui_handle(input::ButtonEvent ev) {
    if (ev != input::ButtonEvent::None) s_last_activity_ms = lv_tick_get();
    switch (ev) {
        case input::ButtonEvent::Click: s_screens[s_current]->on_click(); break;
        case input::ButtonEvent::DoubleClick: next_screen(false); break;
        case input::ButtonEvent::LongPress: toggle_pause(); break;
        default: break;
    }
}

void toggle_perf_monitor() {
#if LV_USE_PERF_MONITOR
    static bool shown = false;
    shown = !shown;
    if (shown) lv_sysmon_show_performance(nullptr);
    else lv_sysmon_hide_performance(nullptr);
    toast(shown ? LV_SYMBOL_EYE_OPEN "  Moniteur LVGL affiché" : LV_SYMBOL_EYE_CLOSE "  Moniteur LVGL masqué");
#endif
}

void toast(const char *text) {
    lv_label_set_text(s_toast, text);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_anim_delete(s_toast, nullptr);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_toast);
    lv_anim_set_exec_cb(&a, [](void *o, int32_t v) {
        lv_obj_set_style_opa(static_cast<lv_obj_t *>(o), static_cast<lv_opa_t>(v), 0);
    });
    lv_anim_set_values(&a, LV_OPA_0, LV_OPA_COVER);
    lv_anim_set_duration(&a, 200);
    lv_anim_set_reverse_delay(&a, 1600);
    lv_anim_set_reverse_duration(&a, 400);
    lv_anim_set_completed_cb(&a, [](lv_anim_t *anim) {
        lv_obj_add_flag(static_cast<lv_obj_t *>(anim->var), LV_OBJ_FLAG_HIDDEN);
    });
    lv_anim_start(&a);
}

}  // namespace ui
