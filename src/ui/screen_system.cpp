// Tableau Système : valeurs internes de l'ESP32-S3, rafraîchies chaque seconde.
// Trois pages pleine largeur (Processeur, Mémoire, Liaisons) : la suivante glisse
// toutes les 15 s, ou au clic. Un trait sous la page montre le temps restant.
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
#include "sensors/sensors.h"
#include "theme.h"
#include "ui.h"

namespace ui {
namespace {

constexpr int kPages = 3;
constexpr int kPageSeconds = 15;
constexpr uint32_t kSlideMs = 450;

// Géométrie d'une page (dans le corps de 820 × 280)
constexpr int32_t kPageX = 10, kPageY = 6, kPageW = 800, kPageH = 236;
constexpr int32_t kFieldY0 = 50, kFieldStep = 45;

const char *const kPageNames[kPages] = {"Processeur", "Mémoire", "Liaisons"};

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
        build_link(make_page(body, 2));
        build_footer(body);
        for (int i = 1; i < kPages; ++i) lv_obj_add_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        mark_page();
    }

    void on_show() override {
        seconds_ = 0;
        refresh(page_);
        start_progress();
    }

    void on_hide() override { lv_anim_delete(progress_, nullptr); }

    void on_click() override { next_page(); }

    void tick_1s() override {
        refresh(page_);
        if (++seconds_ >= kPageSeconds) next_page();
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
        lv_obj_t *track = make_box(body);
        lv_obj_set_pos(track, kPageX + 16, kPageY + kPageH + 5);
        lv_obj_set_size(track, kPageW - 32, 3);
        lv_obj_set_style_bg_color(track, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_10, 0);
        lv_obj_set_style_radius(track, 2, 0);
        progress_ = make_box(track);
        lv_obj_set_size(progress_, 0, 3);
        lv_obj_set_style_bg_color(progress_, color::accent(), 0);
        lv_obj_set_style_bg_opa(progress_, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(progress_, 2, 0);

        // Noms des pages, la page affichée en clair
        lv_obj_t *row = make_box(body);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, 28, 0);
        lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -6);
        for (int i = 0; i < kPages; ++i) {
            names_[i] = make_label(row, f.s14, color::muted(), "");
            lv_label_set_text_fmt(names_[i], "%d  %s", i + 1, kPageNames[i]);
        }
    }

    void mark_page() {
        for (int i = 0; i < kPages; ++i) {
            lv_obj_set_style_text_color(names_[i], i == page_ ? color::accent() : color::muted(), 0);
        }
    }

    void start_progress() {
        const int32_t full = kPageW - 32;
        lv_anim_delete(progress_, nullptr);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, progress_);
        lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_width(static_cast<lv_obj_t *>(o), v); });
        lv_anim_set_values(&a, 0, full);
        lv_anim_set_duration(&a, kPageSeconds * 1000);
        lv_anim_start(&a);
    }

    void next_page() {
        if (sliding_) return;
        const int prev = page_;
        page_ = (page_ + 1) % kPages;
        seconds_ = 0;
        refresh(page_);
        mark_page();
        start_progress();

        sliding_ = true;
        slide_out_ = pages_[prev];
        lv_obj_remove_flag(pages_[page_], LV_OBJ_FLAG_HIDDEN);
        slide(pages_[prev], kPageX, kPageX - kScreenW, true);
        slide(pages_[page_], kPageX + kScreenW, kPageX, false);
    }

    void slide(lv_obj_t *obj, int32_t from, int32_t to, bool outgoing) {
        lv_obj_set_x(obj, from);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, obj);
        lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_x(static_cast<lv_obj_t *>(o), v); });
        lv_anim_set_values(&a, from, to);
        lv_anim_set_duration(&a, kSlideMs);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
        if (outgoing) {
            lv_anim_set_user_data(&a, this);
            lv_anim_set_completed_cb(&a, slide_done);
        }
        lv_anim_start(&a);
    }

    static void slide_done(lv_anim_t *a) {
        auto *self = static_cast<SystemScreen *>(lv_anim_get_user_data(a));
        lv_obj_add_flag(self->slide_out_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_x(self->slide_out_, kPageX);
        self->sliding_ = false;
    }

    void refresh(int page) {
        switch (page) {
            case 0: refresh_cpu(); break;
            case 1: refresh_memory(); break;
            default: refresh_link(); break;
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
        lv_label_set_text_fmt(model, "%s rév. %d.%d", ESP.getChipModel(), chip.revision / 100, chip.revision % 100);
        lv_obj_t *cores = make_field(p, x2, kFieldY0, w, "Cœurs");
        lv_label_set_text_fmt(cores, "%d × %lu MHz", chip.cores, static_cast<unsigned long>(ESP.getCpuFreqMHz()));
        uptime_ = make_field(p, x1, kFieldY0 + kFieldStep, w, "En marche depuis");
        tasks_ = make_field(p, x2, kFieldY0 + kFieldStep, w, "Tâches FreeRTOS");
        lv_obj_t *reset = make_field(p, x1, kFieldY0 + 2 * kFieldStep, w, "Dernier redémarrage");
        lv_label_set_text(reset, reset_reason_text(esp_reset_reason()));
        lv_obj_t *radio = make_field(p, x2, kFieldY0 + 2 * kFieldStep, w, "Radio");
        lv_label_set_text(radio, (chip.features & CHIP_FEATURE_BLE) ? "Wi-Fi " LV_SYMBOL_BULLET " BLE 5" : "Wi-Fi");
        lv_obj_t *ver = make_field(p, x1, kFieldY0 + 3 * kFieldStep, w, "Arduino " LV_SYMBOL_BULLET " IDF");
        lv_label_set_text_fmt(ver, "%d.%d.%d " LV_SYMBOL_BULLET " %d.%d.%d", ESP_ARDUINO_VERSION_MAJOR,
                              ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH, ESP_IDF_VERSION_MAJOR,
                              ESP_IDF_VERSION_MINOR, ESP_IDF_VERSION_PATCH);
        lv_obj_t *lvgl = make_field(p, x2, kFieldY0 + 3 * kFieldStep, w, "LVGL");
        lv_label_set_text_fmt(lvgl, "%d.%d.%d", lv_version_major(), lv_version_minor(), lv_version_patch());
    }

    void refresh_cpu() {
        const float t = temperatureRead();
        lv_arc_set_value(temp_arc_, static_cast<int32_t>(t * 10));
        const lv_color_t c = t < 50 ? color::good() : t < 70 ? color::warn() : color::bad();
        lv_obj_set_style_arc_color(temp_arc_, c, LV_PART_INDICATOR);
        lv_label_set_text_fmt(temp_val_, "%.1f", t);

        const uint64_t s = esp_timer_get_time() / 1000000ULL;
        const unsigned d = s / 86400, h = (s / 3600) % 24, m = (s / 60) % 60, sec = s % 60;
        if (d) lv_label_set_text_fmt(uptime_, "%u j %02u:%02u:%02u", d, h, m, sec);
        else lv_label_set_text_fmt(uptime_, "%02u:%02u:%02u", h, m, sec);
        lv_label_set_text_fmt(tasks_, "%u", static_cast<unsigned>(uxTaskGetNumberOfTasks()));
    }

    // ---------- Page 2 : mémoire ----------
    void build_memory(lv_obj_t *p) {
        constexpr int32_t gx = 24, gw = 440, fx = 510, fw = 270;
        sram_ = make_gauge(p, gx, 50, gw, "SRAM interne", color::accent());
        psram_ = make_gauge(p, gx, 110, gw, "PSRAM octale", lv_color_hex(0xA78BFA));
        app_ = make_gauge(p, gx, 170, gw, "Programme", color::warn());

        lv_obj_t *flash = make_field(p, fx, kFieldY0, fw, "Flash");
        lv_label_set_text_fmt(flash, "%lu Mo %s %lu MHz", static_cast<unsigned long>(ESP.getFlashChipSize() >> 20),
                              flash_mode_text(ESP.getFlashChipMode()),
                              static_cast<unsigned long>(ESP.getFlashChipSpeed() / 1000000));
        largest_ = make_field(p, fx, kFieldY0 + kFieldStep, fw, "Plus grand bloc libre (SRAM)");
        min_free_ = make_field(p, fx, kFieldY0 + 2 * kFieldStep, fw, "Minimum libre atteint (SRAM)");
        lvgl_stack_ = make_field(p, fx, kFieldY0 + 3 * kFieldStep, fw, "Pile libre tâche LVGL");
    }

    void refresh_memory() {
        const size_t s_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
        const size_t s_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        lv_label_set_text_fmt(sram_.val, "%u / %u Ko", static_cast<unsigned>((s_total - s_free) / 1024),
                              static_cast<unsigned>(s_total / 1024));
        set_gauge(sram_, s_total - s_free, s_total);

        const size_t p_total = ESP.getPsramSize();
        const size_t p_free = ESP.getFreePsram();
        lv_label_set_text_fmt(psram_.val, "%.2f / %.1f Mo", (p_total - p_free) / 1048576.0f, p_total / 1048576.0f);
        set_gauge(psram_, p_total - p_free, p_total);

        lv_label_set_text_fmt(app_.val, "%.2f / %.2f Mo", sketch_size_ / 1048576.0f, sketch_total_ / 1048576.0f);
        set_gauge(app_, sketch_size_, sketch_total_);

        lv_label_set_text_fmt(largest_, "%u Ko",
                              static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        lv_label_set_text_fmt(min_free_, "%u Ko",
                              static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
        TaskHandle_t lvgl = xTaskGetHandle("lvgl");
        if (lvgl) {
            lv_label_set_text_fmt(lvgl_stack_, "%u o", static_cast<unsigned>(uxTaskGetStackHighWaterMark(lvgl)));
        }
    }

    // ---------- Page 3 : réseau, horloge, alimentation ----------
    void build_link(lv_obj_t *p) {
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

        constexpr int32_t x1 = 24, x2 = 420, w = 360;
        ssid_ = make_field(p, x1, kFieldY0, w, "Réseau Wi-Fi");
        rssi_ = make_field(p, x1, kFieldY0 + kFieldStep, w, "Signal");
        ip_ = make_field(p, x1, kFieldY0 + 2 * kFieldStep, w, "Adresse IP");
        mac_ = make_field(p, x1, kFieldY0 + 3 * kFieldStep, w, "Adresse MAC");
        vsys_ = make_field(p, x2, kFieldY0, w, "Tension système");
        rtc_ = make_field(p, x2, kFieldY0 + kFieldStep, w, "Horloge PCF85063");
        weather_ = make_field(p, x2, kFieldY0 + 2 * kFieldStep, w, "Relevés Open-Meteo");
        ntp_ = make_field(p, x2, kFieldY0 + 3 * kFieldStep, w, "Heure réseau (NTP)");
    }

    void refresh_link() {
        const net::Status st = net::status();
        int level = 0;
        switch (st.state) {
            case net::State::NoCredentials:
                lv_label_set_text(ssid_, "non configuré");
                lv_label_set_text(rssi_, "-");
                break;
            case net::State::Connected:
                lv_label_set_text(ssid_, st.ssid);
                lv_label_set_text_fmt(rssi_, "%d dBm", st.rssi);
                level = st.rssi > -55 ? 4 : st.rssi > -67 ? 3 : st.rssi > -75 ? 2 : 1;
                break;
            default:
                lv_label_set_text_fmt(ssid_, "%s…", st.ssid);
                lv_label_set_text(rssi_, "connexion");
                break;
        }
        for (int i = 0; i < 4; ++i) {
            lv_obj_set_style_bg_color(signal_[i], i < level ? color::good() : color::border(), 0);
        }
        lv_label_set_text(ip_, st.ip[0] ? st.ip : "-");
        if (st.mac[0]) {
            lv_label_set_text(mac_, st.mac);
        } else {
            const uint64_t m = ESP.getEfuseMac();
            lv_label_set_text_fmt(mac_, "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)(m & 0xFF),
                                  (unsigned)((m >> 8) & 0xFF), (unsigned)((m >> 16) & 0xFF),
                                  (unsigned)((m >> 24) & 0xFF), (unsigned)((m >> 32) & 0xFF),
                                  (unsigned)((m >> 40) & 0xFF));
        }

        const float v = analogReadMilliVolts(ws316::board::kVsysAdcPin) * ws316::board::kVsysDivider / 1000.0f;
        lv_label_set_text_fmt(vsys_, "%.2f V", v);

        const sensors::Clock c = sensors::clock();
        if (!c.present) {
            lv_label_set_text(rtc_, "absente");
        } else if (!c.valid) {
            lv_label_set_text(rtc_, "pas à l'heure");
        } else {
            struct tm t;
            localtime_r(&c.utc, &t);
            lv_label_set_text_fmt(rtc_, "%02d.%02d.%04d %02d:%02d:%02d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900,
                                  t.tm_hour, t.tm_min, t.tm_sec);
        }

        lv_label_set_text_fmt(weather_, "%lu réussi(s), %lu échec(s)", static_cast<unsigned long>(st.weather_ok),
                              static_cast<unsigned long>(st.weather_fail));
        lv_label_set_text(ntp_, st.time_synced ? "synchronisée" : "en attente");
    }

    int page_ = 0;
    int seconds_ = 0;
    bool sliding_ = false;
    lv_obj_t *slide_out_ = nullptr;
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
    lv_obj_t *vsys_ = nullptr;
    lv_obj_t *rtc_ = nullptr;
    lv_obj_t *weather_ = nullptr;
    lv_obj_t *ntp_ = nullptr;
};

}  // namespace

Screen *create_system_screen() { return new SystemScreen(); }

}  // namespace ui
