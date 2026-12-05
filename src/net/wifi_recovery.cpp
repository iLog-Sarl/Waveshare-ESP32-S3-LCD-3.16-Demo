#include "wifi_recovery.h"

#include <stdio.h>

namespace net {

Recovery::Action Recovery::open_ap(uint32_t now) {
    ap_ = true;
    next_retest_ = now + kRetestMs;
    return Action::StartAp;
}

Recovery::Action Recovery::update(uint32_t now, bool connected, bool has_credentials) {
    if (force_) {
        force_ = false;
        if (!ap_) {
            lost_ = true;
            lost_since_ = now;
            return open_ap(now);
        }
    }
    if (connected) {
        lost_ = false;
        if (!ap_) return Action::None;
        ap_ = false;
        return Action::StopAp;
    }
    if (!lost_) {
        lost_ = true;
        lost_since_ = now;
    }
    if (!ap_) {
        if (!has_credentials || now - lost_since_ >= kApAfterMs) return open_ap(now);
        return Action::None;
    }
    if (static_cast<int32_t>(now - next_retest_) >= 0) {
        next_retest_ = now + kRetestMs;
        return Action::Retest;
    }
    return Action::None;
}

void Recovery::page_used(uint32_t now) {
    const uint32_t later = now + kPagePauseMs;
    if (static_cast<int32_t>(later - next_retest_) > 0) next_retest_ = later;
}

void ap_ssid(const uint8_t mac[6], char *out, size_t size) {
    snprintf(out, size, "DémonstrateurESP32-%02X%02X", mac[4], mac[5]);
}

}  // namespace net
