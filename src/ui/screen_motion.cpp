// Tableau Mouvement : accéléromètre et gyroscope du QMI8658.
//
//  ┌ Accélération ──────┐ ┌ Gyroscope ─────────┐ ┌ Niveau ──────┐
//  │  trièdre X/Y/Z en  │ │  3 arcs ± °/s      │ │  niveau à    │
//  │  perspective, axes │ │  + courbes 3 s     │ │  bulle,      │
//  │  ∝ accélération    │ │                    │ │  roulis/tang.│
//  └────────────────────┘ └────────────────────┘ └──────────────┘
// Clic : calibration du gyroscope (carte immobile).
#include <math.h>

#include <initializer_list>

#include "sensors/sensors.h"
#include "theme.h"
#include "ui.h"

namespace ui {
namespace {

constexpr uint32_t kRefreshMs = 33;       // ~30 images/s
constexpr float kAccelScalePx = 66.0f;    // 1 g = 66 px sur le trièdre
constexpr float kAccelClampG = 1.6f;
constexpr int32_t kGyroRange = 300;       // ±°/s sur les arcs et la courbe
constexpr int32_t kChartPoints = 90;      // 3 s à 30 Hz
constexpr float kBubbleFullScaleG = 0.5f; // inclinaison ~30° = bord du niveau

// Orientation de la puce par rapport à l'écran en paysage : à ajuster si la
// bulle part du mauvais côté (indice d'axe capteur 0=X 1=Y 2=Z, et signe).
constexpr int kScreenRightAxis = 0;
constexpr float kScreenRightSign = 1.0f;
constexpr int kScreenUpAxis = 1;
constexpr float kScreenUpSign = 1.0f;

struct Vec2 {
    float x, y;
};

// Projection axonométrique : X vers la gauche-bas, Y vers la droite-bas, Z vers le haut
constexpr Vec2 kDir[3] = {{-0.866f, 0.5f}, {0.866f, 0.5f}, {0.0f, -1.0f}};

inline lv_value_precise_t pv(float v) { return static_cast<lv_value_precise_t>(v); }

lv_obj_t *dot(lv_obj_t *p, int32_t d, lv_color_t c, lv_opa_t opa = LV_OPA_COVER) {
    lv_obj_t *o = make_box(p);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    return o;
}

void center_at(lv_obj_t *o, float x, float y) {
    lv_obj_set_pos(o, static_cast<int32_t>(lroundf(x)) - lv_obj_get_width(o) / 2,
                   static_cast<int32_t>(lroundf(y)) - lv_obj_get_height(o) / 2);
}

lv_obj_t *line(lv_obj_t *p, lv_color_t c, int32_t w, lv_opa_t opa = LV_OPA_COVER) {
    lv_obj_t *l = lv_line_create(p);
    lv_obj_set_style_line_color(l, c, 0);
    lv_obj_set_style_line_width(l, w, 0);
    lv_obj_set_style_line_opa(l, opa, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    return l;
}

class MotionScreen : public Screen {
  public:
    const char *title() const override { return "Accélération & gyroscope"; }
    const char *symbol() const override { return LV_SYMBOL_GPS; }

    void build(lv_obj_t *body) override {
        build_accel(body);
        build_gyro(body);
        build_level(body);
        timer_ = lv_timer_create(on_timer, kRefreshMs, this);
        lv_timer_pause(timer_);
    }

    void on_show() override { lv_timer_resume(timer_); }
    void on_hide() override { lv_timer_pause(timer_); }

    void on_click() override {
        sensors::calibrate_gyro();
        toast(LV_SYMBOL_SETTINGS "  Calibration du gyroscope : ne pas bouger");
    }

  private:
    // ---------- Accélération : trièdre ----------
    void build_accel(lv_obj_t *body) {
        const Fonts &f = fonts();
        lv_obj_t *p = make_panel(body, 10, 8, 290, 264);
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_t *t = make_label(p, f.s18, color::text(), "Accélération");
        lv_obj_set_pos(t, 14, 10);
        lv_obj_t *u = make_label(p, f.s14, color::muted(), "1 g = 9,81 m/s²");
        lv_obj_align(u, LV_ALIGN_TOP_RIGHT, -14, 13);

        origin_ = {145, 142};
        const lv_color_t cols[3] = {color::axis_x(), color::axis_y(), color::axis_z()};
        static const char *const kNames[3] = {"X", "Y", "Z"};
        const float ref = kAccelClampG * kAccelScalePx;
        for (int i = 0; i < 3; ++i) {
            // Axe de référence (±1,6 g) et repères à ±1 g
            ref_pts_[i][0] = {pv(origin_.x - kDir[i].x * ref), pv(origin_.y - kDir[i].y * ref)};
            ref_pts_[i][1] = {pv(origin_.x + kDir[i].x * ref), pv(origin_.y + kDir[i].y * ref)};
            lv_line_set_points(line(p, cols[i], 2, LV_OPA_20), ref_pts_[i], 2);
            for (int s : {-1, 1}) {
                center_at(dot(p, 6, cols[i], LV_OPA_50), origin_.x + s * kDir[i].x * kAccelScalePx,
                          origin_.y + s * kDir[i].y * kAccelScalePx);
            }
            lv_obj_t *name = make_label(p, f.s14, cols[i], kNames[i]);
            lv_obj_update_layout(name);
            center_at(name, origin_.x + kDir[i].x * (ref + 12), origin_.y + kDir[i].y * (ref + 12));
        }
        // Vecteurs d'accélération par axe (longueur ∝ valeur) et résultante
        for (int i = 0; i < 3; ++i) {
            axis_line_[i] = line(p, cols[i], 7);
            axis_tip_[i] = dot(p, 14, cols[i]);
            lv_obj_set_style_border_color(axis_tip_[i], lv_color_white(), 0);
            lv_obj_set_style_border_width(axis_tip_[i], 2, 0);
        }
        sum_line_ = line(p, lv_color_white(), 3, LV_OPA_70);
        sum_tip_ = dot(p, 10, lv_color_white(), LV_OPA_80);
        center_at(dot(p, 12, color::text()), origin_.x, origin_.y);

        for (int i = 0; i < 3; ++i) {
            accel_val_[i] = make_label(p, f.s14, cols[i], "-");
            lv_obj_set_width(accel_val_[i], 88);
            lv_obj_set_style_text_align(accel_val_[i], LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_pos(accel_val_[i], 13 + i * 88, 238);
        }
    }

    // ---------- Gyroscope : trois arcs + courbes ----------
    void build_gyro(lv_obj_t *body) {
        const Fonts &f = fonts();
        lv_obj_t *p = make_panel(body, 310, 8, 290, 264);
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_t *t = make_label(p, f.s18, color::text(), "Gyroscope");
        lv_obj_set_pos(t, 14, 10);
        lv_obj_t *u = make_label(p, f.s14, color::muted(), "°/s");
        lv_obj_align(u, LV_ALIGN_TOP_RIGHT, -14, 13);

        const lv_color_t cols[3] = {color::axis_x(), color::axis_y(), color::axis_z()};
        static const char *const kNames[3] = {"X", "Y", "Z"};
        for (int i = 0; i < 3; ++i) {
            lv_obj_t *arc = lv_arc_create(p);
            lv_obj_set_size(arc, 82, 82);
            lv_obj_set_pos(arc, 13 + i * 92, 40);
            lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
            lv_arc_set_mode(arc, LV_ARC_MODE_SYMMETRICAL);
            lv_arc_set_range(arc, -kGyroRange, kGyroRange);
            lv_arc_set_bg_angles(arc, 135, 45);
            lv_arc_set_value(arc, 0);
            lv_obj_set_style_arc_width(arc, 9, LV_PART_MAIN);
            lv_obj_set_style_arc_color(arc, lv_color_white(), LV_PART_MAIN);
            lv_obj_set_style_arc_opa(arc, LV_OPA_10, LV_PART_MAIN);
            lv_obj_set_style_arc_width(arc, 9, LV_PART_INDICATOR);
            lv_obj_set_style_arc_color(arc, cols[i], LV_PART_INDICATOR);
            lv_obj_set_style_bg_opa(arc, LV_OPA_0, LV_PART_KNOB);
            lv_obj_set_style_pad_all(arc, 0, LV_PART_KNOB);
            gyro_arc_[i] = arc;

            gyro_val_[i] = make_label(arc, f.s18, color::text(), "0");
            lv_obj_center(gyro_val_[i]);
            lv_obj_t *n = make_label(arc, f.s14, cols[i], kNames[i]);
            lv_obj_align(n, LV_ALIGN_BOTTOM_MID, 0, 2);
        }

        chart_ = lv_chart_create(p);
        lv_obj_set_pos(chart_, 12, 134);
        lv_obj_set_size(chart_, 266, 118);
        lv_chart_set_type(chart_, LV_CHART_TYPE_LINE);
        lv_chart_set_update_mode(chart_, LV_CHART_UPDATE_MODE_SHIFT);
        lv_chart_set_point_count(chart_, kChartPoints);
        lv_chart_set_axis_range(chart_, LV_CHART_AXIS_PRIMARY_Y, -kGyroRange, kGyroRange);
        lv_chart_set_div_line_count(chart_, 3, 0);
        lv_obj_set_style_bg_color(chart_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(chart_, LV_OPA_20, 0);
        lv_obj_set_style_border_width(chart_, 0, 0);
        lv_obj_set_style_radius(chart_, 10, 0);
        lv_obj_set_style_line_color(chart_, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_line_opa(chart_, LV_OPA_10, LV_PART_MAIN);
        lv_obj_set_style_line_width(chart_, 2, LV_PART_ITEMS);
        lv_obj_set_style_width(chart_, 0, LV_PART_INDICATOR);
        lv_obj_set_style_height(chart_, 0, LV_PART_INDICATOR);
        for (int i = 0; i < 3; ++i) {
            series_[i] = lv_chart_add_series(chart_, cols[i], LV_CHART_AXIS_PRIMARY_Y);
            lv_chart_set_all_values(chart_, series_[i], 0);
        }
    }

    // ---------- Niveau à bulle ----------
    void build_level(lv_obj_t *body) {
        const Fonts &f = fonts();
        lv_obj_t *p = make_panel(body, 610, 8, 200, 264);
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_t *t = make_label(p, f.s18, color::text(), "Niveau");
        lv_obj_set_pos(t, 14, 10);

        level_c_ = {100, 112};
        lv_obj_t *ring = dot(p, 148, lv_color_black(), LV_OPA_20);
        lv_obj_set_style_border_color(ring, color::muted(), 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        center_at(ring, level_c_.x, level_c_.y);
        lv_obj_t *target = dot(p, 40, lv_color_black(), LV_OPA_0);
        lv_obj_set_style_border_color(target, color::good(), 0);
        lv_obj_set_style_border_width(target, 2, 0);
        lv_obj_set_style_border_opa(target, LV_OPA_60, 0);
        center_at(target, level_c_.x, level_c_.y);
        cross_[0][0] = {pv(level_c_.x - 70), pv(level_c_.y)};
        cross_[0][1] = {pv(level_c_.x + 70), pv(level_c_.y)};
        cross_[1][0] = {pv(level_c_.x), pv(level_c_.y - 70)};
        cross_[1][1] = {pv(level_c_.x), pv(level_c_.y + 70)};
        for (auto &c : cross_) lv_line_set_points(line(p, color::muted(), 1, LV_OPA_40), c, 2);

        bubble_ = dot(p, 30, color::good(), LV_OPA_90);
        lv_obj_set_style_bg_grad_color(bubble_, lv_color_hex(0x15803D), 0);
        lv_obj_set_style_bg_grad_dir(bubble_, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_color(bubble_, lv_color_white(), 0);
        lv_obj_set_style_border_width(bubble_, 2, 0);
        lv_obj_set_style_border_opa(bubble_, LV_OPA_60, 0);
        center_at(bubble_, level_c_.x, level_c_.y);

        roll_ = make_label(p, f.s14, color::text(), "-");
        lv_obj_set_pos(roll_, 14, 192);
        pitch_ = make_label(p, f.s14, color::text(), "-");
        lv_obj_set_pos(pitch_, 14, 212);
        info_ = make_label(p, f.s14, color::muted(), "");
        lv_obj_set_pos(info_, 14, 236);
    }

    static void on_timer(lv_timer_t *t) { static_cast<MotionScreen *>(lv_timer_get_user_data(t))->refresh(); }

    void refresh() {
        const sensors::Motion m = sensors::motion();
        if (!m.valid) {
            lv_label_set_text(info_, "IMU absente");
            return;
        }
        const float a[3] = {m.ax, m.ay, m.az};
        const float g[3] = {m.gx, m.gy, m.gz};

        // Trièdre : chaque axe s'allonge proportionnellement à son accélération
        Vec2 sum = origin_;
        for (int i = 0; i < 3; ++i) {
            const float v = LV_CLAMP(-kAccelClampG, a[i], kAccelClampG) * kAccelScalePx;
            const Vec2 tip = {origin_.x + kDir[i].x * v, origin_.y + kDir[i].y * v};
            axis_pts_[i][0] = {pv(origin_.x), pv(origin_.y)};
            axis_pts_[i][1] = {pv(tip.x), pv(tip.y)};
            lv_line_set_points_mutable(axis_line_[i], axis_pts_[i], 2);
            center_at(axis_tip_[i], tip.x, tip.y);
            sum.x += kDir[i].x * v;
            sum.y += kDir[i].y * v;
            lv_label_set_text_fmt(accel_val_[i], "%c %+.2f g", "XYZ"[i], a[i]);
        }
        sum_pts_[0] = {pv(origin_.x), pv(origin_.y)};
        sum_pts_[1] = {pv(sum.x), pv(sum.y)};
        lv_line_set_points_mutable(sum_line_, sum_pts_, 2);
        center_at(sum_tip_, sum.x, sum.y);

        // Gyroscope : arcs symétriques, valeur au centre, courbes défilantes
        for (int i = 0; i < 3; ++i) {
            const int32_t v = LV_CLAMP(-kGyroRange, static_cast<int32_t>(lroundf(g[i])), kGyroRange);
            lv_arc_set_value(gyro_arc_[i], v);
            lv_label_set_text_fmt(gyro_val_[i], "%+ld", lroundf(g[i]));
            lv_chart_set_next_value(chart_, series_[i], v);
        }

        // Niveau : la bulle monte du côté haut, comme un vrai niveau
        const float right = a[kScreenRightAxis] * kScreenRightSign;
        const float up = a[kScreenUpAxis] * kScreenUpSign;
        constexpr float kMaxPx = 74 - 15;
        float bx = right / kBubbleFullScaleG * kMaxPx;
        float by = -up / kBubbleFullScaleG * kMaxPx;
        const float d = sqrtf(bx * bx + by * by);
        if (d > kMaxPx) {
            bx *= kMaxPx / d;
            by *= kMaxPx / d;
        }
        center_at(bubble_, level_c_.x + bx, level_c_.y + by);

        const float roll = atan2f(m.ay, m.az) * 57.2958f;
        const float pitch = atan2f(-m.ax, sqrtf(m.ay * m.ay + m.az * m.az)) * 57.2958f;
        const bool level = fabsf(roll) < 2.0f && fabsf(pitch) < 2.0f;
        lv_obj_set_style_bg_color(bubble_, level ? color::good() : color::warn(), 0);
        lv_obj_set_style_bg_grad_color(bubble_, level ? lv_color_hex(0x15803D) : lv_color_hex(0xB45309), 0);
        lv_label_set_text_fmt(roll_, "Roulis   %+6.1f°", roll);
        lv_label_set_text_fmt(pitch_, "Tangage %+6.1f°", pitch);
        const float norm = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (m.calibrating) {
            lv_label_set_text(info_, "Calibration…");
        } else {
            lv_label_set_text_fmt(info_, "|a| %.2f g  " LV_SYMBOL_BULLET "  %.0f Hz", norm, m.rate_hz);
        }
    }

    lv_timer_t *timer_ = nullptr;
    Vec2 origin_ = {};
    lv_point_precise_t ref_pts_[3][2] = {};
    lv_point_precise_t axis_pts_[3][2] = {};
    lv_point_precise_t sum_pts_[2] = {};
    lv_obj_t *axis_line_[3] = {};
    lv_obj_t *axis_tip_[3] = {};
    lv_obj_t *sum_line_ = nullptr;
    lv_obj_t *sum_tip_ = nullptr;
    lv_obj_t *accel_val_[3] = {};

    lv_obj_t *gyro_arc_[3] = {};
    lv_obj_t *gyro_val_[3] = {};
    lv_obj_t *chart_ = nullptr;
    lv_chart_series_t *series_[3] = {};

    Vec2 level_c_ = {};
    lv_point_precise_t cross_[2][2] = {};
    lv_obj_t *bubble_ = nullptr;
    lv_obj_t *roll_ = nullptr;
    lv_obj_t *pitch_ = nullptr;
    lv_obj_t *info_ = nullptr;
};

}  // namespace

Screen *create_motion_screen() { return new MotionScreen(); }

}  // namespace ui
