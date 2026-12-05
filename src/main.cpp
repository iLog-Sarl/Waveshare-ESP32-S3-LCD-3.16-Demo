// Démonstrateur graphique — Waveshare ESP32-S3-LCD-3.16 (820×320 en paysage)
//
// Trois tableaux, un seul bouton (BOOT) :
//   clic        → action du tableau (Météo : ville suivante, Système : page suivante)
//   double clic → tableau suivant (Météo → Mouvement → Système)
//   appui long  → fige l'affichage / relance le défilement
//
// Tâches : LVGL (cœur 1), capteurs I2C (cœur 0, 100 Hz), réseau (cœur 0).
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <string.h>

#include <WsLcd316Display.h>
#include "input/button_reader.h"
#include "net/network.h"
#include "sensors/sensors.h"
#include "ui/ui.h"
#include "weather/weather.h"

// Liste des villes : config/cities.json, embarqué par board_build.embed_txtfiles
// (platformio.ini) ; le texte est terminé par un zéro.
extern const char cities_json_start[] asm("_binary_config_cities_json_start");

namespace {

void load_cities() {
    const size_t n = weather::load_cities(cities_json_start, strlen(cities_json_start));
    if (n == 0) {
        Serial.printf("[meteo] ERREUR : config/cities.json illisible ou sans ville : %s seule\n",
                      weather::city(0).name);
        return;
    }
    Serial.printf("[meteo] %u ville(s) lue(s) dans config/cities.json :", static_cast<unsigned>(n));
    for (size_t i = 0; i < n; ++i) Serial.printf("%s %s", i ? "," : "", weather::city(i).name);
    Serial.printf(" ; %u pour le tirage au sort\n", static_cast<unsigned>(weather::pool_size()));
}

void print_memory(const char *when) {
    // La réserve LVGL (2 Mo) est prise d'un bloc en PSRAM : son occupation se lit à part
    lv_mem_monitor_t lv = {};
    if (ws316::display::lvgl_lock(200)) {  // faux si l'écran (donc LVGL) n'a pas démarré
        lv_mem_monitor(&lv);
        ws316::display::lvgl_unlock();
    }
    Serial.printf("[mem] %s : SRAM libre %u Ko (bloc max %u Ko), PSRAM libre %u Ko, "
                  "LVGL %u Ko utilisés (pic %u Ko, frag. %u %%)\n",
                  when, heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024,
                  heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024,
                  heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024,
                  (unsigned)((lv.total_size - lv.free_size) / 1024), (unsigned)(lv.max_used / 1024),
                  (unsigned)lv.frag_pct);
}

// Recopie PSRAM → SRAM d'un tampon de rebond, comparée au temps dont dispose
// l'interruption de l'écran (commande série p).
void measure_psram_copy() {
    const size_t bytes = ws316::display::kBounceLines * ws316::board::kPanelWidth * 2;
    const ws316::diag::CopyStats c = ws316::diag::measure_bounce_copy(bytes);
    if (!c.ok) {
        Serial.println("[diag] mesure de recopie : mémoire insuffisante");
        return;
    }
    Serial.printf("[diag] recopie de %u o PSRAM → SRAM : min %lu µs, moy %lu µs, max %lu µs "
                  "(budget par tampon : %lu µs)\n",
                  (unsigned)bytes, (unsigned long)c.min_us, (unsigned long)c.avg_us, (unsigned long)c.max_us,
                  (unsigned long)ws316::display::bounce_budget_us());
}

const char *reset_reason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "mise sous tension";
        case ESP_RST_SW: return "redémarrage logiciel";
        case ESP_RST_PANIC: return "PLANTAGE (exception ou abort)";
        case ESP_RST_INT_WDT: return "PLANTAGE (chien de garde des interruptions)";
        case ESP_RST_TASK_WDT: return "PLANTAGE (chien de garde des tâches)";
        case ESP_RST_WDT: return "PLANTAGE (chien de garde)";
        case ESP_RST_BROWNOUT: return "baisse de tension";
        case ESP_RST_USB: return "reset par l'USB (téléversement)";
        case ESP_RST_EXT: return "bouton RST";
        default: return "autre";
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    Serial.setDebugOutput(true);
    // Laisse l'USB CDC se reconnecter après un reset (sans PC : 1,5 s au plus)
    while (!Serial && millis() < 1500) delay(10);
    delay(200);
    Serial.println("\n=== Démonstrateur Waveshare ESP32-S3-LCD-3.16 ===");
    Serial.printf("[boot] cause du redémarrage : %s\n", reset_reason());

    load_cities();  // avant le réseau (requête météo) et l'interface (une carte par ville)

    ws316::display::backlight_init(0);  // éteint tant que la première image n'est pas prête
    const bool display_ok = ws316::display::lvgl_port_init();
    if (!display_ok) Serial.println("ERREUR : écran non initialisé");

    sensors::start();
    net::start();

    if (display_ok) {
        {
            ws316::display::LvglLock lock;
            ui::ui_init();
        }
        delay(120);
        ws316::display::backlight_set(100);
    }
    print_memory("interface prête");
    // Sonde de latence sur le cœur 1 (celui de l'interruption de l'écran)
    if (!ws316::diag::latency_probe_start()) Serial.println("[diag] sonde de latence indisponible");
    Serial.println("[diag] commandes série : n = tableau suivant, c = clic, l = appui long, "
                   "f = moniteur LVGL, m = mémoire, b = cause du redémarrage, d = latences et charge du rendu "
                   "toutes les 2 s, p = recopie PSRAM, a = point d'accès WiFi tout de suite, "
                   "w = relevé météo tout de suite (nouveau tirage au sort), s = réseaux WiFi vus");
}

void loop() {
    static uint32_t last_mem = 0, last_diag = 0;
    static bool diag_verbose = false;

    while (Serial.available()) {
        switch (Serial.read()) {
            case 'n': input::button_inject(input::ButtonEvent::DoubleClick); break;
            case 'c': input::button_inject(input::ButtonEvent::Click); break;
            case 'l': input::button_inject(input::ButtonEvent::LongPress); break;
            case 'm': print_memory("demande"); break;
            case 'b':
                Serial.printf("[boot] cause du dernier redémarrage : %s, en marche depuis %lu s\n", reset_reason(),
                              static_cast<unsigned long>(millis() / 1000));
                break;
            case 'p': measure_psram_copy(); break;
            case 's':
                Serial.println("[net] balayage demandé (commande s)");
                net::scan_to_log();
                break;
            case 'w':
                Serial.println("[net] relevé météo demandé (commande w)");
                net::refresh_weather();
                break;
            case 'a':
                Serial.println("[net] point d'accès demandé (commande a)");
                net::force_access_point();
                break;
            case 'f': {
                ws316::display::LvglLock lock;
                ui::toggle_perf_monitor();
                break;
            }
            case 'd':
                diag_verbose = !diag_verbose;
                Serial.printf("[diag] latences %s\n", diag_verbose ? "affichées" : "masquées");
                break;
            default: break;
        }
    }

    // Latence des interruptions du cœur 1, sur demande (commande d)
    if (millis() - last_diag >= 2000) {
        last_diag = millis();
        const ws316::diag::LatencyStats st = ws316::diag::latency_take();
        const ws316::display::RenderStats rs = ws316::display::render_stats_take();
        if (diag_verbose) {
            Serial.printf("[diag] IT cœur 1 : intervalle max %lu µs, %lu blocage(s) > %lu µs\n",
                          (unsigned long)st.max_gap_us, (unsigned long)st.late, (unsigned long)ws316::diag::kLateUs);
            const float s = rs.window_us / 1e6f;
            Serial.printf("[diag] rendu : %.0f %% du cœur 1 (passage max %lu ms), recopie %.0f %%, %lu kpx/s\n",
                          rs.busy_us / (rs.window_us / 100.0f), (unsigned long)(rs.max_frame_us / 1000),
                          rs.flush_us / (rs.window_us / 100.0f), (unsigned long)(rs.flushed_px / s / 1000));
        }
    }

    if (millis() - last_mem >= 60000) {
        last_mem = millis();
        print_memory("en marche");
    }
    delay(20);
}
