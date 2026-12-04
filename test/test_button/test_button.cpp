// Logique du bouton : clic, double clic, appui long, anti-rebond.
#include <unity.h>

#include "input/button.h"

using input::ButtonEvent;
using input::ButtonLogic;

namespace {

// Rejoue un état pendant `ms` millisecondes, par pas de 5 ms, et renvoie le
// premier événement émis (None sinon).
ButtonEvent hold(ButtonLogic &b, bool pressed, uint32_t &now, uint32_t ms) {
    ButtonEvent first = ButtonEvent::None;
    for (uint32_t t = 0; t < ms; t += 5) {
        now += 5;
        const ButtonEvent ev = b.update(pressed, now);
        if (first == ButtonEvent::None) first = ev;
    }
    return first;
}

}  // namespace

void test_single_click_after_window() {
    ButtonLogic b;
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(ButtonEvent::None, hold(b, true, now, 100));
    TEST_ASSERT_EQUAL(ButtonEvent::None, hold(b, false, now, 200));  // encore dans la fenêtre
    TEST_ASSERT_EQUAL(ButtonEvent::Click, hold(b, false, now, 200));
}

void test_double_click() {
    ButtonLogic b;
    uint32_t now = 0;
    hold(b, true, now, 80);
    hold(b, false, now, 120);
    hold(b, true, now, 80);
    TEST_ASSERT_EQUAL(ButtonEvent::DoubleClick, hold(b, false, now, 60));
    TEST_ASSERT_EQUAL(ButtonEvent::None, hold(b, false, now, 600));  // pas de clic en plus
}

void test_long_press_fires_once_without_click() {
    ButtonLogic b;
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(ButtonEvent::LongPress, hold(b, true, now, 1000));
    TEST_ASSERT_EQUAL(ButtonEvent::None, hold(b, true, now, 1000));
    TEST_ASSERT_EQUAL(ButtonEvent::None, hold(b, false, now, 600));
}

void test_bounce_is_ignored() {
    ButtonLogic b;
    uint32_t now = 0;
    // Impulsions de 10 ms : plus courtes que l'anti-rebond (25 ms)
    for (int i = 0; i < 5; ++i) {
        hold(b, true, now, 10);
        hold(b, false, now, 10);
    }
    TEST_ASSERT_EQUAL(ButtonEvent::None, hold(b, false, now, 600));
}

void test_slow_second_click_gives_two_clicks() {
    ButtonLogic b;
    uint32_t now = 0;
    hold(b, true, now, 80);
    TEST_ASSERT_EQUAL(ButtonEvent::Click, hold(b, false, now, 500));
    hold(b, true, now, 80);
    TEST_ASSERT_EQUAL(ButtonEvent::Click, hold(b, false, now, 500));
}

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_single_click_after_window);
    RUN_TEST(test_double_click);
    RUN_TEST(test_long_press_fires_once_without_click);
    RUN_TEST(test_bounce_is_ignored);
    RUN_TEST(test_slow_second_click_gives_two_clicks);
    return UNITY_END();
}
