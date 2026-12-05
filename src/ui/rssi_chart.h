// Courbe animée de la réception Wi-Fi (dBm) sur les deux dernières minutes.
#pragma once

#include <lvgl.h>

namespace ui {

// Cadre (x, y, w, h) : graduations à gauche, courbe, légende du temps dessous.
lv_obj_t *rssi_chart_create(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h);

// Mesure suivante, une par seconde ; connected = false laisse un trou.
void rssi_chart_push(lv_obj_t *frame, bool connected, int dbm);

}  // namespace ui
