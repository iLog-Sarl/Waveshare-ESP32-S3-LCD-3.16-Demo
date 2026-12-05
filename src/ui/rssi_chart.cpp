// Courbe animée de la réception Wi-Fi.
//
// Un point par seconde, 120 points (2 min) : la courbe défile vers la gauche.
// Sous la courbe, une zone en dégradé, tracée à côté de chaque segment pendant
// le dessin du graphique (même méthode que l'exemple lv_example_chart_5 de
// LVGL). Derrière, trois bandes de qualité aux seuils du logo Wi-Fi de l'en-tête :
// vert à partir de −67 dBm, ambre jusqu'à −80, rouge en dessous. Sur la dernière
// mesure, un point glisse vers la nouvelle valeur et émet une onde.
#include "rssi_chart.h"

#include "theme.h"

namespace ui {
namespace {

constexpr int kPoints = 120;
constexpr int32_t kMinDbm = -90, kMaxDbm = -30;  // une ligne de repère tous les 10 dB
constexpr int32_t kGoodDbm = -67, kWeakDbm = -80;
// Disposition dans le cadre : graduations, marge haute, place à droite pour le
// point, légende du temps
constexpr int32_t kAxisW = 40, kTop = 6, kRight = 8, kLegendH = 22;
constexpr int32_t kDot = 10, kRingMax = 34;

struct RssiChart {
    lv_obj_t *chart = nullptr;
    lv_chart_series_t *ser = nullptr;
    lv_obj_t *dot = nullptr;
    lv_obj_t *ring = nullptr;
    int32_t w = 0, h = 0;  // taille de la courbe
    int32_t dot_y = -1;    // centre du point dans le cadre ; -1 : pas de mesure
};

// Ordonnée d'une valeur dans la courbe : même calcul que LVGL (lv_chart.c)
int32_t y_of(const RssiChart &c, int32_t dbm) { return c.h - (dbm - kMinDbm) * c.h / (kMaxDbm - kMinDbm); }

// Pendant le dessin : sous chaque segment de la courbe, un triangle et un
// rectangle en dégradé vertical (~45 % d'opacité en haut du graphique, 0 en bas).
void draw_area(lv_event_t *e) {
    lv_draw_task_t *task = lv_event_get_draw_task(e);
    auto *base = static_cast<lv_draw_dsc_base_t *>(lv_draw_task_get_draw_dsc(task));
    if (base->part != LV_PART_ITEMS || lv_draw_task_get_type(task) != LV_DRAW_TASK_TYPE_LINE) return;

    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);
    const int32_t full_h = lv_area_get_height(&coords);
    auto opa_at = [&](int32_t y) {
        return static_cast<lv_opa_t>(LV_CLAMP(0, (full_h - (y - coords.y1)) * 115 / full_h, 255));
    };

    auto *line = static_cast<lv_draw_line_dsc_t *>(lv_draw_task_get_draw_dsc(task));
    const lv_color_t col = color::accent();
    const int32_t y_hi = static_cast<int32_t>(LV_MIN(line->p1.y, line->p2.y));
    const int32_t y_lo = static_cast<int32_t>(LV_MAX(line->p1.y, line->p2.y));

    lv_draw_triangle_dsc_t tri;
    lv_draw_triangle_dsc_init(&tri);
    tri.p[0].x = line->p1.x;
    tri.p[0].y = line->p1.y;
    tri.p[1].x = line->p2.x;
    tri.p[1].y = line->p2.y;
    tri.p[2].x = line->p1.y < line->p2.y ? line->p1.x : line->p2.x;
    tri.p[2].y = y_lo;
    tri.grad.dir = LV_GRAD_DIR_VER;
    tri.grad.stops[0].color = col;
    tri.grad.stops[0].opa = opa_at(y_hi);
    tri.grad.stops[0].frac = 0;
    tri.grad.stops[1].color = col;
    tri.grad.stops[1].opa = opa_at(y_lo);
    tri.grad.stops[1].frac = 255;
    lv_draw_triangle(base->layer, &tri);

    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_grad.dir = LV_GRAD_DIR_VER;
    rect.bg_grad.stops[0].color = col;
    rect.bg_grad.stops[0].opa = opa_at(y_lo);
    rect.bg_grad.stops[0].frac = 0;
    rect.bg_grad.stops[1].color = col;
    rect.bg_grad.stops[1].opa = LV_OPA_0;
    rect.bg_grad.stops[1].frac = 255;
    lv_area_t a;
    a.x1 = static_cast<int32_t>(line->p1.x);
    a.x2 = static_cast<int32_t>(line->p2.x) - 1;
    a.y1 = y_lo - 1;
    a.y2 = coords.y2;
    lv_draw_rect(base->layer, &rect, &a);
}

// Onde autour du point : grandit et s'efface (v de 0 à 1000)
void ring_exec(void *o, int32_t v) {
    auto *ring = static_cast<lv_obj_t *>(o);
    const auto *c = static_cast<const RssiChart *>(lv_obj_get_user_data(ring));
    if (c->dot_y < 0) {
        lv_obj_add_flag(ring, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const int32_t d = kDot + (kRingMax - kDot) * v / 1000;
    lv_obj_set_size(ring, d, d);
    lv_obj_set_pos(ring, kAxisW + c->w - d / 2, c->dot_y - d / 2);
    lv_obj_set_style_opa(ring, static_cast<lv_opa_t>(255 - 255 * v / 1000), 0);
}

lv_obj_t *make_circle(lv_obj_t *parent) {
    lv_obj_t *o = make_box(parent);
    lv_obj_set_size(o, kDot, kDot);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}

}  // namespace

lv_obj_t *rssi_chart_create(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h) {
    const Fonts &f = fonts();
    auto *c = new RssiChart();
    c->w = w - kAxisW - kRight;
    c->h = h - kTop - kLegendH;

    lv_obj_t *frame = make_box(parent);
    lv_obj_set_pos(frame, x, y);
    lv_obj_set_size(frame, w, h);
    lv_obj_add_flag(frame, LV_OBJ_FLAG_OVERFLOW_VISIBLE);  // l'onde peut déborder du cadre
    lv_obj_set_user_data(frame, c);

    // Bandes de qualité, derrière la courbe
    const struct {
        int32_t top, bottom;
        lv_color_t color;
    } bands[] = {
        {kMaxDbm, kGoodDbm, color::good()},
        {kGoodDbm, kWeakDbm, color::warn()},
        {kWeakDbm, kMinDbm, color::bad()},
    };
    for (const auto &b : bands) {
        lv_obj_t *o = make_box(frame);
        const int32_t y1 = y_of(*c, b.top), y2 = y_of(*c, b.bottom);
        lv_obj_set_pos(o, kAxisW, kTop + y1);
        lv_obj_set_size(o, c->w, y2 - y1);
        lv_obj_set_style_bg_color(o, b.color, 0);
        lv_obj_set_style_bg_opa(o, 28, 0);
    }

    // Graduations en dBm
    const int32_t ticks[] = {-40, -60, -80};
    for (int32_t dbm : ticks) {
        lv_obj_t *l = make_label(frame, f.s14, color::muted());
        lv_label_set_text_fmt(l, "%ld", static_cast<long>(dbm));
        lv_obj_set_width(l, kAxisW - 8);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(l, 0, kTop + y_of(*c, dbm) - 9);
    }

    // Courbe
    c->chart = lv_chart_create(frame);
    lv_obj_set_pos(c->chart, kAxisW, kTop);
    lv_obj_set_size(c->chart, c->w, c->h);
    lv_obj_remove_flag(c->chart, LV_OBJ_FLAG_CLICKABLE);
    lv_chart_set_type(c->chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(c->chart, kPoints);
    lv_chart_set_update_mode(c->chart, LV_CHART_UPDATE_MODE_SHIFT);
    lv_chart_set_axis_range(c->chart, LV_CHART_AXIS_PRIMARY_Y, kMinDbm, kMaxDbm);
    lv_chart_set_div_line_count(c->chart, 7, 0);
    lv_obj_set_style_bg_opa(c->chart, LV_OPA_0, 0);
    lv_obj_set_style_border_width(c->chart, 0, 0);
    lv_obj_set_style_radius(c->chart, 0, 0);
    lv_obj_set_style_pad_all(c->chart, 0, 0);
    lv_obj_set_style_line_color(c->chart, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_line_opa(c->chart, LV_OPA_10, LV_PART_MAIN);
    lv_obj_set_style_line_width(c->chart, 3, LV_PART_ITEMS);
    lv_obj_set_style_line_rounded(c->chart, true, LV_PART_ITEMS);
    lv_obj_set_style_width(c->chart, 0, LV_PART_INDICATOR);
    lv_obj_set_style_height(c->chart, 0, LV_PART_INDICATOR);
    c->ser = lv_chart_add_series(c->chart, color::accent(), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(c->chart, c->ser, LV_CHART_POINT_NONE);
    lv_obj_add_event_cb(c->chart, draw_area, LV_EVENT_DRAW_TASK_ADDED, nullptr);
    lv_obj_add_flag(c->chart, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);

    // Légende du temps
    lv_obj_t *past = make_label(frame, f.s14, color::muted(), "il y a 2 min");
    lv_obj_set_pos(past, kAxisW, kTop + c->h + 4);
    lv_obj_t *now = make_label(frame, f.s14, color::muted(), "maintenant");
    lv_obj_set_width(now, 160);
    lv_obj_set_style_text_align(now, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(now, kAxisW + c->w - 160, kTop + c->h + 4);

    // Dernière mesure : onde (dessous) et point
    c->ring = make_circle(frame);
    lv_obj_set_style_border_width(c->ring, 2, 0);
    lv_obj_set_style_border_color(c->ring, color::accent(), 0);
    lv_obj_set_user_data(c->ring, c);
    c->dot = make_circle(frame);
    lv_obj_set_style_bg_color(c->dot, color::accent(), 0);
    lv_obj_set_style_bg_opa(c->dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c->dot, 2, 0);
    lv_obj_set_style_border_color(c->dot, lv_color_white(), 0);
    return frame;
}

void rssi_chart_push(lv_obj_t *frame, bool connected, int dbm) {
    auto *c = static_cast<RssiChart *>(lv_obj_get_user_data(frame));
    if (!connected) {
        lv_chart_set_next_value(c->chart, c->ser, LV_CHART_POINT_NONE);
        lv_obj_add_flag(c->dot, LV_OBJ_FLAG_HIDDEN);
        c->dot_y = -1;
        return;
    }
    const int32_t v = LV_CLAMP(kMinDbm, static_cast<int32_t>(dbm), kMaxDbm);
    lv_chart_set_next_value(c->chart, c->ser, v);

    // Le point glisse vers la nouvelle valeur…
    const int32_t y = kTop + y_of(*c, v);
    const int32_t from = c->dot_y < 0 ? y : c->dot_y;
    c->dot_y = y;
    lv_obj_set_x(c->dot, kAxisW + c->w - kDot / 2);
    lv_obj_remove_flag(c->dot, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, c->dot);
    lv_anim_set_exec_cb(&a, [](void *o, int32_t cy) { lv_obj_set_y(static_cast<lv_obj_t *>(o), cy - kDot / 2); });
    lv_anim_set_values(&a, from, y);
    lv_anim_set_duration(&a, 300);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);

    // … et émet une onde
    lv_obj_remove_flag(c->ring, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t r;
    lv_anim_init(&r);
    lv_anim_set_var(&r, c->ring);
    lv_anim_set_exec_cb(&r, ring_exec);
    lv_anim_set_values(&r, 0, 1000);
    lv_anim_set_duration(&r, 900);
    lv_anim_set_path_cb(&r, lv_anim_path_ease_out);
    lv_anim_start(&r);
}

}  // namespace ui
