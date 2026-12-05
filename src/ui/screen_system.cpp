// Tableau Système : valeurs internes de l'ESP32-S3, rafraîchies chaque seconde.
// Quatre pages pleine largeur (Processeur, Mémoire, Wi-Fi, Horloge & services) :
// la suivante s'affiche d'un coup toutes les 15 s, ou au clic. Un trait sous la page montre le
// temps restant. Le tableau reste 30 s sans action, soit deux pages : chaque
// passage reprend à la page qui suit la dernière vue.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <time.h>

#include <ws316_board.h>
#include "net/network.h"
#include "rssi_chart.h"
#include "sensors/sensors.h"
#include "theme.h"
#include "ui.h"

namespace ui {
namespace {

constexpr int kPages = 4;
constexpr uint32_t kPageMs = 15000;

// Géométrie d'une page (dans le corps de 820 × 280)
constexpr int32_t kPageX = 10, kPageY = 6, kPageW = 800, kPageH = 236;
constexpr int32_t kFieldY0 = 50, kFieldStep = 45;

const char *const kPageNames[kPages] = {"Processeur", "Mémoire", "Wi-Fi", "Horloge & services"};

const char *reset_reason_text(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON: return "mise sous tension";
        case ESP_RST_SW: return "logiciel";
        case ESP_RST_PANIC: return "plantage";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "chien de garde";
        case ESP_RST_DEEPSLEEP: return "réveil veille";
        case ESP_RST_BROWNOUT: return "baisse de tension";
        case ESP_RST_USB: return "USB";
        case ESP_RST_EXT: return "bouton RST";
        default: return "autre";
    }
}

const char *flash_mode_text(FlashMode_t m) {
    switch (m) {
        case FM_QIO: return "QIO";
        case FM_QOUT: return "QOUT";
        case FM_DIO: return "DIO";
        case FM_DOUT: return "DOUT";
        default: return "?";
    }
}

// Champ empilé : intitulé discret au-dessus, valeur en grand dessous.
lv_obj_t *make_field(lv_obj_t *page, int32_t x, int32_t y, int32_t w, const char *key) {
    const Fonts &f = fonts();
    lv_obj_t *k = make_label(page, f.s14, color::muted(), key);
    lv_obj_set_pos(k, x, y);
    lv_obj_t *v = make_label(page, f.s24, color::text(), "-");
    lv_obj_set_pos(v, x, y + 17);
    lv_obj_set_width(v, w);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    return v;
}

// Ligne de jauge : intitulé à gauche, valeur à droite, barre épaisse dessous.
struct Gauge {
    lv_obj_t *val;
    lv_obj_t *bar;
};

Gauge make_gauge(lv_obj_t *page, int32_t x, int32_t y, int32_t w, const char *key, lv_color_t c) {
    const Fonts &f = fonts();
    Gauge g;
    lv_obj_t *k = make_label(page, f.s18, color::muted(), key);
    lv_obj_set_pos(k, x, y + 4);
    g.val = make_label(page, f.s24, color::text(), "-");
    lv_obj_set_pos(g.val, x, y);
    lv_obj_set_width(g.val, w);
    lv_obj_set_style_text_align(g.val, LV_TEXT_ALIGN_RIGHT, 0);
    g.bar = lv_bar_create(page);
    lv_obj_set_size(g.bar, w, 14);
    lv_obj_set_pos(g.bar, x, y + 34);
    lv_bar_set_range(g.bar, 0, 1000);
    lv_obj_set_style_bg_color(g.bar, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(g.bar, LV_OPA_10, LV_PART_MAIN);
    lv_obj_set_style_bg_color(g.bar, c, LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(g.bar, 500, 0);
    return g;
}

void set_gauge(const Gauge &g, size_t used, size_t total) {
    lv_bar_set_value(g.bar, total ? static_cast<int32_t>(used * 1000ULL / total) : 0, LV_ANIM_ON);
}

class SystemScreen : public Screen {
  public:
    const char *title() const override { return "Système ESP32-S3"; }
    const char *symbol() const override { return LV_SYMBOL_SETTINGS; }

    void build(lv_obj_t *body) override {
        sketch_size_ = ESP.getSketchSize();
        sketch_total_ = sketch_size_ + ESP.getFreeSketchSpace();
        build_cpu(make_page(body, 0));
        build_memory(make_page(body, 1));
        build_wifi(make_page(body, 2));
        build_services(make_page(body, 3));
        build_footer(body);
        for (int i = 1; i < kPages; ++i) lv_obj_add_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        mark_page();
        // Signal Wi-Fi relevé chaque seconde, tableau affiché ou non : la courbe
        // est déjà remplie quand on arrive sur la page
        lv_timer_create(sample_rssi, 1000, this);
    }

    void on_show() override {
        // Un nouveau passage reprend à la page qui suit la dernière vue
        if (shown_) show_page((page_ + 1) % kPages);
        shown_ = true;
        refresh(page_);
        restart_progress();
    }

    void on_hide() override { progress_stop(progress_); }

    void on_click() override { next_page(); }

    void on_pause_changed() override { restart_progress(); }

    void tick_1s() override { refresh(page_); }

    // Chaque page est dessinée une fois, avec ses valeurs, puis retour à la première
    void prewarm() override {
        for (int i = 0; i < kPages; ++i) {
            for (int j = 0; j < kPages; ++j) {
                if (j == i) lv_obj_remove_flag(pages_[j], LV_OBJ_FLAG_HIDDEN);
                else lv_obj_add_flag(pages_[j], LV_OBJ_FLAG_HIDDEN);
            }
            refresh(i);
            lv_refr_now(nullptr);
        }
        // Encadré du point d'accès, avec tous les chiffres hexadécimaux de son nom
        lv_obj_remove_flag(pages_[2], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(pages_[kPages - 1], LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(ap_box_, LV_OBJ_FLAG_HIDDEN);
        label_set(ap_text_, "DémonstrateurESP32-ABCDEF0123456789\nPage de réglage : http://192.168.4.1");
        lv_refr_now(nullptr);
        lv_obj_add_flag(ap_box_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(pages_[2], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(pages_[kPages - 1], LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(pages_[page_], LV_OBJ_FLAG_HIDDEN);
    }

  private:
    // ---------- Pages ----------
    lv_obj_t *make_page(lv_obj_t *body, int idx) {
        lv_obj_t *p = make_panel(body, kPageX, kPageY, kPageW, kPageH);
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_t *t = make_label(p, fonts().s24, color::text(), kPageNames[idx]);
        lv_obj_set_pos(t, 24, 12);
        pages_[idx] = p;
        return p;
    }

    void build_footer(lv_obj_t *body) {
        const Fonts &f = fonts();
        // Temps restant avant la page suivante
        progress_ = make_progress(body, kPageX + 16, kPageY + kPageH + 5, kPageW - 32);

        // Noms des pages, la page affichée en clair
        lv_obj_t *row = make_box(body);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, 28, 0);
        lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -6);
        for (int i = 0; i < kPages; ++i) {
            names_[i] = make_label(row, f.s14, color::muted(), "");
            label_printf(names_[i], "%d  %s", i + 1, kPageNames[i]);
        }
    }

    void mark_page() {
        for (int i = 0; i < kPages; ++i) {
            lv_obj_set_style_text_color(names_[i], i == page_ ? color::accent() : color::muted(), 0);
        }
    }

    // Barre du temps restant avant la page suivante ; vide si l'affichage est figé
    void restart_progress() {
        if (auto_paused()) progress_reset(progress_);
        else progress_run(progress_, kPageMs, page_timeout, this);
    }

    // Fin de la barre : page suivante, sauf si le tableau va changer (barre pleine)
    static void page_timeout(lv_anim_t *a) {
        auto *self = static_cast<SystemScreen *>(lv_anim_get_user_data(a));
        if (screen_change_imminent()) return;
        self->next_page();
    }

    // Toute la page change d'un coup : faire glisser la page entière (800 × 236)
    // demandait de la redessiner à chaque image, et c'était saccadé.
    void show_page(int page) {
        lv_obj_add_flag(pages_[page_], LV_OBJ_FLAG_HIDDEN);
        page_ = page;
        lv_obj_remove_flag(pages_[page_], LV_OBJ_FLAG_HIDDEN);
        mark_page();
        Serial.printf("[ui] page : %s\n", kPageNames[page_]);
    }

    static void sample_rssi(lv_timer_t *t) {
        auto *self = static_cast<SystemScreen *>(lv_timer_get_user_data(t));
        const net::Status st = net::status();
        rssi_chart_push(self->rssi_chart_, st.state == net::State::Connected, st.rssi);
    }

    void next_page() {
        refresh((page_ + 1) % kPages);
        show_page((page_ + 1) % kPages);
        restart_progress();
    }

    void refresh(int page) {
        switch (page) {
            case 0: refresh_cpu(); break;
            case 1: refresh_memory(); break;
            case 2: refresh_wifi(); break;
            default: refresh_services(); break;
        }
    }

    // ---------- Page 1 : processeur ----------
    void build_cpu(lv_obj_t *p) {
        const Fonts &f = fonts();
        temp_arc_ = lv_arc_create(p);
        lv_obj_set_size(temp_arc_, 176, 176);
        lv_obj_set_pos(temp_arc_, 50, 48);
        lv_obj_remove_flag(temp_arc_, LV_OBJ_FLAG_CLICKABLE);
        lv_arc_set_range(temp_arc_, 0, 900);  // 0..90 °C, au dixième
        lv_arc_set_bg_angles(temp_arc_, 135, 45);
        lv_obj_set_style_arc_width(temp_arc_, 16, LV_PART_MAIN);
        lv_obj_set_style_arc_color(temp_arc_, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(temp_arc_, LV_OPA_10, LV_PART_MAIN);
        lv_obj_set_style_arc_width(temp_arc_, 16, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(temp_arc_, LV_OPA_0, LV_PART_KNOB);
        lv_obj_set_style_pad_all(temp_arc_, 0, LV_PART_KNOB);
        temp_val_ = make_label(temp_arc_, f.s36, color::text(), "-");
        lv_obj_align(temp_val_, LV_ALIGN_CENTER, 0, -8);
        lv_obj_t *cap = make_label(temp_arc_, f.s18, color::muted(), "°C puce");
        lv_obj_align(cap, LV_ALIGN_CENTER, 0, 26);

        esp_chip_info_t chip;
        esp_chip_info(&chip);
        constexpr int32_t x1 = 290, x2 = 550, w = 230;
        lv_obj_t *model = make_field(p, x1, kFieldY0, w, "Puce");
        label_printf(model, "%s rév. %d.%d", ESP.getChipModel(), chip.revision / 100, chip.revision % 100);
        lv_obj_t *cores = make_field(p, x2, kFieldY0, w, "Cœurs");
        label_printf(cores, "%d × %lu MHz", chip.cores, static_cast<unsigned long>(ESP.getCpuFreqMHz()));
        uptime_ = make_field(p, x1, kFieldY0 + kFieldStep, w, "En marche depuis");
        tasks_ = make_field(p, x2, kFieldY0 + kFieldStep, w, "Tâches FreeRTOS");
        lv_obj_t *reset = make_field(p, x1, kFieldY0 + 2 * kFieldStep, w, "Dernier redémarrage");
        label_set(reset, reset_reason_text(esp_reset_reason()));
        lv_obj_t *radio = make_field(p, x2, kFieldY0 + 2 * kFieldStep, w, "Radio");
        label_set(radio, (chip.features & CHIP_FEATURE_BLE) ? "Wi-Fi " LV_SYMBOL_BULLET " BLE 5" : "Wi-Fi");
        lv_obj_t *ver = make_field(p, x1, kFieldY0 + 3 * kFieldStep, w, "Arduino " LV_SYMBOL_BULLET " IDF");
        label_printf(ver, "%d.%d.%d " LV_SYMBOL_BULLET " %d.%d.%d", ESP_ARDUINO_VERSION_MAJOR,
                              ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH, ESP_IDF_VERSION_MAJOR,
                              ESP_IDF_VERSION_MINOR, ESP_IDF_VERSION_PATCH);
        lv_obj_t *lvgl = make_field(p, x2, kFieldY0 + 3 * kFieldStep, w, "LVGL");
        label_printf(lvgl, "%d.%d.%d", lv_version_major(), lv_version_minor(), lv_version_patch());
    }

    void refresh_cpu() {
        const float t = temperatureRead();
        lv_arc_set_value(temp_arc_, static_cast<int32_t>(t * 10));
        const lv_color_t c = t < 50 ? color::good() : t < 70 ? color::warn() : color::bad();
        lv_obj_set_style_arc_color(temp_arc_, c, LV_PART_INDICATOR);
        label_printf(temp_val_, "%.1f", t);

        const uint64_t s = esp_timer_get_time() / 1000000ULL;
        const unsigned d = s / 86400, h = (s / 3600) % 24, m = (s / 60) % 60, sec = s % 60;
        if (d) label_printf(uptime_, "%u j %02u:%02u:%02u", d, h, m, sec);
        else label_printf(uptime_, "%02u:%02u:%02u", h, m, sec);
        label_printf(tasks_, "%u", static_cast<unsigned>(uxTaskGetNumberOfTasks()));
    }

    // ---------- Page 2 : mémoire ----------
    void build_memory(lv_obj_t *p) {
        constexpr int32_t gx = 24, gw = 440, fx = 510, fw = 270;
        sram_ = make_gauge(p, gx, 50, gw, "SRAM interne", color::accent());
        psram_ = make_gauge(p, gx, 110, gw, "PSRAM octale", lv_color_hex(0xA78BFA));
        app_ = make_gauge(p, gx, 170, gw, "Programme", color::warn());

        lv_obj_t *flash = make_field(p, fx, kFieldY0, fw, "Flash");
        label_printf(flash, "%lu Mo %s %lu MHz", static_cast<unsigned long>(ESP.getFlashChipSize() >> 20),
                              flash_mode_text(ESP.getFlashChipMode()),
                              static_cast<unsigned long>(ESP.getFlashChipSpeed() / 1000000));
        largest_ = make_field(p, fx, kFieldY0 + kFieldStep, fw, "Plus grand bloc libre (SRAM)");
        min_free_ = make_field(p, fx, kFieldY0 + 2 * kFieldStep, fw, "Minimum libre atteint (SRAM)");
        lvgl_stack_ = make_field(p, fx, kFieldY0 + 3 * kFieldStep, fw, "Pile libre tâche LVGL");
    }

    void refresh_memory() {
        const size_t s_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
        const size_t s_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        label_printf(sram_.val, "%u / %u Ko", static_cast<unsigned>((s_total - s_free) / 1024),
                              static_cast<unsigned>(s_total / 1024));
        set_gauge(sram_, s_total - s_free, s_total);

        const size_t p_total = ESP.getPsramSize();
        const size_t p_free = ESP.getFreePsram();
        label_printf(psram_.val, "%.2f / %.1f Mo", (p_total - p_free) / 1048576.0f, p_total / 1048576.0f);
        set_gauge(psram_, p_total - p_free, p_total);

        label_printf(app_.val, "%.2f / %.2f Mo", sketch_size_ / 1048576.0f, sketch_total_ / 1048576.0f);
        set_gauge(app_, sketch_size_, sketch_total_);

        label_printf(largest_, "%u Ko",
                              static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        label_printf(min_free_, "%u Ko",
                              static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
        TaskHandle_t lvgl = xTaskGetHandle("lvgl");
        if (lvgl) {
            label_printf(lvgl_stack_, "%u o", static_cast<unsigned>(uxTaskGetStackHighWaterMark(lvgl)));
        }
    }

    // ---------- Page 3 : Wi-Fi, avec la courbe du signal ----------
    void build_wifi(lv_obj_t *p) {
        // Barres de signal Wi-Fi, en haut à droite
        lv_obj_t *bars = make_box(p);
        lv_obj_set_size(bars, 4 * 14, 30);
        lv_obj_align(bars, LV_ALIGN_TOP_RIGHT, -24, 12);
        for (int i = 0; i < 4; ++i) {
            signal_[i] = make_box(bars);
            lv_obj_set_size(signal_[i], 9, 9 + i * 7);
            lv_obj_align(signal_[i], LV_ALIGN_BOTTOM_LEFT, i * 14, 0);
            lv_obj_set_style_radius(signal_[i], 2, 0);
            lv_obj_set_style_bg_opa(signal_[i], LV_OPA_COVER, 0);
        }

        constexpr int32_t x1 = 24, w = 260;
        ssid_ = make_field(p, x1, kFieldY0, w, "Réseau");
        rssi_ = make_field(p, x1, kFieldY0 + kFieldStep, w, "Signal");
        ip_ = make_field(p, x1, kFieldY0 + 2 * kFieldStep, w, "Adresse IP");
        mac_ = make_field(p, x1, kFieldY0 + 3 * kFieldStep, w, "Adresse MAC");

        // Courbe du signal à droite, alignée sur les champs
        constexpr int32_t cx = 296, cy = kFieldY0 - 6;
        lv_obj_t *cap = make_label(p, fonts().s14, color::muted(), "Réception (dBm), 2 dernières minutes");
        lv_obj_set_pos(cap, cx + 40, 22);
        constexpr int32_t cw = kPageW - 16 - cx, ch = kPageH - cy - 4;
        rssi_chart_ = rssi_chart_create(p, cx, cy, cw, ch);

        // Point d'accès ouvert : encadré par-dessus la courbe (le nom ne tient pas
        // dans le champ « Réseau »)
        constexpr int32_t bw = 440, bh = 124;
        ap_box_ = make_panel(p, cx + (cw - bw) / 2, cy + (ch - bh) / 2, bw, bh);
        lv_obj_set_style_border_color(ap_box_, color::accent(), 0);
        lv_obj_set_style_bg_opa(ap_box_, LV_OPA_COVER, 0);  // la courbe ne transparaît pas
        lv_obj_t *title = make_label(ap_box_, fonts().s18, color::accent(), LV_SYMBOL_WIFI "  Point d'accès WiFi ouvert");
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 2);
        ap_text_ = make_label(ap_box_, fonts().s18, color::text(), "");
        lv_obj_set_style_text_align(ap_text_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(ap_text_, LV_ALIGN_TOP_MID, 0, 36);
        lv_obj_add_flag(ap_box_, LV_OBJ_FLAG_HIDDEN);
    }

    void refresh_wifi() {
        const net::Status st = net::status();
        int level = 0;
        switch (st.state) {
            case net::State::Connected:
                label_set(ssid_, st.ssid);
                label_printf(rssi_, "%d dBm", st.rssi);
                level = st.rssi > -55 ? 4 : st.rssi > -67 ? 3 : st.rssi > -75 ? 2 : 1;
                break;
            case net::State::AccessPoint:
                label_set(ssid_, st.ssid[0] ? st.ssid : "non configuré");
                label_set(rssi_, "point d'accès");
                label_printf(ap_text_, "%s\nPage de réglage : http://%s", st.ap_ssid, st.ip);
                break;
            case net::State::Connecting:
                label_printf(ssid_, "%s…", st.ssid);
                label_set(rssi_, "connexion");
                break;
        }
        if ((st.state == net::State::AccessPoint) == lv_obj_has_flag(ap_box_, LV_OBJ_FLAG_HIDDEN)) {
            if (st.state == net::State::AccessPoint) lv_obj_remove_flag(ap_box_, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(ap_box_, LV_OBJ_FLAG_HIDDEN);
        }
        for (int i = 0; i < 4; ++i) {
            lv_obj_set_style_bg_color(signal_[i], i < level ? color::good() : color::border(), 0);
        }
        label_set(ip_, st.ip[0] ? st.ip : "-");
        if (st.mac[0]) {
            label_set(mac_, st.mac);
        } else {
            const uint64_t m = ESP.getEfuseMac();
            label_printf(mac_, "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)(m & 0xFF),
                                  (unsigned)((m >> 8) & 0xFF), (unsigned)((m >> 16) & 0xFF),
                                  (unsigned)((m >> 24) & 0xFF), (unsigned)((m >> 32) & 0xFF),
                                  (unsigned)((m >> 40) & 0xFF));
        }
    }

    // ---------- Page 4 : horloge, services réseau, alimentation ----------
    void build_services(lv_obj_t *p) {
        constexpr int32_t x1 = 24, w = 400;
        rtc_ = make_field(p, x1, kFieldY0, w, "Horloge PCF85063");
        ntp_ = make_field(p, x1, kFieldY0 + kFieldStep, w, "Heure réseau (NTP)");
        weather_ = make_field(p, x1, kFieldY0 + 2 * kFieldStep, w, "Relevés Open-Meteo");
        vsys_ = make_field(p, x1, kFieldY0 + 3 * kFieldStep, w, "Tension système");
        build_clock(p);
    }

    // Horloge à aiguilles à droite (heure locale), aiguille des secondes en rouge.
    // Cadran : lv_scale (graduations et chiffres, police bitmap intégrée, moins
    // coûteuse à dessiner que TrueType). Aiguilles : lignes posées sur la page,
    // chacune dans son propre cadre serré. (Les aiguilles de lv_scale partent du
    // coin du cadran : chaque seconde, tout le cadran était redessiné, ~290 ms
    // de rendu qui faisaient décaler l'image.)
    static constexpr int32_t kDial = 212;
    static constexpr int32_t kDialX = 506, kDialY = (kPageH - kDial) / 2;
    static constexpr int32_t kDialCx = kDialX + kDial / 2, kDialCy = kDialY + kDial / 2;

    struct Hand {
        lv_obj_t *line = nullptr;
        lv_point_precise_t pts[2] = {};
        int32_t len = 0, tail = 0;
        int32_t angle = -1;  // degrés, 0 = midi, sens horaire
    };

    void build_clock(lv_obj_t *p) {
        clock_ = lv_scale_create(p);
        lv_obj_set_size(clock_, kDial, kDial);
        lv_obj_set_pos(clock_, kDialX, kDialY);
        lv_scale_set_mode(clock_, LV_SCALE_MODE_ROUND_INNER);
        lv_obj_set_style_bg_color(clock_, lv_color_hex(0x0F172A), 0);
        lv_obj_set_style_bg_opa(clock_, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(clock_, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_arc_color(clock_, color::border(), LV_PART_MAIN);
        lv_obj_set_style_arc_width(clock_, 2, LV_PART_MAIN);

        lv_scale_set_label_show(clock_, true);
        lv_scale_set_total_tick_count(clock_, 61);
        lv_scale_set_major_tick_every(clock_, 5);
        static const char *const kHours[] = {"12", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", nullptr};
        lv_scale_set_text_src(clock_, const_cast<const char **>(kHours));
        lv_obj_set_style_text_font(clock_, &lv_font_montserrat_16, LV_PART_INDICATOR);
        lv_obj_set_style_text_color(clock_, color::text(), LV_PART_INDICATOR);
        lv_obj_set_style_line_color(clock_, color::text(), LV_PART_INDICATOR);
        lv_obj_set_style_length(clock_, 10, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(clock_, 3, LV_PART_INDICATOR);
        lv_obj_set_style_line_color(clock_, color::muted(), LV_PART_ITEMS);
        lv_obj_set_style_length(clock_, 5, LV_PART_ITEMS);
        lv_obj_set_style_line_width(clock_, 1, LV_PART_ITEMS);
        lv_scale_set_range(clock_, 0, 60);
        lv_scale_set_angle_range(clock_, 360);
        lv_scale_set_rotation(clock_, 270);

        make_hand(p, hour_hand_, 52, 0, 6, color::text());
        make_hand(p, min_hand_, 78, 0, 4, color::text());
        make_hand(p, sec_hand_, 86, 18, 2, color::bad());
        lv_obj_t *hub = make_box(p);
        lv_obj_set_size(hub, 12, 12);
        lv_obj_set_pos(hub, kDialCx - 6, kDialCy - 6);
        lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(hub, color::bad(), 0);
        lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);
    }

    void make_hand(lv_obj_t *p, Hand &h, int32_t len, int32_t tail, int32_t width, lv_color_t c) {
        h.len = len;
        h.tail = tail;
        h.line = lv_line_create(p);
        lv_obj_set_style_line_width(h.line, width, 0);
        lv_obj_set_style_line_rounded(h.line, true, 0);
        lv_obj_set_style_line_color(h.line, c, 0);
        lv_obj_add_flag(h.line, LV_OBJ_FLAG_HIDDEN);  // jusqu'à ce que l'heure soit connue
    }

    // Place l'aiguille : le cadre de la ligne va du talon à la pointe, et seul
    // ce rectangle (ancien et nouveau) est redessiné.
    static void set_hand(Hand &h, int32_t angle) {
        if (angle == h.angle) return;
        h.angle = angle;
        const int32_t s = lv_trigo_sin(static_cast<int16_t>(angle));
        const int32_t c = lv_trigo_cos(static_cast<int16_t>(angle));
        const int32_t x1 = kDialCx + ((h.len * s) >> LV_TRIGO_SHIFT);
        const int32_t y1 = kDialCy - ((h.len * c) >> LV_TRIGO_SHIFT);
        const int32_t x0 = kDialCx - ((h.tail * s) >> LV_TRIGO_SHIFT);
        const int32_t y0 = kDialCy + ((h.tail * c) >> LV_TRIGO_SHIFT);
        const int32_t ox = LV_MIN(x0, x1), oy = LV_MIN(y0, y1);
        h.pts[0].x = x0 - ox;
        h.pts[0].y = y0 - oy;
        h.pts[1].x = x1 - ox;
        h.pts[1].y = y1 - oy;
        lv_line_set_points_mutable(h.line, h.pts, 2);
        lv_obj_set_pos(h.line, ox, oy);
        lv_obj_remove_flag(h.line, LV_OBJ_FLAG_HIDDEN);
    }

    void refresh_clock() {
        const time_t now = time(nullptr);
        if (now < 1700000000) return;  // pas encore à l'heure : aiguilles masquées
        struct tm t;
        localtime_r(&now, &t);
        set_hand(hour_hand_, (t.tm_hour % 12) * 30 + t.tm_min / 2);
        set_hand(min_hand_, t.tm_min * 6 + t.tm_sec / 10);
        set_hand(sec_hand_, t.tm_sec * 6);
    }

    void refresh_services() {
        refresh_clock();
        const net::Status st = net::status();
        const float v = analogReadMilliVolts(ws316::board::kVsysAdcPin) * ws316::board::kVsysDivider / 1000.0f;
        label_printf(vsys_, "%.2f V", v);

        const sensors::Clock c = sensors::clock();
        if (!c.present) {
            label_set(rtc_, "absente");
        } else if (!c.valid) {
            label_set(rtc_, "pas à l'heure");
        } else {
            struct tm t;
            localtime_r(&c.utc, &t);
            label_printf(rtc_, "%02d.%02d.%04d %02d:%02d:%02d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900,
                                  t.tm_hour, t.tm_min, t.tm_sec);
        }

        label_printf(weather_, "%lu réussi(s), %lu échec(s)", static_cast<unsigned long>(st.weather_ok),
                              static_cast<unsigned long>(st.weather_fail));
        label_set(ntp_, st.time_synced ? "synchronisée" : "en attente");
    }

    int page_ = 0;
    bool shown_ = false;
    lv_obj_t *pages_[kPages] = {};
    lv_obj_t *names_[kPages] = {};
    lv_obj_t *progress_ = nullptr;

    size_t sketch_size_ = 0;
    size_t sketch_total_ = 0;

    lv_obj_t *temp_arc_ = nullptr;
    lv_obj_t *temp_val_ = nullptr;
    lv_obj_t *uptime_ = nullptr;
    lv_obj_t *tasks_ = nullptr;

    Gauge sram_ = {};
    Gauge psram_ = {};
    Gauge app_ = {};
    lv_obj_t *largest_ = nullptr;
    lv_obj_t *min_free_ = nullptr;
    lv_obj_t *lvgl_stack_ = nullptr;

    lv_obj_t *signal_[4] = {};
    lv_obj_t *ssid_ = nullptr;
    lv_obj_t *rssi_ = nullptr;
    lv_obj_t *ip_ = nullptr;
    lv_obj_t *mac_ = nullptr;
    lv_obj_t *rssi_chart_ = nullptr;
    lv_obj_t *ap_box_ = nullptr;   // point d'accès ouvert
    lv_obj_t *ap_text_ = nullptr;
    lv_obj_t *vsys_ = nullptr;
    lv_obj_t *rtc_ = nullptr;
    lv_obj_t *weather_ = nullptr;
    lv_obj_t *ntp_ = nullptr;

    lv_obj_t *clock_ = nullptr;
    Hand hour_hand_;
    Hand min_hand_;
    Hand sec_hand_;
};

}  // namespace

Screen *create_system_screen() { return new SystemScreen(); }

}  // namespace ui
