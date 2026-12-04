// Détection clic / double clic / appui long sur un bouton unique.
//
// La logique (ButtonLogic) ne dépend pas du matériel : elle reçoit l'état brut
// et l'heure, ce qui la rend testable sur PC (test/test_button).
#pragma once

#include <stdint.h>

namespace input {

enum class ButtonEvent : uint8_t { None, Click, DoubleClick, LongPress };

struct ButtonTiming {
    uint16_t debounce_ms = 25;       // état stable requis
    uint16_t double_click_ms = 300;  // délai max entre deux clics
    uint16_t long_press_ms = 800;    // appui long
};

class ButtonLogic {
  public:
    explicit ButtonLogic(ButtonTiming timing = ButtonTiming()) : t_(timing) {}

    // À appeler périodiquement (toutes les 5 à 10 ms). `pressed` = état brut.
    ButtonEvent update(bool pressed, uint32_t now_ms);

  private:
    ButtonTiming t_;
    bool raw_ = false;
    bool stable_ = false;
    uint32_t raw_since_ = 0;
    uint32_t pressed_at_ = 0;
    uint32_t released_at_ = 0;
    uint8_t clicks_ = 0;
    bool long_fired_ = false;
};

}  // namespace input
