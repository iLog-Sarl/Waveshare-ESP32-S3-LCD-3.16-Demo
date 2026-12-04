#include "weather_icon.h"

#include "theme.h"

namespace ui {
namespace {

using weather::Icon;

// Les dimensions sont pensées pour une zone de 170 px et mises à l'échelle.
struct Geo {
    int32_t s;
    int32_t operator()(int32_t v) const { return v * s / 170; }
};

lv_obj_t *circle(lv_obj_t *p, int32_t cx, int32_t cy, int32_t d, uint32_t hex, lv_opa_t opa = LV_OPA_COVER) {
    lv_obj_t *o = make_box(p);
    lv_obj_set_size(o, d, d);
    lv_obj_set_pos(o, cx - d / 2, cy - d / 2);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(hex), 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    return o;
}

lv_obj_t *pill(lv_obj_t *p, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t hex, lv_opa_t opa = LV_OPA_COVER) {
    lv_obj_t *o = make_box(p);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(hex), 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    return o;
}

void free_user_data(lv_event_t *e) {
    lv_obj_t *o = static_cast<lv_obj_t *>(lv_event_get_target(e));
    lv_free(lv_obj_get_user_data(o));
    lv_obj_set_user_data(o, nullptr);
}

// Mémoire liée à la vie d'un objet (libérée à sa suppression)
void *owned_alloc(lv_obj_t *owner, size_t size) {
    void *mem = lv_malloc_zeroed(size);
    lv_obj_set_user_data(owner, mem);
    lv_obj_add_event_cb(owner, free_user_data, LV_EVENT_DELETE, nullptr);
    return mem;
}

void anim(void *var, lv_anim_exec_xcb_t cb, int32_t from, int32_t to, uint32_t ms, uint32_t delay = 0,
          bool reverse = false, lv_anim_path_cb_t path = lv_anim_path_linear) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, var);
    lv_anim_set_exec_cb(&a, cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    if (reverse) lv_anim_set_reverse_duration(&a, ms);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, path);
    lv_anim_start(&a);
}

void set_x(void *o, int32_t v) { lv_obj_set_x(static_cast<lv_obj_t *>(o), v); }
void set_y(void *o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t *>(o), v); }
void set_opa(void *o, int32_t v) { lv_obj_set_style_opa(static_cast<lv_obj_t *>(o), static_cast<lv_opa_t>(v), 0); }

// --- Soleil : noyau en dégradé, halo qui respire, 8 rayons qui tournent ---

struct Rays {
    lv_obj_t *line[8];
    lv_point_precise_t pts[8][2];
    int32_t cx, cy, r_in, r_long, r_short;
};

void rays_exec(void *var, int32_t angle10) {
    auto *r = static_cast<Rays *>(lv_obj_get_user_data(static_cast<lv_obj_t *>(var)));
    if (!r) return;
    const int32_t wobble = (lv_trigo_sin(static_cast<int16_t>((angle10 * 3 / 10) % 360)) * 3) >> LV_TRIGO_SHIFT;
    for (int i = 0; i < 8; ++i) {
        const int16_t a = static_cast<int16_t>((angle10 / 10 + i * 45) % 360);
        const int32_t s = lv_trigo_sin(a), c = lv_trigo_sin(static_cast<int16_t>((a + 90) % 360));
        const int32_t r_out = (i % 2 ? r->r_short : r->r_long) + (i % 2 ? 0 : wobble);
        r->pts[i][0].x = r->cx + ((c * r->r_in) >> LV_TRIGO_SHIFT);
        r->pts[i][0].y = r->cy + ((s * r->r_in) >> LV_TRIGO_SHIFT);
        r->pts[i][1].x = r->cx + ((c * r_out) >> LV_TRIGO_SHIFT);
        r->pts[i][1].y = r->cy + ((s * r_out) >> LV_TRIGO_SHIFT);
        lv_line_set_points_mutable(r->line[i], r->pts[i], 2);
    }
}

void build_sun(lv_obj_t *p, Geo g, int32_t cx, int32_t cy, int32_t r) {
    lv_obj_t *halo = circle(p, cx, cy, r * 3, 0xFDB813, LV_OPA_20);
    anim(halo, set_opa, LV_OPA_40, LV_OPA_COVER, 1600, 0, true, lv_anim_path_ease_in_out);

    lv_obj_t *box = make_box(p);
    lv_obj_set_size(box, g.s, g.s);
    auto *rays = static_cast<Rays *>(owned_alloc(box, sizeof(Rays)));
    rays->cx = cx;
    rays->cy = cy;
    rays->r_in = r * 125 / 100;
    rays->r_long = r * 175 / 100;
    rays->r_short = r * 150 / 100;
    for (auto &line : rays->line) {
        line = lv_line_create(box);
        lv_obj_set_style_line_width(line, LV_MAX(3, r / 6), 0);
        lv_obj_set_style_line_color(line, lv_color_hex(0xFDB813), 0);
        lv_obj_set_style_line_rounded(line, true, 0);
    }
    rays_exec(box, 0);
    anim(box, rays_exec, 0, 3599, 14000);

    lv_obj_t *core = circle(p, cx, cy, r * 2, 0xFFE082);
    lv_obj_set_style_bg_grad_color(core, lv_color_hex(0xFF9800), 0);
    lv_obj_set_style_bg_grad_dir(core, LV_GRAD_DIR_VER, 0);
}

// --- Lune : disque, cratères, halo ; étoiles qui scintillent ---

void build_moon(lv_obj_t *p, Geo g, int32_t cx, int32_t cy, int32_t r, bool stars) {
    if (stars) {
        static const int16_t kStars[][2] = {{20, 30}, {150, 22}, {140, 120}, {28, 128}, {92, 12}, {160, 74}};
        for (size_t i = 0; i < 6; ++i) {
            lv_obj_t *st = circle(p, g(kStars[i][0]), g(kStars[i][1]), LV_MAX(3, g(5)), 0xFFFFFF);
            anim(st, set_opa, LV_OPA_10, LV_OPA_COVER, 700 + i * 230, i * 150, true, lv_anim_path_ease_in_out);
        }
    }
    lv_obj_t *halo = circle(p, cx, cy, r * 3, 0xC7D2FE, LV_OPA_20);
    anim(halo, set_opa, LV_OPA_30, LV_OPA_80, 2200, 0, true, lv_anim_path_ease_in_out);
    lv_obj_t *disc = circle(p, cx, cy, r * 2, 0xF1F5F9);
    lv_obj_set_style_bg_grad_color(disc, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_bg_grad_dir(disc, LV_GRAD_DIR_VER, 0);
    circle(p, cx - r / 3, cy - r / 4, r / 2, 0xB6C2D2, LV_OPA_70);
    circle(p, cx + r / 3, cy + r / 3, r / 3, 0xB6C2D2, LV_OPA_70);
    circle(p, cx + r / 4, cy - r / 2, r / 5, 0xB6C2D2, LV_OPA_70);
}

// --- Nuage : quatre formes de même couleur, qui dérivent lentement ---

lv_obj_t *build_cloud(lv_obj_t *p, int32_t x, int32_t y, int32_t w, uint32_t hex, uint32_t drift_ms) {
    lv_obj_t *c = make_box(p);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_size(c, w, w * 62 / 100);
    pill(c, 0, w * 36 / 100, w, w * 26 / 100, hex);
    circle(c, w * 27 / 100, w * 40 / 100, w * 42 / 100, hex);
    circle(c, w * 54 / 100, w * 30 / 100, w * 56 / 100, hex);
    circle(c, w * 76 / 100, w * 42 / 100, w * 38 / 100, hex);
    if (drift_ms) anim(c, set_x, x - w / 20, x + w / 14, drift_ms, 0, true, lv_anim_path_ease_in_out);
    return c;
}

// --- Précipitations ---

void build_drops(lv_obj_t *p, Geo g, int count, int32_t y0, int32_t y1, uint32_t ms, int32_t len, uint32_t hex) {
    for (int i = 0; i < count; ++i) {
        const int32_t x = g(46) + i * g(80) / LV_MAX(1, count - 1);
        lv_obj_t *d = pill(p, x, y0, LV_MAX(3, g(5)), len, hex);
        const uint32_t delay = (i * 7 % count) * ms / count;
        anim(d, set_y, y0, y1, ms, delay, false, lv_anim_path_ease_in);
        anim(d, set_opa, LV_OPA_COVER, LV_OPA_0, ms, delay, false, lv_anim_path_ease_in);
    }
}

void build_flakes(lv_obj_t *p, Geo g, int32_t y0, int32_t y1) {
    for (int i = 0; i < 7; ++i) {
        const int32_t x = g(40) + i * g(15);
        lv_obj_t *f = circle(p, x, y0, LV_MAX(5, g(9)), 0xFFFFFF);
        const uint32_t ms = 1900 + (i % 3) * 350;
        const uint32_t delay = (i * 3 % 7) * 300;
        anim(f, set_y, y0, y1, ms, delay, false, lv_anim_path_linear);
        anim(f, set_x, x - g(6), x + g(6), 700 + i * 60, delay, true, lv_anim_path_ease_in_out);
        anim(f, set_opa, LV_OPA_COVER, LV_OPA_0, ms, delay, false, lv_anim_path_ease_in);
    }
}

// --- Éclair : ligne brisée jaune, double flash ---

void bolt_exec(void *var, int32_t v) {
    lv_opa_t opa = LV_OPA_0;
    if (v < 60) opa = LV_OPA_COVER;
    else if (v < 120) opa = LV_OPA_30;
    else if (v < 200) opa = LV_OPA_COVER;
    lv_obj_set_style_opa(static_cast<lv_obj_t *>(var), opa, 0);
}

void build_bolt(lv_obj_t *p, Geo g) {
    lv_obj_t *bolt = lv_line_create(p);
    auto *pts = static_cast<lv_point_precise_t *>(owned_alloc(bolt, 4 * sizeof(lv_point_precise_t)));
    pts[0] = {g(92), g(88)};
    pts[1] = {g(74), g(122)};
    pts[2] = {g(94), g(122)};
    pts[3] = {g(78), g(160)};
    lv_line_set_points(bolt, pts, 4);
    lv_obj_set_style_line_width(bolt, LV_MAX(4, g(7)), 0);
    lv_obj_set_style_line_color(bolt, lv_color_hex(0xFACC15), 0);
    lv_obj_set_style_line_rounded(bolt, true, 0);
    anim(bolt, bolt_exec, 0, 1000, 2600);
}

// --- Brouillard : bandes qui ondulent ---

void build_fog(lv_obj_t *p, Geo g) {
    static const int16_t kBars[][2] = {{48, 118}, {72, 144}, {96, 104}, {120, 132}};  // y, largeur
    for (int i = 0; i < 4; ++i) {
        const int32_t w = g(kBars[i][1]);
        const int32_t x = (g.s - w) / 2 + (i % 2 ? g(8) : -g(8));
        lv_obj_t *bar = pill(p, x, g(kBars[i][0]), w, LV_MAX(6, g(11)), 0xCBD5E1, LV_OPA_80);
        anim(bar, set_x, x - g(10), x + g(10), 2000 + i * 450, i * 200, true, lv_anim_path_ease_in_out);
    }
}

}  // namespace

lv_obj_t *weather_icon_create(lv_obj_t *parent, int32_t size) {
    lv_obj_t *icon = make_box(parent);
    lv_obj_set_size(icon, size, size);
    return icon;
}

void weather_icon_set(lv_obj_t *icon, Icon kind, bool is_day) {
    lv_obj_clean(icon);  // supprime aussi les animations des enfants
    const Geo g{lv_obj_get_width(icon)};

    switch (kind) {
        case Icon::Clear:
            if (is_day) build_sun(icon, g, g(85), g(85), g(44));
            else build_moon(icon, g, g(85), g(80), g(40), true);
            break;
        case Icon::PartlyCloudy:
            if (is_day) build_sun(icon, g, g(66), g(62), g(30));
            else build_moon(icon, g, g(70), g(58), g(30), true);
            build_cloud(icon, g(30), g(70), g(128), 0xF1F5F9, 3200);
            break;
        case Icon::Cloudy:
            build_cloud(icon, g(48), g(28), g(108), 0x94A3B8, 4200);
            build_cloud(icon, g(14), g(62), g(134), 0xE2E8F0, 3000);
            break;
        case Icon::Fog:
            build_cloud(icon, g(26), g(10), g(118), 0x94A3B8, 0);
            build_fog(icon, g);
            break;
        case Icon::Drizzle:
            build_drops(icon, g, 4, g(92), g(160), 1100, g(10), 0x93C5FD);
            build_cloud(icon, g(18), g(18), g(134), 0xCBD5E1, 3400);
            break;
        case Icon::Rain:
            build_drops(icon, g, 6, g(92), g(166), 700, g(18), 0x7DD3FC);
            build_cloud(icon, g(18), g(18), g(134), 0x94A3B8, 3000);
            break;
        case Icon::Snow:
            build_flakes(icon, g, g(96), g(166));
            build_cloud(icon, g(18), g(18), g(134), 0xE2E8F0, 3600);
            break;
        case Icon::Thunder:
            build_drops(icon, g, 4, g(96), g(166), 750, g(16), 0x7DD3FC);
            build_cloud(icon, g(18), g(14), g(134), 0x64748B, 2600);
            build_bolt(icon, g);
            break;
    }
}

void weather_gradient(Icon kind, bool is_day, lv_color_t &top, lv_color_t &bottom) {
    uint32_t t = 0x475569, b = 0x1E293B;
    if (!is_day && (kind == Icon::Clear || kind == Icon::PartlyCloudy)) {
        t = 0x1B1F4B; b = 0x070A1A;
    } else {
        switch (kind) {
            case Icon::Clear: t = 0x1E63C4; b = 0x0B2447; break;
            case Icon::PartlyCloudy: t = 0x2B5A9E; b = 0x13233F; break;
            case Icon::Cloudy: t = 0x475569; b = 0x1E293B; break;
            case Icon::Fog: t = 0x52606F; b = 0x252D38; break;
            case Icon::Drizzle:
            case Icon::Rain: t = 0x334E68; b = 0x121C2B; break;
            case Icon::Snow: t = 0x5B6B82; b = 0x1F2A3A; break;
            case Icon::Thunder: t = 0x3B2F6B; b = 0x120E24; break;
        }
        if (!is_day) {  // nuit : même teinte, plus sombre
            t = lv_color_to_u32(lv_color_darken(lv_color_hex(t), LV_OPA_40)) & 0xFFFFFF;
            b = lv_color_to_u32(lv_color_darken(lv_color_hex(b), LV_OPA_40)) & 0xFFFFFF;
        }
    }
    top = lv_color_hex(t);
    bottom = lv_color_hex(b);
}

}  // namespace ui
