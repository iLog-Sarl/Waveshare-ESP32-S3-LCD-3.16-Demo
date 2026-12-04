#include "button_reader.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

namespace input {
namespace {

constexpr uint32_t kPeriodMs = 5;
constexpr uint32_t kTaskStack = 2048;
constexpr UBaseType_t kTaskPriority = 5;  // au-dessus des capteurs (4) : lecture régulière
constexpr BaseType_t kTaskCore = 0;

QueueHandle_t s_queue = nullptr;
uint8_t s_pin = 0;

void button_task(void *) {
    ButtonLogic logic;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(kPeriodMs));
        const ButtonEvent ev = logic.update(digitalRead(s_pin) == LOW, millis());
        if (ev != ButtonEvent::None) xQueueSend(s_queue, &ev, 0);  // file pleine : événement perdu
    }
}

}  // namespace

void button_reader_start(uint8_t pin) {
    if (s_queue) return;
    s_pin = pin;
    pinMode(pin, INPUT_PULLUP);
    s_queue = xQueueCreate(8, sizeof(ButtonEvent));
    xTaskCreatePinnedToCore(button_task, "button", kTaskStack, nullptr, kTaskPriority, nullptr, kTaskCore);
}

bool button_poll(ButtonEvent &ev) {
    return s_queue && xQueueReceive(s_queue, &ev, 0) == pdTRUE;
}

void button_inject(ButtonEvent ev) {
    if (s_queue) xQueueSend(s_queue, &ev, 0);
}

}  // namespace input
