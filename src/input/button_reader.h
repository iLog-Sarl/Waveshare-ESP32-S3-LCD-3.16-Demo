// Lecture du bouton BOOT dans sa propre tâche (cœur 0, toutes les 5 ms).
//
// Lu depuis un minuteur LVGL, le bouton n'était échantillonné qu'entre deux
// rendus : sur un tableau qui redessine beaucoup (Mouvement), l'intervalle
// dépassait le court relâchement d'un double clic, lu alors comme un clic.
// Ici l'échantillonnage ne dépend plus de l'affichage ; les événements passent
// par une file que l'interface vide.
#pragma once

#include "button.h"

namespace input {

// À appeler une fois GPIO0 libéré par l'init de l'écran.
void button_reader_start(uint8_t pin);

// Prochain événement en attente (sans bloquer) ; false si la file est vide.
bool button_poll(ButtonEvent &ev);

// Ajoute un événement comme si le bouton l'avait produit (commandes série).
void button_inject(ButtonEvent ev);

}  // namespace input
