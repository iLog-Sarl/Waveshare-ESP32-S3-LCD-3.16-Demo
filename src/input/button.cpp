#include "button.h"

namespace input {

ButtonEvent ButtonLogic::update(bool pressed, uint32_t now_ms) {
    // Anti-rebond : l'état n'est retenu qu'après debounce_ms de stabilité.
    if (pressed != raw_) {
        raw_ = pressed;
        raw_since_ = now_ms;
    }
    const bool stable_changed = (raw_ != stable_) && (now_ms - raw_since_ >= t_.debounce_ms);

    if (stable_changed) {
        stable_ = raw_;
        if (stable_) {  // appui
            pressed_at_ = now_ms;
            long_fired_ = false;
        } else {        // relâchement
            if (long_fired_) {
                long_fired_ = false;
                clicks_ = 0;
                return ButtonEvent::None;
            }
            released_at_ = now_ms;
            if (++clicks_ >= 2) {  // second clic : pas besoin d'attendre
                clicks_ = 0;
                return ButtonEvent::DoubleClick;
            }
        }
        return ButtonEvent::None;
    }

    if (stable_) {
        if (!long_fired_ && now_ms - pressed_at_ >= t_.long_press_ms) {
            long_fired_ = true;
            clicks_ = 0;
            return ButtonEvent::LongPress;
        }
    } else if (clicks_ == 1 && now_ms - released_at_ >= t_.double_click_ms) {
        clicks_ = 0;
        return ButtonEvent::Click;
    }
    return ButtonEvent::None;
}

}  // namespace input
