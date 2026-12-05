// Interface : trois tableaux plein écran, navigation au bouton BOOT.
//   clic        → action du tableau (météo : ville suivante, système : page suivante)
//   double clic → tableau suivant
//   appui long  → fige l'affichage / relance le défilement automatique
// Sans action sur le bouton pendant 30 s, le tableau suivant s'affiche ; un trait
// jaune au bord droit montre le temps restant.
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
    virtual void on_pause_changed() {}          // affichage figé ou relancé (auto_paused())
    // Au démarrage, écran éteint : dessine le tableau (et ses pages) une fois,
    // pour que les glyphes soient en cache avant la première visite.
    virtual void prewarm() { lv_refr_now(nullptr); }

    lv_obj_t *screen = nullptr;
    lv_obj_t *clock_label = nullptr;
    lv_obj_t *wifi_label = nullptr;
    lv_obj_t *dots[3] = {};
};

// Construit l'interface (sous verrou LVGL)
void ui_init();

// Événement bouton (appelé dans le contexte LVGL)
void ui_handle(input::ButtonEvent ev);

// Sans action sur le bouton pendant ce délai, le tableau suivant s'affiche
constexpr uint32_t kIdleNextScreenMs = 30 * 1000;

// Vrai si le tableau va passer au suivant dans moins d'une demi-seconde (aucune
// action sur le bouton depuis bientôt 30 s) : un tableau ne lance alors plus de
// glissement interne (ville, page), que le changement couperait.
bool screen_change_imminent();

// Vrai si l'affichage est figé (appui long) : pas de changement automatique de
// tableau, de ville ni de page.
bool auto_paused();

// Bandeau éphémère en bas de l'écran
void toast(const char *text);

// Affiche / masque le moniteur de performances LVGL (images/s, charge CPU)
void toggle_perf_monitor();

// Fabriques des tableaux
Screen *create_weather_screen();
Screen *create_motion_screen();
Screen *create_system_screen();

}  // namespace ui
