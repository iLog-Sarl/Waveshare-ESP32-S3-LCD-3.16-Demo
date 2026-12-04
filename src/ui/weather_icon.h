// Pictogrammes météo animés, construits uniquement avec des primitives LVGL
// (cercles, lignes, rectangles arrondis) : soleil qui tourne, nuages qui
// dérivent, pluie et neige qui tombent, éclairs, brouillard, lune et étoiles.
#pragma once

#include <lvgl.h>

#include "weather/weather.h"

namespace ui {

// Zone carrée size×size, transparente
lv_obj_t *weather_icon_create(lv_obj_t *parent, int32_t size);

// Remplace le pictogramme (les animations précédentes sont supprimées)
void weather_icon_set(lv_obj_t *icon, weather::Icon kind, bool is_day);

// Dégradé de fond assorti à la situation
void weather_gradient(weather::Icon kind, bool is_day, lv_color_t &top, lv_color_t &bottom);

}  // namespace ui
