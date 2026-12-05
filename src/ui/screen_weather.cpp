// Tableau Météo : une carte par ville fixe de config/cities.json, puis deux villes
// tirées au sort dans le réservoir du même fichier (nouvelles à chaque relevé, points
// creux dans l'indicateur) ; la ville suivante glisse au clic ou après un temps qui
// fait tenir toutes les villes dans les 30 s après lesquelles, sans action, le
// tableau suivant s'affiche (5 s jusqu'à 6 villes, 3,75 s pour 8). Une barre bleue
// en bas montre le temps restant avant la ville suivante. Chaque passage sur le
// tableau commence par la première ville.
//
// Deux cartes seulement sont construites : la visible et la suivante. On remplit
// la seconde avec la ville suivante, puis les deux glissent ensemble vers la
// gauche ; les rôles s'échangent ensuite (carrousel sans fin).
#include <Arduino.h>
#include <math.h>

#include <initializer_list>
#include <string>
#include <time.h>

#include "net/network.h"
#include "theme.h"
#include "ui.h"
#include "weather_icon.h"

namespace ui {
namespace {

using weather::kMaxPlaces;
using weather::kHourlyPoints;

constexpr uint32_t kSlideMs = 520;
constexpr uint32_t kCityMaxMs = 5000;  // temps par ville, réduit si elles ne tiennent pas en 30 s
constexpr int32_t kIconSize = 170;
constexpr int32_t kColX = 524;   // colonne de droite
constexpr int32_t kColW = 280;

struct Card {
    lv_obj_t *root = nullptr;
    lv_obj_t *icon = nullptr;
    lv_obj_t *cond = nullptr;
    lv_obj_t *city = nullptr;
    lv_obj_t *place = nullptr;
    lv_obj_t *temp = nullptr;
    lv_obj_t *feels = nullptr;
    lv_obj_t *minmax = nullptr;
    lv_obj_t *hum_val = nullptr;
    lv_obj_t *hum_bar = nullptr;
    lv_obj_t *wind_val = nullptr;
    lv_obj_t *wind_shaft = nullptr;
    lv_obj_t *wind_head = nullptr;
    lv_point_precise_t shaft_pts[2] = {};
    lv_point_precise_t head_pts[3] = {};
    lv_obj_t *press_val = nullptr;
    lv_obj_t *chart = nullptr;
    lv_chart_series_t *series = nullptr;
    lv_obj_t *chart_hi = nullptr;
    lv_obj_t *chart_lo = nullptr;
    float hourly[kHourlyPoints] = {};
    size_t hourly_count = 0;
    float chart_min = 0;
    int city_idx = -1;
    int icon_kind = -1;   // pictogramme affiché (évite de relancer les animations)
    bool icon_day = true;
};

lv_obj_t *row_caption(lv_obj_t *parent, int32_t y, const char *text) {
    lv_obj_t *l = make_label(parent, fonts().s14, color::muted(), text);
    lv_obj_set_pos(l, kColX, y);
    return l;
}

lv_obj_t *row_value(lv_obj_t *parent, int32_t y, int32_t right_margin) {
    lv_obj_t *l = make_label(parent, fonts().s18, color::text(), "-");
    lv_obj_set_width(l, kColW - right_margin);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(l, kColX, y - 2);
    return l;
}

class WeatherScreen : public Screen {
  public:
    const char *title() const override { return "Météo du monde"; }
    const char *symbol() const override { return LV_SYMBOL_HOME; }

    void build(lv_obj_t *body) override {
        body_ = body;
        city_ms_ = LV_MIN(kCityMaxMs, kIdleNextScreenMs / weather::place_count());
        for (Card &c : cards_) build_card(c);
        lv_obj_set_x(cards_[1].root, kScreenW);

        // Indicateur de ville (au-dessus des cartes)
        lv_obj_t *dots = make_box(body);
        lv_obj_set_size(dots, LV_SIZE_CONTENT, 8);
        lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(dots, 6, 0);
        lv_obj_align(dots, LV_ALIGN_BOTTOM_LEFT, 250, -12);
        for (size_t i = 0; i < weather::place_count(); ++i) {  // un point par ville, creux si tirée au sort
            lv_obj_t *d = make_box(dots);
            lv_obj_set_size(d, 8, 8);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(d, lv_color_white(), 0);
            lv_obj_set_style_bg_opa(d, dot_opa(i, false), 0);
            if (weather::is_random(i)) {
                lv_obj_set_style_border_width(d, 1, 0);
                lv_obj_set_style_border_color(d, lv_color_white(), 0);
                lv_obj_set_style_border_opa(d, LV_OPA_60, 0);
            }
            city_dots_[i] = d;
        }

        status_ = make_label(body, fonts().s14, lv_color_hex(0xCBD5E1));
        lv_obj_align(status_, LV_ALIGN_BOTTOM_RIGHT, -16, -8);

        // Temps restant avant la ville suivante : sous le contenu des cartes
        // (qui s'arrête à y = 246), au-dessus des points et de l'état Open-Meteo
        progress_ = make_progress(body, 26, 249, kScreenW - 52);

        net::weather_snapshot(report_);
        seen_version_ = report_.version;
        fill(cards_[front_], city_);
        update_dots(false);
        update_status();
    }

    void on_show() override {
        if (!sliding_ && city_ != 0) {
            city_ = 0;
            fill(cards_[front_], city_);
            update_dots(false);
        }
        restart_progress();
    }

    void on_hide() override { progress_stop(progress_); }

    // Préchauffage (écran éteint) : chaque glyphe des noms et des pays possibles,
    // villes fixes et réservoir du tirage, est tracé une fois. Sinon une ville tirée
    // plus tard fait tracer ses lettres par stb_truetype (lectures en flash, même
    // bus que la PSRAM de l'image) pendant que l'écran tourne : interruption de
    // l'écran retardée, image décalée. Mesuré : 57 glyphes en 36 px et 59 en 18 px,
    // dans les caches de 128 et 256 glyphes de theme.cpp.
    void prewarm() override {
        std::string names = "Au hasard", countries = "Tirée au sort à chaque relevé";
        for (size_t i = 0; i < weather::city_count(); ++i) {
            add_glyphs(names, weather::city(i).name);
            add_glyphs(countries, weather::city(i).country);
        }
        for (size_t i = 0; i < weather::pool_size(); ++i) {
            add_glyphs(names, weather::pool_city(i).name);
            add_glyphs(countries, weather::pool_city(i).country);
        }
        lv_obj_t *big = make_label(body_, fonts().s36, color::text(), names.c_str());
        lv_obj_t *small = make_label(body_, fonts().s18, color::text(), countries.c_str());
        for (lv_obj_t *l : {big, small}) {
            lv_obj_set_width(l, kScreenW - 40);
            lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        }
        lv_obj_set_pos(big, 20, 0);
        lv_obj_set_pos(small, 20, 200);
        lv_refr_now(nullptr);
        lv_obj_delete(big);
        lv_obj_delete(small);
        lv_refr_now(nullptr);  // la carte elle-même
    }

    void on_click() override { next_city(); }

    void on_pause_changed() override { restart_progress(); }

    void tick_1s() override {
        const uint32_t v = net::weather_version();
        if (v != seen_version_) {
            net::weather_snapshot(report_);
            seen_version_ = report_.version;
            if (!sliding_) fill(cards_[front_], city_);
        } else if (!sliding_) {
            update_place(cards_[front_]);  // heure locale de la ville
        }
        update_status();
    }

  private:
    // Ajoute à `set` les caractères UTF-8 de `text` qu'il ne contient pas encore
    static void add_glyphs(std::string &set, const char *text) {
        for (const char *p = text; *p;) {
            size_t n = 1;
            while ((static_cast<unsigned char>(p[n]) & 0xC0) == 0x80) ++n;
            const std::string ch(p, n);
            if (set.find(ch) == std::string::npos) set += ch;
            p += n;
        }
    }

    // Barre du temps restant avant la ville suivante ; vide si l'affichage est figé
    void restart_progress() {
        if (auto_paused()) progress_reset(progress_);
        else progress_run(progress_, city_ms_, city_timeout, this);
    }

    void next_city() {
        if (sliding_) return;
        const int next = (city_ + 1) % static_cast<int>(weather::place_count());
        Card &out = cards_[front_];
        Card &in = cards_[1 - front_];
        sliding_ = true;  // avant fill() : la courbe démarre à mi-glissement
        fill(in, next);
        lv_obj_set_x(in.root, kScreenW);
        slide(out.root, 0, -kScreenW, false);
        slide(in.root, kScreenW, 0, true);
        city_ = next;
        update_dots(true);
        restart_progress();
        const weather::City *pc = place_city(city_);
        Serial.printf("[ui] ville : %s%s\n", pc ? pc->name : "(pas encore tirée)",
                      weather::is_random(city_) ? " (tirée au sort)" : "");
    }

    // Fin de la barre : ville suivante, sauf si le tableau va changer (barre pleine)
    static void city_timeout(lv_anim_t *a) {
        auto *self = static_cast<WeatherScreen *>(lv_anim_get_user_data(a));
        if (screen_change_imminent()) return;
        if (self->sliding_) {
            self->restart_progress();
            return;
        }
        self->next_city();
    }

    void build_card(Card &c) {
        const Fonts &f = fonts();
        c.root = make_box(body_);
        lv_obj_set_size(c.root, kScreenW, kBodyH);
        lv_obj_set_style_bg_opa(c.root, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_grad_dir(c.root, LV_GRAD_DIR_VER, 0);

        c.icon = weather_icon_create(c.root, kIconSize);
        lv_obj_set_pos(c.icon, 28, 20);
        c.cond = make_label(c.root, f.s18, color::text());
        lv_obj_set_width(c.cond, 226);
        lv_obj_set_style_text_align(c.cond, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(c.cond, 0, 206);

        c.city = make_label(c.root, f.s36, color::text());
        lv_obj_set_pos(c.city, 244, 12);
        c.place = make_label(c.root, f.s18, lv_color_hex(0xCBD5E1));
        lv_obj_set_pos(c.place, 246, 58);
        c.temp = make_label(c.root, f.s96, color::text());
        lv_obj_set_pos(c.temp, 238, 76);
        c.feels = make_label(c.root, f.s18, lv_color_hex(0xE2E8F0));
        lv_obj_set_pos(c.feels, 246, 198);
        c.minmax = make_label(c.root, f.s18, lv_color_hex(0xE2E8F0));
        lv_obj_set_pos(c.minmax, 246, 224);

        // Colonne de droite : humidité, vent, pression, courbe 24 h
        row_caption(c.root, 14, "Humidité");
        c.hum_val = row_value(c.root, 14, 0);
        c.hum_bar = lv_bar_create(c.root);
        lv_obj_set_size(c.hum_bar, kColW, 8);
        lv_obj_set_pos(c.hum_bar, kColX, 40);
        lv_bar_set_range(c.hum_bar, 0, 100);
        lv_obj_set_style_bg_color(c.hum_bar, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(c.hum_bar, LV_OPA_20, LV_PART_MAIN);
        lv_obj_set_style_bg_color(c.hum_bar, color::accent(), LV_PART_INDICATOR);
        lv_obj_set_style_bg_grad_color(c.hum_bar, lv_color_hex(0x818CF8), LV_PART_INDICATOR);
        lv_obj_set_style_bg_grad_dir(c.hum_bar, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
        lv_obj_set_style_anim_duration(c.hum_bar, 600, 0);

        row_caption(c.root, 62, "Vent");
        c.wind_val = row_value(c.root, 62, 34);
        c.wind_shaft = lv_line_create(c.root);
        c.wind_head = lv_line_create(c.root);
        for (lv_obj_t *l : {c.wind_shaft, c.wind_head}) {
            lv_obj_set_pos(l, kColX + kColW - 26, 54);
            lv_obj_set_style_line_width(l, 3, 0);
            lv_obj_set_style_line_color(l, color::accent(), 0);
            lv_obj_set_style_line_rounded(l, true, 0);
        }

        row_caption(c.root, 100, "Pression");
        c.press_val = row_value(c.root, 100, 0);

        row_caption(c.root, 134, "Prochaines 24 h");
        c.chart = lv_chart_create(c.root);
        lv_obj_set_pos(c.chart, kColX, 154);
        lv_obj_set_size(c.chart, kColW, 92);
        lv_chart_set_type(c.chart, LV_CHART_TYPE_LINE);
        lv_chart_set_point_count(c.chart, kHourlyPoints);
        lv_chart_set_div_line_count(c.chart, 3, 0);
        lv_obj_set_style_bg_opa(c.chart, LV_OPA_0, 0);
        lv_obj_set_style_border_width(c.chart, 0, 0);
        lv_obj_set_style_pad_all(c.chart, 2, 0);
        lv_obj_set_style_line_color(c.chart, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_line_opa(c.chart, LV_OPA_20, LV_PART_MAIN);
        lv_obj_set_style_line_width(c.chart, 3, LV_PART_ITEMS);
        lv_obj_set_style_width(c.chart, 0, LV_PART_INDICATOR);
        lv_obj_set_style_height(c.chart, 0, LV_PART_INDICATOR);
        c.series = lv_chart_add_series(c.chart, lv_color_hex(0xFDE68A), LV_CHART_AXIS_PRIMARY_Y);
        c.chart_hi = make_label(c.root, f.s14, lv_color_hex(0xCBD5E1));
        c.chart_lo = make_label(c.root, f.s14, lv_color_hex(0xCBD5E1));
    }

    void set_wind_arrow(Card &c, float from_deg) {
        // La flèche montre où va le vent : direction d'origine + 180°
        const float rad = (from_deg + 180.0f) * static_cast<float>(M_PI) / 180.0f;
        const float dx = sinf(rad), dy = -cosf(rad);
        const float cx = 13, cy = 13, len = 11;
        const float tx = cx + dx * len, ty = cy + dy * len;
        c.shaft_pts[0] = {static_cast<lv_value_precise_t>(cx - dx * len), static_cast<lv_value_precise_t>(cy - dy * len)};
        c.shaft_pts[1] = {static_cast<lv_value_precise_t>(tx), static_cast<lv_value_precise_t>(ty)};
        const float bx = tx - dx * 7, by = ty - dy * 7;
        c.head_pts[0] = {static_cast<lv_value_precise_t>(bx - dy * 5), static_cast<lv_value_precise_t>(by + dx * 5)};
        c.head_pts[1] = c.shaft_pts[1];
        c.head_pts[2] = {static_cast<lv_value_precise_t>(bx + dy * 5), static_cast<lv_value_precise_t>(by - dx * 5)};
        lv_line_set_points_mutable(c.wind_shaft, c.shaft_pts, 2);
        lv_line_set_points_mutable(c.wind_head, c.head_pts, 3);
    }

    void set_icon(Card &c, weather::Icon kind, bool day) {
        if (c.icon_kind != static_cast<int>(kind) || c.icon_day != day) {
            weather_icon_set(c.icon, kind, day);
            c.icon_kind = static_cast<int>(kind);
            c.icon_day = day;
        }
        lv_color_t top, bottom;
        weather_gradient(kind, day, top, bottom);
        lv_obj_set_style_bg_color(c.root, top, 0);
        lv_obj_set_style_bg_grad_color(c.root, bottom, 0);
    }

    // Ville de la carte idx : fixe, ou tirée au sort, celle du relevé affiché (le nom
    // va ainsi avec la météo, même entre deux tirages) ; nullptr avant le 1er relevé
    const weather::City *place_city(int idx) const {
        if (!weather::is_random(idx)) return &weather::city(idx);
        const weather::CityWeather &w = report_.city[idx];
        return (w.valid && w.pool >= 0) ? &weather::pool_city(w.pool) : nullptr;
    }

    // Ligne sous le nom : pays et heure locale
    void update_place(Card &c) {
        const weather::CityWeather &w = report_.city[c.city_idx];
        const weather::City *pc = place_city(c.city_idx);
        const char *what = pc ? pc->country : "Tirée au sort à chaque relevé";
        const time_t now = time(nullptr);
        if (w.valid && now > 1700000000) {
            const time_t local = now + w.utc_offset_s;
            struct tm t;
            gmtime_r(&local, &t);
            label_printf(c.place, "%s  " LV_SYMBOL_BULLET "  %02d:%02d", what, t.tm_hour, t.tm_min);
        } else {
            label_set(c.place, what);
        }
    }

    void fill(Card &c, int idx) {
        const weather::CityWeather &w = report_.city[idx];
        c.city_idx = idx;
        const weather::City *pc = place_city(idx);
        label_set(c.city, pc ? pc->name : "Au hasard");
        update_place(c);

        if (!w.valid) {
            set_icon(c, weather::Icon::Cloudy, true);
            label_set(c.cond, waiting_text());
            label_set(c.temp, "--°");
            label_set(c.feels, "");
            label_set(c.minmax, "");
            label_set(c.hum_val, "-");
            lv_bar_set_value(c.hum_bar, 0, LV_ANIM_OFF);
            label_set(c.wind_val, "-");
            label_set(c.press_val, "-");
            lv_obj_add_flag(c.wind_shaft, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(c.wind_head, LV_OBJ_FLAG_HIDDEN);
            lv_chart_set_all_values(c.chart, c.series, LV_CHART_POINT_NONE);
            label_set(c.chart_hi, "");
            label_set(c.chart_lo, "");
            return;
        }

        const weather::Condition cond = weather::describe(w.code);
        set_icon(c, cond.icon, w.is_day);
        label_set(c.cond, cond.text);
        label_printf(c.temp, "%ld°", lroundf(w.temp));
        label_printf(c.feels, "Ressenti %ld°", lroundf(w.feels_like));
        label_printf(c.minmax, "Min %ld°  " LV_SYMBOL_BULLET "  Max %ld°", lroundf(w.temp_min),
                              lroundf(w.temp_max));
        label_printf(c.hum_val, "%ld %%", lroundf(w.humidity));
        lv_bar_set_value(c.hum_bar, lroundf(w.humidity), LV_ANIM_ON);
        label_printf(c.wind_val, "%ld km/h %s", lroundf(w.wind_kmh), weather::cardinal(w.wind_dir));
        lv_obj_remove_flag(c.wind_shaft, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(c.wind_head, LV_OBJ_FLAG_HIDDEN);
        set_wind_arrow(c, w.wind_dir);
        label_printf(c.press_val, "%ld hPa", lroundf(w.pressure));
        fill_chart(c, w);
    }

    void fill_chart(Card &c, const weather::CityWeather &w) {
        c.hourly_count = w.hourly_count;
        if (!c.hourly_count) return;
        float lo = w.hourly[0], hi = w.hourly[0];
        for (size_t i = 0; i < c.hourly_count; ++i) {
            c.hourly[i] = w.hourly[i];
            lo = LV_MIN(lo, w.hourly[i]);
            hi = LV_MAX(hi, w.hourly[i]);
        }
        c.chart_min = lo;
        const int32_t y_lo = static_cast<int32_t>(floorf(lo - 1)) * 10;
        const int32_t y_hi = static_cast<int32_t>(ceilf(hi + 1)) * 10;
        lv_chart_set_axis_range(c.chart, LV_CHART_AXIS_PRIMARY_Y, y_lo, y_hi);
        label_printf(c.chart_hi, "%ld°", lroundf(hi));
        label_printf(c.chart_lo, "%ld°", lroundf(lo));
        lv_obj_align_to(c.chart_hi, c.chart, LV_ALIGN_OUT_LEFT_TOP, -6, 0);
        lv_obj_align_to(c.chart_lo, c.chart, LV_ALIGN_OUT_LEFT_BOTTOM, -6, 0);

        // La courbe « se lève » depuis le minimum
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, &c);
        lv_anim_set_exec_cb(&a, [](void *var, int32_t v) {
            Card *card = static_cast<Card *>(var);
            for (size_t i = 0; i < kHourlyPoints; ++i) {
                if (i >= card->hourly_count) {
                    lv_chart_set_value_by_id(card->chart, card->series, i, LV_CHART_POINT_NONE);
                    continue;
                }
                const float t = card->chart_min + (card->hourly[i] - card->chart_min) * v / 1000.0f;
                lv_chart_set_value_by_id(card->chart, card->series, i, lroundf(t * 10));
            }
            lv_chart_refresh(card->chart);
        });
        lv_anim_set_values(&a, 0, 1000);
        lv_anim_set_duration(&a, 700);
        lv_anim_set_delay(&a, sliding_ ? kSlideMs / 2 : 0);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_delete(&c, nullptr);
        lv_anim_start(&a);
    }

    static void slide_done(lv_anim_t *a) {
        auto *self = static_cast<WeatherScreen *>(lv_anim_get_user_data(a));
        self->front_ = 1 - self->front_;
        self->sliding_ = false;
    }

    void slide(lv_obj_t *obj, int32_t from, int32_t to, bool notify) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, obj);
        lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_x(static_cast<lv_obj_t *>(o), v); });
        lv_anim_set_values(&a, from, to);
        lv_anim_set_duration(&a, kSlideMs);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
        if (notify) {
            lv_anim_set_user_data(&a, this);
            lv_anim_set_completed_cb(&a, slide_done);
        }
        lv_anim_start(&a);
    }

    // Point de l'indicateur : plein pour la ville affichée, creux pour une ville tirée
    static lv_opa_t dot_opa(size_t i, bool active) {
        if (active) return LV_OPA_COVER;
        return weather::is_random(i) ? LV_OPA_TRANSP : LV_OPA_40;
    }

    void update_dots(bool animate) {
        for (size_t i = 0; i < weather::place_count(); ++i) {
            lv_obj_t *d = city_dots_[i];
            const bool active = static_cast<int>(i) == city_;
            const int32_t w = active ? 24 : 8;
            lv_obj_set_style_bg_opa(d, dot_opa(i, active), 0);
            if (!animate) {
                lv_obj_set_width(d, w);
                continue;
            }
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, d);
            lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_width(static_cast<lv_obj_t *>(o), v); });
            lv_anim_set_values(&a, lv_obj_get_width(d), w);
            lv_anim_set_duration(&a, kSlideMs);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
            lv_anim_start(&a);
        }
    }

    const char *waiting_text() const {
        switch (net::status().state) {
            case net::State::AccessPoint: return "WiFi absent : point d'accès ouvert";
            case net::State::Connecting: return "Connexion WiFi…";
            default: return "Chargement…";
        }
    }

    void update_status() {
        if (report_.updated_utc > 0) {
            struct tm t;
            const time_t when = static_cast<time_t>(report_.updated_utc);
            localtime_r(&when, &t);
            label_printf(status_, LV_SYMBOL_REFRESH "  Open-Meteo  %02d:%02d", t.tm_hour, t.tm_min);
        } else {
            label_set(status_, waiting_text());
            if (!sliding_ && !report_.city[city_].valid) label_set(cards_[front_].cond, waiting_text());
        }
    }

    lv_obj_t *body_ = nullptr;
    Card cards_[2];
    int front_ = 0;
    int city_ = 0;
    bool sliding_ = false;
    lv_obj_t *city_dots_[kMaxPlaces] = {};
    uint32_t city_ms_ = kCityMaxMs;
    lv_obj_t *status_ = nullptr;
    lv_obj_t *progress_ = nullptr;
    weather::Report report_;
    uint32_t seen_version_ = 0;
};

}  // namespace

Screen *create_weather_screen() { return new WeatherScreen(); }

}  // namespace ui
