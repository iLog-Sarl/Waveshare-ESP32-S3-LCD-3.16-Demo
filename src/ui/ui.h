// Interface : trois tableaux plein écran, navigation au bouton BOOT.
//   clic        → action du tableau (météo : ville suivante en glissant)
//   double clic → tableau suivant
//   appui long  → luminosité (100 % → 50 % → 20 %)
// Sans action sur le bouton pendant 30 s, le tableau suivant s'affiche.
#pragma once

#include <lvgl.h>

#include "input/button.h"

namespace ui {

// Un tableau : un écran LVGL avec son en-tête
class Screen {
  public:
    virtual ~Screen() = default;
    virtual const char *title() const = 0;
    virtual const char *symbol() const = 0;     // LV_SYMBOL_* de l'en-tête
    virtual void build(lv_obj_t *body) = 0;     // zone sous l'en-tête
    virtual void on_click() {}
    virtual void on_show() {}
    virtual void on_hide() {}
    virtual void tick_1s() {}                   // appelé chaque seconde si visible

    lv_obj_t *screen = nullptr;
    lv_obj_t *clock_label = nullptr;
    lv_obj_t *wifi_label = nullptr;
    lv_obj_t *dots[3] = {};
};

// Construit l'interface (sous verrou LVGL)
void ui_init();

// Événement bouton (appelé dans le contexte LVGL)
void ui_handle(input::ButtonEvent ev);

// Bandeau éphémère en bas de l'écran
void toast(const char *text);

// Affiche / masque le moniteur de performances LVGL (images/s, charge CPU)
void toggle_perf_monitor();

// Fabriques des tableaux
Screen *create_weather_screen();
Screen *create_motion_screen();
Screen *create_system_screen();

}  // namespace ui
