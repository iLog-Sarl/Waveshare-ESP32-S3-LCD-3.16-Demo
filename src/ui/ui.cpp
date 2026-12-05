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
constexpr uint8_t kBrightness[] = {100, 50, 20};
// Sans action sur le bouton pendant ce délai, le tableau suivant s'affiche
constexpr uint32_t kIdleNextScreenMs = 30 * 1000;

Screen *s_screens[kScreenCount] = {};
int s_current = 0;
lv_obj_t *s_toast = nullptr;
uint32_t s_last_activity_ms = 0;  // dernière action sur le bouton ou dernier changement de tableau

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
    // l'en-tête. L'heure garde son bord droit quand sa largeur change
    // (« --:--:-- » → chiffres) ; le logo ne bouge pas.
    // (Une rangée flex à taille automatique coupait l'heure à l'écran.)
    s->wifi_label = make_label(hdr, f.s18, color::muted(), LV_SYMBOL_WIFI);
    lv_obj_align(s->wifi_label, LV_ALIGN_RIGHT_MID, -16, 0);
    lv_point_t wifi;
    lv_text_get_size(&wifi, LV_SYMBOL_WIFI, f.s18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    s->clock_label = make_label(hdr, f.s18, color::text(), "--:--:--");
    lv_obj_align(s->clock_label, LV_ALIGN_RIGHT_MID, -(16 + wifi.x + 14), 0);
}

void refresh_header(Screen *s) {
    const time_t now = time(nullptr);
    if (now > 1700000000) {
        struct tm t;
        localtime_r(&now, &t);
        lv_label_set_text_fmt(s->clock_label, "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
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
        default:
            opa = LV_OPA_30;
            break;
    }
    lv_obj_set_style_text_color(s->wifi_label, c, 0);
    lv_obj_set_style_text_opa(s->wifi_label, opa, 0);
}

void next_screen(bool automatic);

void timer_1s(lv_timer_t *) {
    Screen *s = s_screens[s_current];
    refresh_header(s);
    s->tick_1s();
    if (lv_tick_elaps(s_last_activity_ms) >= kIdleNextScreenMs) next_screen(true);
}

// Vide la file de la tâche du bouton (échantillonnage indépendant du rendu)
void timer_button(lv_timer_t *) {
    input::ButtonEvent ev;
    while (input::button_poll(ev)) ui_handle(ev);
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

void cycle_brightness() {
    const uint8_t cur = ws316::display::backlight_get();
    size_t i = 0;
    while (i < sizeof(kBrightness) && kBrightness[i] != cur) ++i;
    const uint8_t next = kBrightness[(i + 1) % sizeof(kBrightness)];
    ws316::display::backlight_set(next);
    char buf[40];
    snprintf(buf, sizeof(buf), LV_SYMBOL_EYE_OPEN "  Luminosité %u %%", next);
    toast(buf);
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

    lv_screen_load(s_screens[0]->screen);
    s_screens[0]->on_show();
    refresh_header(s_screens[0]);

    s_last_activity_ms = lv_tick_get();
    lv_timer_create(timer_1s, 1000, nullptr);
    lv_timer_create(timer_button, 10, nullptr);
}

void ui_handle(input::ButtonEvent ev) {
    if (ev != input::ButtonEvent::None) s_last_activity_ms = lv_tick_get();
    switch (ev) {
        case input::ButtonEvent::Click: s_screens[s_current]->on_click(); break;
        case input::ButtonEvent::DoubleClick: next_screen(false); break;
        case input::ButtonEvent::LongPress: cycle_brightness(); break;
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
