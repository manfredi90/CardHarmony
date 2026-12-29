#include "Nap.h"
#include <Arduino.h>
#include <M5Unified.h>
#include "driver/gpio.h"
#include "esp_sleep.h"

namespace ch {

namespace {
// The keyboard chip holds this line low as long as it has key events to hand over.
const gpio_num_t KEY_INT = GPIO_NUM_11;
// Lines that must stay as they are during sleep: LED power and backlight (38), RGB LED (21),
// infrared LED (44), display (33 to 37), SD card (12, 14, 39, 40), I2C (8, 9), keyboard (11).
const uint8_t KEEP[] = {8, 9, 11, 12, 14, 21, 33, 34, 35, 36, 37, 38, 39, 40, 44};
const uint8_t KEY_CHIP = 0x34;
const uint32_t KEY_CHIP_HZ = 400000;
const uint32_t STUCK_MS = 1000;

uint32_t lowSince = 0;

// Key events release the line as soon as they are read. Low for this long, it is some other
// interrupt of the chip, which the keyboard library never clears: do it here.
void releaseLine() {
    for (uint8_t reg = 0x11; reg <= 0x13; reg++) M5.In_I2C.readRegister8(KEY_CHIP, reg, KEY_CHIP_HZ);
    M5.In_I2C.writeRegister8(KEY_CHIP, 0x02, 0x1F, KEY_CHIP_HZ);
}
}  // namespace

bool napUntilKey() {
    if (digitalRead(KEY_INT) == LOW) {
        uint32_t now = millis();
        if (!lowSince) lowSince = now ? now : 1;
        else if (now - lowSince > STUCK_MS) { releaseLine(); lowSince = 0; }
        return false;
    }
    lowSince = 0;
    static bool ready = false;
    if (!ready) {
        for (uint8_t p : KEEP) gpio_sleep_sel_dis((gpio_num_t)p);
        ready = true;
    }
    // The wake-up works on the level of the line, and shares its setting with the interrupt the
    // keyboard library listens to: put that aside meanwhile, or it would fire without end.
    gpio_intr_disable(KEY_INT);
    esp_err_t err = gpio_wakeup_enable(KEY_INT, GPIO_INTR_LOW_LEVEL);
    if (err == ESP_OK) err = esp_sleep_enable_gpio_wakeup();
    if (err == ESP_OK) err = esp_light_sleep_start();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    gpio_wakeup_disable(KEY_INT);
    gpio_set_intr_type(KEY_INT, GPIO_INTR_ANYEDGE);
    gpio_intr_enable(KEY_INT);
    return err == ESP_OK;
}

}  // namespace ch
